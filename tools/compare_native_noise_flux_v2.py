#!/usr/bin/env python3
"""Compare two Noise v2 streams against hash-pinned native Drive on Linux x86_64.

The fixture injects settled settings through synthetic ModelStore callbacks.
Target equations are independently evaluated from Lua, not original scheduling.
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

class Bank(C.Structure):
    _fields_ = [('generator', (C.c_ubyte * 40) * 2), ('output', C.c_float * 2)]
class Controls(C.Structure):
    _fields_ = [(k, C.c_float) for k in ('magnitude','amount','flux','tone')] + [('enabled',C.c_int)]
class Settings(C.Structure):
    _fields_ = [('gain',C.c_float*2),('smooth',C.c_float*2)]
class Targets(C.Structure):
    _fields_ = [('level',C.c_float),('tone',C.c_float)]

f = lambda x: C.c_float(x).value
clamp = lambda x,lo=0,hi=1: min(hi,max(lo,x))
def ft(x,lo,hi,a,b,k):
    x=f(clamp(f(f(x-f(lo))/f(f(hi)-f(lo)))));k=f(k)
    y=f(f(x*k)/f(f(f(f(f(k+k)-1)*x)+1)-k))
    return f(f(f(f(b)-f(a))*y)+f(a))
def knob(x,a,b,c,k1,k2):
    return ft(f(x*2),0,1,a,b,k1) if x<.5 else ft(f(f(x-.5)*2),0,1,b,c,k2)
def expected(p):
    scaled=f(f(p.magnitude*p.flux)*ft(p.amount,0,1,0,1,.99))
    gain=f(f(scaled*f(.1))*p.enabled)
    return [gain,gain,knob(scaled,.82929,.82929,.21,.5,.5),f(.79840725806491)]

def compare(binary,library):
    if platform.system()!='Linux' or platform.machine()!='x86_64': raise RuntimeError('Linux x86_64 required')
    data=binary.read_bytes()
    if hashlib.sha256(data).hexdigest()!=SHA256: raise ValueError('Reference hash mismatch')
    image=mmap.mmap(-1,len(data),prot=7);image.write(data)
    base=C.addressof(C.c_char.from_buffer(image));libm=C.CDLL('libm.so.6')
    for stub,name in ((0x14e3f88,'expf'),(0x14e44f2,'powf')):
        slot=stub+6+struct.unpack_from('<i',data,stub+2)[0]
        struct.pack_into('<Q',image,slot,C.cast(getattr(libm,name),C.c_void_p).value)
    reset=C.CFUNCTYPE(None,C.c_void_p,C.c_int32)(base+0x513100)
    drive=C.CFUNCTYPE(None,C.c_void_p,C.c_float)(base+0x3b39b0)
    lib=C.CDLL(str(library.resolve()))
    lib.rs_noise_flux_v2_reset.argtypes=[C.POINTER(Bank),C.c_int32]
    lib.rs_noise_flux_v2_configure.argtypes=[C.POINTER(Controls),C.POINTER(Settings)]
    lib.rs_noise_flux_v2_tick.argtypes=[C.POINTER(Bank),C.c_float,C.POINTER(Settings)]
    lib.rs_noise_flux_v2_apply.argtypes=[C.POINTER(Bank),C.POINTER(Controls),C.POINTER(Targets)]
    ticks=resets=0
    rates=(32000,44100,48000,88200,96000,176400,192000)
    for fs in rates:
      for offset in (0,100):
        handler=C.create_string_buffer(0x15030);store=C.create_string_buffer(8);table=C.create_string_buffer(0x40)
        struct.pack_into('<Q',store,0,C.addressof(table));struct.pack_into('<Q',handler,0x10,C.addressof(store))
        values={}
        getter=C.CFUNCTYPE(C.c_float,C.c_void_p,C.c_int)(lambda _,key:values[key])
        setter=C.CFUNCTYPE(None,C.c_void_p,C.c_int,C.c_float)(lambda _,key,value:values.__setitem__(key,value))
        struct.pack_into('<Q',table,0x38,C.cast(getter,C.c_void_p).value);struct.pack_into('<Q',table,0x30,C.cast(setter,C.c_void_p).value)
        for i in range(2):
            off,key=0x20+i*0x70,10+i*10
            struct.pack_into('<6i',handler,off,key,key+1,key+4,key+3,key+2,-1)
            struct.pack_into('<i',handler,off+0x20,1+i+offset)
            struct.pack_into('<i',handler,off+0x60,ord('O'))
            struct.pack_into('<Q',handler,off+0x68,C.addressof(handler)+off+0x70 if i<1 else 0)
            reset(C.addressof(handler)+off+0x28,1+i+offset)
        struct.pack_into('<Q',handler,0x15020,C.addressof(handler)+0x20)
        bank=Bank();assert lib.rs_noise_flux_v2_reset(C.byref(bank),offset)
        rng=random.Random(fs+offset)
        for tick in range(512):
            p=Controls(*(rng.random() for _ in range(4)),int(tick%11!=0))
            if tick%17==0:p.amount=0
            if tick%19==0:p.magnitude=0
            if tick%23==0:p.flux=0
            if tick%29==0:p.amount=.1;p.magnitude=1
            cfg=Settings();assert lib.rs_noise_flux_v2_configure(C.byref(p),C.byref(cfg))
            settings=expected(p)
            assert bytes(cfg)==struct.pack('<4f',*settings),(tick,'settings',list(cfg.gain)+list(cfg.smooth),settings)
            for i in range(2):
                key=10+i*10
                values.update({key:cfg.gain[i],key+1:0,key+2:cfg.smooth[i],key+3:0})
                struct.pack_into('<f',handler,0x20+i*0x70+0x24,-1)
            if tick in (61,173,399):
                assert lib.rs_noise_flux_v2_reset(C.byref(bank),offset)
                for i in range(2):handler[0x20+i*0x70+0x1c]=b'\1'
                resets+=1
            drive(handler,fs/64);assert lib.rs_noise_flux_v2_tick(C.byref(bank),fs,C.byref(cfg))
            for i in range(2):
                off=0x20+i*0x70+0x28
                assert bytes(bank.generator[i])==handler.raw[off:off+40],(fs,offset,tick,i,'state',bytes(bank.generator[i]).hex(),handler.raw[off:off+40].hex())
                assert struct.pack('<f',bank.output[i])==struct.pack('<f',values[14+i*10]),(fs,offset,tick,i,'out')
            target=Targets();assert lib.rs_noise_flux_v2_apply(C.byref(bank),C.byref(p),C.byref(target))
            n=[values[14+i*10] for i in range(2)]
            targets=[clamp(f(f(p.amount*p.magnitude)+n[0])),clamp(f(p.tone+n[1]))]
            assert bytes(target)==struct.pack('<2f',*targets),(fs,offset,tick,'targets')
            ticks+=1
    image.close()
    return dict(binary_sha256=SHA256,sample_rates=list(rates),seed_offsets=[0,100],seeds=[1,2],ticks=ticks,generator_values=ticks*2,soft_resets=resets,bitwise_state_and_output_equal=True,resource_settings_and_target_cases=ticks,limitations='Synthetic two-node ModelStore, settled resource equations; observer order, sample-player timing and CLAP integration excluded.')
if __name__=='__main__':
    p=argparse.ArgumentParser(description=__doc__);p.add_argument('binary',type=Path);p.add_argument('library',type=Path);p.add_argument('--output',type=Path);a=p.parse_args()
    report=json.dumps(compare(a.binary,a.library),indent=2)+'\n'
    if a.output:a.output.write_text(report)
    print(report,end='')
