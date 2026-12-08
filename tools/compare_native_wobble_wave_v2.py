#!/usr/bin/env python3
"""Compare v2 Wobble waveform and phase-warp functions with the C port."""
import argparse
import ctypes as C
import hashlib
import json
import mmap
from pathlib import Path
import platform
import random
import struct
from compare_native_digital_preamp import SHA256


def compare(binary,library):
    if platform.system()!='Linux' or platform.machine()!='x86_64':
        raise RuntimeError('Probe requires Linux x86_64')
    data=binary.read_bytes()
    if hashlib.sha256(data).hexdigest()!=SHA256:raise ValueError('Reference hash mismatch')
    image=mmap.mmap(-1,len(data),prot=mmap.PROT_READ|mmap.PROT_WRITE|mmap.PROT_EXEC)
    image.write(data);base=C.addressof(C.c_char.from_buffer(image))
    addresses=[0x483d60]+list(struct.unpack_from('<11Q',data,0x180aec0))
    native=[C.CFUNCTYPE(C.c_float,C.c_void_p,C.c_float)(base+a) for a in addresses]
    warp=C.CFUNCTYPE(C.c_float,C.c_float,C.c_float)(base+0x5160b0)
    lib=C.CDLL(str(library.resolve()))
    port=lib.retro_wobble_wave_sample
    port.argtypes=[C.c_uint,C.c_float,C.c_float];port.restype=C.c_float
    port_warp=lib.retro_wobble_wave_warp
    port_warp.argtypes=[C.c_float,C.c_float];port_warp.restype=C.c_float
    rng=random.Random(923)
    phases=[i/1024 for i in range(1025)]+[rng.random() for _ in range(1024)]
    phases.extend([.167,.333,.5,.667,.833,.25,.75])
    wave_cases=warp_cases=0
    for shape in range(12):
        for morph in (0,.01,.25,.5,.75,.99,1):
            context=C.c_float(morph)
            for phase in phases:
                expected=native[shape](C.byref(context),phase)
                actual=port(shape,phase,morph)
                assert struct.pack('<f',expected)==struct.pack('<f',actual),(shape,morph,phase,expected,actual)
                wave_cases+=1
    for amount in (.01,.1,.25,.49,.5,.51,.75,.9,.99):
        for phase in phases:
            expected=warp(phase,amount);actual=port_warp(phase,amount)
            assert struct.pack('<f',expected)==struct.pack('<f',actual),('warp',amount,phase,expected,actual)
            warp_cases+=1
    image.close()
    return dict(binary_sha256=SHA256,shapes=12,wave_cases=wave_cases,warp_cases=warp_cases,
                max_absolute_error=0,bitwise_equal=True,
                limits='Isolated waveform and warp functions; excludes v2 delay, modulation, smoothing, transport and model lifecycle')

if __name__=='__main__':
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument('binary',type=Path);parser.add_argument('library',type=Path)
    parser.add_argument('--output',type=Path);args=parser.parse_args()
    report=json.dumps(compare(args.binary,args.library),indent=2)+'\n'
    if args.output:args.output.write_text(report)
    print(report,end='')
