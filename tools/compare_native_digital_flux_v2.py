#!/usr/bin/env python3
"""Compare settled v2 Digital Flux composition with the native Drive loop.

Upstream controls are independently evaluated from the shipped declarations.
Notifications/cache invalidation are supplied explicitly, not by ModelStore.
"""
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

class Flux(C.Structure):
    _fields_=[('bits',C.c_ubyte*40),('rate',C.c_ubyte*40),
              ('bit_output',C.c_float),('rate_output',C.c_float)]

f=lambda x:C.c_float(x).value

def amount_curve(x):
    k=f(.99)
    denominator=f(f(f(f(k+k)-1)*x)+1)
    denominator=f(denominator-k)
    return f(f(x*k)/denominator)

def compare(binary,library):
    if platform.system()!='Linux' or platform.machine()!='x86_64':
        raise RuntimeError('Probe requires Linux x86_64')
    data=binary.read_bytes()
    if hashlib.sha256(data).hexdigest()!=SHA256:raise ValueError('Reference hash mismatch')
    image=mmap.mmap(-1,len(data),prot=mmap.PROT_READ|mmap.PROT_WRITE|mmap.PROT_EXEC)
    image.write(data);base=C.addressof(C.c_char.from_buffer(image))
    libm=C.CDLL('libm.so.6')
    for stub,name in ((0x14e3f88,'expf'),(0x14e44f2,'powf')):
        assert data[stub:stub+2]==b'\xff\x25'
        slot=stub+6+struct.unpack_from('<i',data,stub+2)[0]
        struct.pack_into('<Q',image,slot,C.cast(getattr(libm,name),C.c_void_p).value)
    reset=C.CFUNCTYPE(None,C.c_void_p,C.c_int32)(base+0x513100)
    drive=C.CFUNCTYPE(None,C.c_void_p,C.c_float)(base+0x3b39b0)
    lib=C.CDLL(str(library.resolve()))
    lib.rs_digital_flux_reset.argtypes=[C.POINTER(Flux),C.c_int32,C.c_int32]
    lib.rs_digital_flux_tick_v2.argtypes=[C.POINTER(Flux)]+[C.c_float]*4
    lib.rs_digital_flux_targets.argtypes=[C.POINTER(Flux)]+[C.c_float]*3+[C.POINTER(C.c_float)]*2
    ticks=soft_resets=0
    rates=(32000,44100,48000,88200,96000,176400,192000)
    for sample_rate in rates:
        for seeds in ((8,9),(108,109)):
            handler=C.create_string_buffer(0x15030)
            store=C.create_string_buffer(8);vtable=C.create_string_buffer(0x40)
            struct.pack_into('<Q',store,0,C.addressof(vtable))
            struct.pack_into('<Q',handler,0x10,C.addressof(store))
            values={}
            getter=C.CFUNCTYPE(C.c_float,C.c_void_p,C.c_int)(lambda _,key:values[key])
            def write(_,key,value):values[key]=value
            setter=C.CFUNCTYPE(None,C.c_void_p,C.c_int,C.c_float)(write)
            struct.pack_into('<Q',vtable,0x38,C.cast(getter,C.c_void_p).value)
            struct.pack_into('<Q',vtable,0x30,C.cast(setter,C.c_void_p).value)
            for i,seed in enumerate(seeds):
                off=0x20+i*0x70
                struct.pack_into('<6i',handler,off,10+i*10,11+i*10,14+i*10,13+i*10,12+i*10,-1)
                struct.pack_into('<i',handler,off+0x20,seed)
                struct.pack_into('<i',handler,off+0x60,ord('O'))
                struct.pack_into('<Q',handler,off+0x68,C.addressof(handler)+0x90 if i==0 else 0)
                reset(C.addressof(handler)+off+0x28,seed)
            struct.pack_into('<Q',handler,0x15020,C.addressof(handler)+0x20)
            flux=Flux();lib.rs_digital_flux_reset(C.byref(flux),*seeds)
            rng=random.Random(sample_rate+seeds[0])
            for tick in range(512):
                magnitude,amount,depth,balance=(f(rng.random()) for _ in range(4))
                if tick%17==0:depth=0
                if tick%23==0:amount=0
                if tick%29==0:magnitude=0
                if tick<3:magnitude=amount=depth=1;balance=f(tick*.5)
                scaled=f(f(magnitude*depth)*amount_curve(amount))
                smooth=f(f(f(f(.85)-f(.9484))*scaled)+f(.9484))
                for i,sm,weight in ((0,f(.94847450187182),f(.3)),(1,smooth,f(.2))):
                    values.update({10+i*10:f(scaled*weight),11+i*10:0,12+i*10:sm,13+i*10:0})
                    # Stand in for coefficient-invalidating notifications.
                    struct.pack_into('<f',handler,0x20+i*0x70+0x24,-1)
                if tick in (61,173,399):
                    lib.rs_digital_flux_reset(C.byref(flux),*seeds)
                    for i in range(2):handler[0x20+i*0x70+0x1c]=b'\x01'
                    soft_resets+=1
                drive(handler,f(sample_rate/64))
                lib.rs_digital_flux_tick_v2(C.byref(flux),sample_rate,magnitude,depth,amount)
                for i,state,output in ((0,flux.bits,flux.bit_output),(1,flux.rate,flux.rate_output)):
                    off=0x20+i*0x70+0x28
                    assert bytes(handler[off:off+40])==bytes(state),(sample_rate,seeds,tick,i)
                    assert struct.pack('<f',values[14+i*10])==struct.pack('<f',output)
                rate_weight=min(1,f(2-f(balance+balance)))
                bit_weight=min(1,f(balance+balance))
                scaled_amount=f(magnitude*amount)
                expected_bits=max(0,min(1,f(f(bit_weight*scaled_amount)+values[14])))
                expected_rate=max(0,min(1,f(f(rate_weight*scaled_amount)+values[24])))
                bits,rate=C.c_float(),C.c_float()
                lib.rs_digital_flux_targets(C.byref(flux),magnitude,amount,balance,C.byref(bits),C.byref(rate))
                assert struct.pack('<2f',bits.value,rate.value)==struct.pack('<2f',expected_bits,expected_rate)
                ticks+=1
    image.close()
    return dict(binary_sha256=SHA256,scenarios=len(rates)*2,ticks=ticks,noise_outputs=ticks*2,
                targets=ticks*2,soft_resets=soft_resets,max_absolute_error=0,all_noise_state_bytes_equal=True,
                limits='Synthetic two-record handler; explicit notifications and independent resource-formula inputs; excludes full ModelStore scheduler and host')

if __name__=='__main__':
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument('binary',type=Path);parser.add_argument('library',type=Path)
    parser.add_argument('--output',type=Path);args=parser.parse_args()
    report=json.dumps(compare(args.binary,args.library),indent=2)+'\n'
    if args.output:args.output.write_text(report)
    print(report,end='')
