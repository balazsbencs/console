#!/usr/bin/env python3
"""Compare original Noise gain ramp and seeded seek with supplied callbacks."""
import argparse
import ctypes as C
import json
from pathlib import Path
import random
import struct
from native_noise_v2_probe import NativeNoiseToneV2
from compare_native_digital_preamp import SHA256

class Level(C.Structure):
    _fields_ = [(k,C.c_float) for k in ('start','target','current','step','max_step','min_step')] + [(k,C.c_int) for k in ('batches','count','position')]


def wrapper(native, entry, offset=256, extra=b''):
    address=C.addressof(C.c_char.from_buffer(native.shim))
    prologue=bytes.fromhex('554889e54157415641554154534881ec280a00004989fd')
    code=prologue+extra+b'\x48\xb8'+struct.pack('<Q',native.base+entry)+b'\xff\xe0'
    native.shim[offset:offset+len(code)]=code
    return C.CFUNCTYPE(None,C.c_void_p)(address+offset),address+128


def compare(binary,library):
    lib=C.CDLL(str(library.resolve()))
    lib.rs_noise_level_v2_prepare.argtypes=[C.POINTER(Level),C.c_float]
    lib.rs_noise_level_v2_tick.argtypes=[C.POINTER(Level),C.c_float];lib.rs_noise_level_v2_tick.restype=C.c_float
    lib.rs_noise_seek_v2.argtypes=[C.c_int32,C.c_uint32];lib.rs_noise_seek_v2.restype=C.c_uint32
    native=NativeNoiseToneV2(binary)
    tick,ret=wrapper(native,0x558d85)
    native.image[0x558ef0:0x558efc]=b'\x48\xb8'+struct.pack('<Q',ret)+b'\xff\xe0'
    rng=random.Random(920);ticks=0
    for fs in (1000,22050,44100,44117,48000,48001,96000,192000,1536000):
        native.prepare(fs,.5);native.f32(0xab4,.0001)
        struct.pack_into('<i',native.state,0xac0,-1)
        s=Level();assert lib.rs_noise_level_v2_prepare(C.byref(s),fs)
        target=0
        for i in range(4096):
            if i%17==0:target=C.c_float(rng.choice((0,1,rng.random(),.00001,.001,.1,.5))).value
            native.f32(0xae4,target);tick(native.state)
            actual=lib.rs_noise_level_v2_tick(C.byref(s),target)
            want=struct.unpack_from('<f',native.state,0xaa8)[0]
            assert struct.pack('<f',actual)==struct.pack('<f',want),(fs,i,target,actual,want)
            for k,off in (('start',0xaa0),('target',0xaa4),('current',0xaa8),('step',0xaac),('max_step',0xab0),('min_step',0xab4)):
                assert struct.pack('<f',getattr(s,k))==native.state.raw[off:off+4],(fs,i,k)
            assert (s.batches,s.count,s.position)==struct.unpack_from('<3i',native.state,0xab8)
            ticks+=1
    seek=NativeNoiseToneV2(binary)
    run,ret=wrapper(seek,0x558c14,extra=bytes.fromhex('48897da8'))
    seek.image[0x558d85:0x558d91]=b'\x48\xb8'+struct.pack('<Q',ret)+b'\xff\xe0'
    count=0;observed=[];frames=0
    get=C.CFUNCTYPE(C.c_int,C.c_void_p)(lambda _:frames)
    put=C.CFUNCTYPE(None,C.c_void_p,C.c_int)(lambda _,pos:observed.append(pos))
    for entry,fn in ((0x569360,get),(0x569b00,put)):
        seek.image[entry:entry+12]=b'\x48\xb8'+struct.pack('<Q',C.cast(fn,C.c_void_p).value)+b'\xff\xe0'
    for seed in (0,1,2,3,100,101,-1,-2147483648,2147483647,*[rng.randrange(-2147483648,2147483648) for _ in range(128)]):
        struct.pack_into('<i',seek.state,0x334,seed)
        for frames in (1,63,64,65,1000,44100,800832,1234752,2147483647):
            run(seek.state)
            actual=lib.rs_noise_seek_v2(seed,frames)
            assert actual==observed[-1],(seed,frames,actual,observed[-1])
            assert actual<frames and actual%64==0
            count+=1
    return dict(binary_sha256=SHA256,gain_ticks=ticks,seek_cases=count,bitwise_equal=True,
                scope='Original gain0x558d85..0x558eef and seek0x558c14..0x558d84; supplied seed, frame-count and seek callbacks. Full constructor, source refill, stack loop and original host excluded.')

if __name__=='__main__':
    p=argparse.ArgumentParser(description=__doc__);p.add_argument('binary',type=Path);p.add_argument('library',type=Path);p.add_argument('--output',type=Path)
    a=p.parse_args();r=compare(a.binary,a.library)
    if a.output:a.output.write_text(json.dumps(r,indent=2)+'\n')
    print(json.dumps(r,indent=2))
