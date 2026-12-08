#!/usr/bin/env python3
"""Compare isolated v2 Focus/Cut and post-quantizer filter recurrences."""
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
from compare_native_digital_history import Channel

SHIM=r'''
.text
.global native_filter
.type native_filter,@function
native_filter:
 push %rbp
 mov %rsp,%rbp
 sub $112,%rsp
 push %rbx
 sub $8,%rsp
 mov %rdi,%rbx
 movaps %xmm0,%xmm1
 movss (%rsi),%xmm2
 movss 4(%rsi),%xmm3
 movss %xmm3,-0x60(%rbp)
 movss positive_bias(%rip),%xmm5
 movss negative_bias(%rip),%xmm13
 call *%rdx
 add $8,%rsp
 pop %rbx
 leave
 ret
.global native_post
.type native_post,@function
native_post:
 push %rbx
 mov %rdi,%rbx
 xorps %xmm11,%xmm11
 movss unity(%rip),%xmm14
 movaps %xmm0,%xmm3
 call *%rsi
 pop %rbx
 ret
.section .rodata
positive_bias:
 .float 0.0001
negative_bias:
 .float -0.0001
unity:
 .float 1
.section .note.GNU-stack,"",@progbits
'''
WRAPPER='''#include "bitcolor.c"
float port_filter(retro_digital_channel *c,const float *p,float input) {
 retro_digital dsp={0};
 dsp.gain_state=p[0]; dsp.params.focus=p[1];
 dsp.hp_feed=p[2]; dsp.hp_pole=p[3]; dsp.lp_feed=p[4]; dsp.lp_pole=p[5];
 return focus_band(&dsp,c,input);
}
float port_post(retro_digital_channel *c,const float *p,float input) {
 retro_digital dsp={0}; dsp.slew_limit=p[0]; dsp.output_feed=p[1];
 return smooth_output(&dsp,c,input);
}
'''

def compare(binary,library):
    if platform.system()!='Linux' or platform.machine()!='x86_64':
        raise RuntimeError('Probe requires Linux x86_64')
    data=binary.read_bytes()
    if hashlib.sha256(data).hexdigest()!=SHA256: raise ValueError('Reference hash mismatch')
    image=mmap.mmap(-1,len(data),prot=mmap.PROT_READ|mmap.PROT_WRITE|mmap.PROT_EXEC)
    image.write(data)
    base=C.addressof(C.c_char.from_buffer(image))
    image[0x4d7209:0x4d720e]=bytes.fromhex('41 0f 28 c4 c3')
    image[0x4d7769:0x4d776e]=bytes.fromhex('e9 0c 00 00 00')
    image[0x4d77a2]=0xc3
    root=Path(__file__).resolve().parents[1]
    rng=random.Random(921)
    frames=post_frames=0
    with tempfile.TemporaryDirectory(prefix='retro-filter-') as directory:
        work=Path(directory)
        (work/'probe.S').write_text(SHIM); (work/'port.c').write_text(WRAPPER)
        subprocess.run(['cc','-shared','-fPIC','-O2','-ffp-contract=off','-I',str(root/'src/dsp'),
                        str(work/'port.c'),str(work/'probe.S'),str(library.resolve()),
                        '-Wl,-rpath,'+str(library.resolve().parent),'-lm','-o',str(work/'probe.so')],check=True)
        module=C.CDLL(str(work/'probe.so'))
        native,port=module.native_filter,module.port_filter
        native.argtypes=[C.c_void_p,C.POINTER(C.c_float),C.c_void_p,C.c_float]
        port.argtypes=[C.POINTER(Channel),C.POINTER(C.c_float),C.c_float]
        native.restype=port.restype=C.c_float
        # Supply coefficients independently: this tests recurrence, not mapping.
        for focus in (0,1):
            for hp,lp in ((.99,.1),(.4,.8),(.9999,.9999),(0,0)):
                state=C.create_string_buffer(0x1100); channel=Channel()
                p=(C.c_float*6)(1,focus,(C.c_float(hp).value+1)*.5,hp,1-C.c_float(lp).value,lp)
                for offset,value in zip((0xf28,0xf2c,0xf38,0xf40),p[2:]):
                    struct.pack_into('<f',state,offset,value)
                for n in range(4096):
                    p[0]=(1,2,.25)[(n//173)%3]
                    value=rng.uniform(-2,2) if n<3000 else 0
                    expected=native(state,p,base+0x4d70d0,value)
                    actual=port(C.byref(channel),p,value)
                    assert struct.pack('<f',expected)==struct.pack('<f',actual),(n,expected,actual)
                    for offset,name in ((0xf84,'hp_input'),(0xf88,'hp_output'),(0xf78,'lp_output'),
                                        (0xfa4,'hp2_input'),(0xfa8,'hp2_output'),(0xf98,'lp2_output')):
                        assert struct.unpack_from('<f',state,offset)[0]==getattr(channel,name)
                    frames+=1
        native,port=module.native_post,module.port_post
        native.argtypes=[C.c_void_p,C.c_void_p,C.c_float]
        port.argtypes=[C.POINTER(Channel),C.POINTER(C.c_float),C.c_float]
        native.restype=port.restype=C.c_float
        for slew in (.0001,.01,10000):
            for feed in (.001,.5,1):
                state=C.create_string_buffer(0x1100); channel=Channel()
                p=(C.c_float*2)(slew,feed)
                struct.pack_into('<2f',state,0x10d4,*p)
                for n in range(4096):
                    value=rng.uniform(-2,2)
                    if n%31<5: value=(0,1e-10,-1e-10,1e-9,-1e-9)[n%31]
                    expected=native(state,base+0x4d76ec,value)
                    actual=port(C.byref(channel),p,value)
                    assert struct.pack('<f',expected)==struct.pack('<f',actual),(n,expected,actual)
                    assert struct.unpack_from('<f',state,0x10dc)[0]==channel.slew
                    assert struct.unpack_from('<f',state,0x10e4)[0]==channel.filtered
                    post_frames+=1
    image.close()
    return dict(binary_sha256=SHA256,focus_cut_frames=frames,post_filter_frames=post_frames,
                max_absolute_error=0,history_state='All six focus histories and both post-filter histories identical',
                limits='Supplied coefficients; excludes coefficient mapping, full graph and plugin lifecycle')

if __name__=='__main__':
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument('binary',type=Path); parser.add_argument('library',type=Path)
    parser.add_argument('--output',type=Path); args=parser.parse_args()
    report=json.dumps(compare(args.binary,args.library),indent=2)+'\n'
    if args.output: args.output.write_text(report)
    print(report,end='')
