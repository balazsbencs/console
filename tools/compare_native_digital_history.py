#!/usr/bin/env python3
"""Check isolated v2 rate history, quantization and interpolation together."""
import argparse
import ctypes as C
import hashlib
import json
import mmap
from pathlib import Path
import platform
import random
import struct
import subprocess
import tempfile
from compare_native_digital_preamp import SHA256

SHIM = r'''
.text
.global native_history
.type native_history,@function
native_history:
 push %rbp
 mov %rsp,%rbp
 sub $320,%rsp
 push %rbx
 push %r14
 mov %rdi,%rbx
 movss (%rsi),%xmm14
 movss 4(%rsi),%xmm0
 movss %xmm0,-0x90(%rbp)
 movss 8(%rsi),%xmm0
 shufps $0,%xmm0,%xmm0
 movaps %xmm0,-0xd0(%rbp)
 movaps %xmm0,-0x120(%rbp)
 movss 12(%rsi),%xmm0
 shufps $0,%xmm0,%xmm0
 movaps %xmm0,-0xf0(%rbp)
 movss 16(%rsi),%xmm0
 shufps $0,%xmm0,%xmm0
 movaps %xmm0,-0x100(%rbp)
 movss 20(%rsi),%xmm7
 shufps $0,%xmm7,%xmm7
 movss 24(%rsi),%xmm0
 shufps $0,%xmm0,%xmm0
 movaps %xmm0,-0x40(%rbp)
 xorps sign_mask(%rip),%xmm0
 movaps %xmm0,-0xa0(%rbp)
 movss 28(%rsi),%xmm0
 movss %xmm0,-0x50(%rbp)
 call *%rdx
 pop %r14
 pop %rbx
 leave
 ret
.section .rodata
.balign 16
sign_mask:
 .long 0x80000000,0x80000000,0x80000000,0x80000000
.section .note.GNU-stack,"",@progbits
'''

class Channel(C.Structure):
    _fields_ = [(name,C.c_float) for name in ('hp_input','hp_output','lp_output',
        'hp2_input','hp2_output','lp2_output','phase')]
    _fields_ += [('ring',C.c_float*32),('slew',C.c_float),('filtered',C.c_float),('position',C.c_uint)]

WRAPPER = '''#include "bitcolor.c"
float port_history(retro_digital_channel *c, const float *p) {
 rate_history(c,p[0],p[1],1/(p[2]*-.77f+1),p[2]);
 return quantize_pair(c->ring[c->position],c->ring[(c->position+31)&31],
                      p[3],p[4],p[5],p[6],clamp(c->phase*p[7],0,1));
}
'''

def compare(binary,library):
    if platform.system()!='Linux' or platform.machine()!='x86_64':
        raise RuntimeError('Probe requires Linux x86_64')
    data=binary.read_bytes()
    if hashlib.sha256(data).hexdigest()!=SHA256:
        raise ValueError('Reference hash mismatch')
    image=mmap.mmap(-1,len(data),prot=mmap.PROT_READ|mmap.PROT_WRITE|mmap.PROT_EXEC)
    image.write(data)
    base=C.addressof(C.c_char.from_buffer(image))
    image[0x4d76ef]=0xc3
    root=Path(__file__).resolve().parents[1]
    rng=random.Random(920)
    frames=0
    with tempfile.TemporaryDirectory(prefix='retro-history-') as directory:
        work=Path(directory)
        (work/'probe.S').write_text(SHIM)
        (work/'port.c').write_text(WRAPPER)
        subprocess.run(['cc','-shared','-fPIC','-O2','-ffp-contract=off','-I',str(root/'src/dsp'),
                        str(work/'port.c'),str(work/'probe.S'),str(library.resolve()),
                        '-Wl,-rpath,'+str(library.resolve().parent),'-lm','-o',str(work/'probe.so')],check=True)
        module=C.CDLL(str(work/'probe.so'))
        native,port=module.native_history,module.port_history
        native.argtypes=[C.c_void_p,C.POINTER(C.c_float),C.c_void_p]
        port.argtypes=[C.POINTER(Channel),C.POINTER(C.c_float)]
        native.restype=port.restype=C.c_float
        for feedback in (0,.4,.95):
            for initial_phase in (0,.5,.999):
                state=C.create_string_buffer(0x1100)
                channel=Channel()
                channel.phase=initial_phase
                struct.pack_into('<f',state,0xfc4,initial_phase)
                for i in range(32):
                    channel.ring[i]=1
                    struct.pack_into('<f',state,0xfd4+i*4,1)
                for n in range(4096):
                    step=2**(1-(1,6,12,24)[(n//127)%4])
                    advance=(0,.0001,.1,.75,1,1.3,4,7.99,8)[(n//67)%9]
                    blend=(1,2,100000)[(n//37)%3]
                    rounding=(.001,.5,.87425,.999)[(n//83)%4]
                    p=(C.c_float*8)(rng.uniform(-4,4),advance,feedback,1/step,step,.73,rounding,blend)
                    feedback_gain=C.c_float(1/C.c_float(C.c_float(p[2]*C.c_float(-.77).value).value+1).value).value
                    struct.pack_into('<f',state,0xf18,feedback_gain)
                    expected=native(state,p,base+0x4d7366)
                    actual=port(C.byref(channel),p)
                    assert struct.pack('<f',expected)==struct.pack('<f',actual),(n,expected,actual)
                    assert struct.unpack_from('<f',state,0xfc4)[0]==channel.phase
                    assert struct.unpack_from('<I',state,0xfc8)[0]==channel.position
                    assert bytes(state[0xfd4:0x1054])==bytes(channel.ring)
                    frames+=1
    image.close()
    return dict(binary_sha256=SHA256,frames=frames,max_absolute_error=0,
                history_state='Phase, write position and all 32 ring values identical after every sample',
                scope='Rate-history write plus quantization and interpolation, with changing advance and controls',
                limits='Excludes rate target calculation, focus and output filters, preamp and full plugin lifecycle')

if __name__=='__main__':
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument('binary',type=Path)
    parser.add_argument('library',type=Path)
    parser.add_argument('--output',type=Path)
    args=parser.parse_args()
    report=json.dumps(compare(args.binary,args.library),indent=2)+'\n'
    if args.output: args.output.write_text(report)
    print(report,end='')
