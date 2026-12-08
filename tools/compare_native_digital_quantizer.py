#!/usr/bin/env python3
"""Compare v2's isolated SIMD quantizer/interpolation with the actual C helper."""
import argparse
import ctypes as C
import hashlib
import json
import math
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
.global native_pair
.type native_pair,@function
native_pair:
 push %rbp
 mov %rsp,%rbp
 sub $256,%rsp
 movq (%rdi),%xmm0
 movss 8(%rdi),%xmm1
 shufps $0,%xmm1,%xmm1
 movaps %xmm1,-0xf0(%rbp)
 movss 12(%rdi),%xmm1
 shufps $0,%xmm1,%xmm1
 movaps %xmm1,-0x100(%rbp)
 movss 16(%rdi),%xmm7
 shufps $0,%xmm7,%xmm7
 movss 20(%rdi),%xmm1
 shufps $0,%xmm1,%xmm1
 movaps %xmm1,-0x40(%rbp)
 xorps sign_mask(%rip),%xmm1
 movaps %xmm1,-0xa0(%rbp)
 movss 24(%rdi),%xmm4
 call *%rsi
 leave
 ret
.section .rodata
.balign 16
sign_mask:
 .long 0x80000000,0x80000000,0x80000000,0x80000000
.section .note.GNU-stack,"",@progbits
'''

def compare(binary, library):
    if platform.system() != 'Linux' or platform.machine() != 'x86_64':
        raise RuntimeError('Probe requires Linux x86_64')
    data = binary.read_bytes()
    if hashlib.sha256(data).hexdigest() != SHA256:
        raise ValueError('Reference hash mismatch')
    image = mmap.mmap(-1, len(data), prot=mmap.PROT_READ | mmap.PROT_WRITE | mmap.PROT_EXEC)
    image.write(data)
    base = C.addressof(C.c_char.from_buffer(image))
    image[0x4d76ef] = 0xc3
    root = Path(__file__).resolve().parents[1]
    count = 0
    maximum = 0
    rng = random.Random(901)
    with tempfile.TemporaryDirectory(prefix='retro-quantizer-') as directory:
        work = Path(directory)
        (work/'probe.S').write_text(SHIM)
        (work/'port.c').write_text('#include "bitcolor.c"\nfloat port_pair(const float *p) { return quantize_pair(p[0],p[1],p[2],p[3],p[4],p[5],p[6]); }\n')
        subprocess.run(['cc','-shared','-fPIC','-O2','-ffp-contract=off',
                        '-I',str(root/'src/dsp'), str(work/'port.c'),str(work/'probe.S'),
                        str(library.resolve()),'-Wl,-rpath,'+str(library.resolve().parent),
                        '-lm','-o',str(work/'probe.so')],check=True)
        module = C.CDLL(str(work/'probe.so'))
        native, port = module.native_pair, module.port_pair
        native.argtypes = [C.POINTER(C.c_float),C.c_void_p]
        port.argtypes = [C.POINTER(C.c_float)]
        native.restype = port.restype = C.c_float
        for bits in (1, 2, 6, 12, 24):
            step = 2 ** (1-bits)
            for rounding in (.001,.5,.87425,.999):
                for blend in (0,.125,.5,1):
                    for i in range(512):
                        current, previous = (rng.uniform(-8,8),rng.uniform(-8,8))
                        # Include exact grid and sign boundaries, plus SSE overflow cases.
                        if i < 10:
                            current = (-1e12,-1,-step,0,step,1,1+step,2,1e12,1-step)[i]
                        values = (C.c_float*7)(current,previous,1/step,step,.73,rounding,blend)
                        expected = native(values,base+0x4d76a2)
                        actual = port(values)
                        if not math.isfinite(expected) or not math.isfinite(actual):
                            raise AssertionError('Nonfinite output')
                        error = abs(expected-actual)
                        maximum = max(maximum,error)
                        assert struct.pack('<f',expected)==struct.pack('<f',actual), (list(values),expected,actual)
                        count += 1
    image.close()
    return dict(binary_sha256=SHA256, pairs=count, max_absolute_error=maximum,
                scope='SIMD centering, signed rounding, int32 conversion, rescaling and interpolation',
                limits='Excludes rate history, parameter smoothing, filters and full plugin lifecycle')

if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('binary',type=Path)
    parser.add_argument('library',type=Path)
    parser.add_argument('--output',type=Path)
    args = parser.parse_args()
    report = json.dumps(compare(args.binary,args.library),indent=2)+'\n'
    if args.output:
        args.output.write_text(report)
    print(report,end='')
