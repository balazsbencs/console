#!/usr/bin/env python3
"""Check v2 NoiseGen primitives and the declared Digital Flux seeds."""
import argparse
import ctypes as C
import hashlib
import json
import mmap
from pathlib import Path
import platform
import itertools
import struct
from compare_native_digital_preamp import SHA256


def compare(binary,library):
    if platform.system()!='Linux' or platform.machine()!='x86_64':
        raise RuntimeError('Probe requires Linux x86_64')
    data=binary.read_bytes()
    if hashlib.sha256(data).hexdigest()!=SHA256:raise ValueError('Reference hash mismatch')
    image=mmap.mmap(-1,len(data),prot=mmap.PROT_READ|mmap.PROT_WRITE|mmap.PROT_EXEC)
    image.write(data);base=C.addressof(C.c_char.from_buffer(image))
    native=C.CFUNCTYPE(None,C.c_void_p,C.c_int32)(base+0x513100)
    port=C.CDLL(str(library.resolve())).rs_noisegen_reset
    port.argtypes=[C.c_void_p,C.c_int32];port.restype=None
    states={}
    for seed in (8,9,108,109):
        expected=C.create_string_buffer(bytes([0x5a])*40,40)
        actual=C.create_string_buffer(bytes([0x5a])*40,40)
        native(expected,seed);port(actual,seed)
        assert bytes(expected)==bytes(actual),seed
        states[str(seed)]=bytes(actual).hex()
    libm=C.CDLL('libm.so.6')
    for stub,name in ((0x14e3f88,'expf'),(0x14e44f2,'powf')):
        assert data[stub:stub+2]==b'\xff\x25'
        slot=stub+6+struct.unpack_from('<i',data,stub+2)[0]
        struct.pack_into('<Q',image,slot,C.cast(getattr(libm,name),C.c_void_p).value)
    params_type=C.CFUNCTYPE(None,C.c_void_p,C.c_float,C.c_float,C.c_float,C.c_float,C.c_bool,C.c_float)
    native_params=params_type(base+0x513130)
    native_value=C.CFUNCTYPE(C.c_float,C.c_void_p)(base+0x513370)
    module=C.CDLL(str(library.resolve()))
    port_params=module.rs_noisegen_set_params_v2;port_params.argtypes=params_type._argtypes_;port_params.restype=None
    port_value=module.rs_noisegen_get_value;port_value.argtypes=[C.c_void_p];port_value.restype=C.c_float
    samples=cases=0
    for seed,rate,smooth,chaos,decay,bipolar in itertools.product(
            (8,9,108,109),(44100,48000,96000,192000),(.85,.9484,.94847450187182),
            (0,.3,.9),(0,.7),(False,True)):
        expected=C.create_string_buffer(40);actual=C.create_string_buffer(40)
        native(expected,seed);port(actual,seed)
        args=(.2,chaos,smooth,decay,bipolar,rate/64)
        native_params(expected,*args);port_params(actual,*args)
        assert bytes(expected)==bytes(actual),('params',args,bytes(expected).hex(),bytes(actual).hex())
        for _ in range(64):
            a=native_value(expected);b=port_value(actual)
            assert struct.pack('<f',a)==struct.pack('<f',b) and bytes(expected)==bytes(actual),('value',args,a,b)
            samples+=1
        cases+=1
    image.close()
    return dict(binary_sha256=SHA256,seeds=[8,9,108,109],state_bytes_equal=True,output_bits_equal=True,parameter_cases=cases,output_samples=samples,
                states=states,limits='Isolated reset, params and values; seed selection established separately by Lua and parser inspection')

if __name__=='__main__':
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument('binary',type=Path);parser.add_argument('library',type=Path)
    parser.add_argument('--output',type=Path);args=parser.parse_args()
    report=json.dumps(compare(args.binary,args.library),indent=2)+'\n'
    if args.output:args.output.write_text(report)
    print(report,end='')
