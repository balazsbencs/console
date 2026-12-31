#!/usr/bin/env python3
"""Compare four Magnetic v2 streams against hash-pinned native Drive on Linux x86_64.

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
    _fields_ = [('generator', (C.c_ubyte * 40) * 4), ('output', C.c_float * 4)]
class Controls(C.Structure):
    _fields_ = [(k, C.c_float) for k in ('magnitude','flux','amount','balance','dropouts')] + [(k,C.c_int) for k in ('module_enabled','magnetic_mode','feedback_gate')]
class Settings(C.Structure):
    _fields_ = [('gain',C.c_float*4),('smooth',C.c_float*4)]
class Targets(C.Structure):
    _fields_ = [(k,C.c_float) for k in ('depth','wear_depth','depth_steer','dropout_steer','wear_gain','wear_pan','dropout_amount','dropout_min','dropout_max')] + [('dsp_enabled',C.c_int)]
f = lambda x: C.c_float(x).value
clamp = lambda x,lo=0,hi=1: min(hi,max(lo,x))
def ft(x,lo,hi,a,b,k):
    x=f(clamp(f(f(x-f(lo))/f(f(hi)-f(lo)))));k=f(k)
    y=f(f(x*k)/f(f(f(f(f(k+k)-1)*x)+1)-k))
    return f(f(f(f(b)-f(a))*y)+f(a))
def knob(x,a,b,c,k1,k2):
    return ft(f(x*2),0,1,a,b,k1) if x<.5 else ft(f(f(x-.5)*2),0,1,b,c,k2)
def expected(p):
    curved=ft(p.amount,0,1,0,1,.99)
    scaled=f(f(p.magnitude*p.flux)*curved)
    amount=f(p.amount*p.magnitude)
    gate=int(p.module_enabled and amount>0 and p.magnetic_mode and p.feedback_gate)
    d=f(p.dropouts*f(ft(amount,0,.1,0,1,.75)*p.magnitude))
    gains=[f(x*gate) for x in (knob(scaled,0,.17,.5,.9,.5),f(.87837785),f(.44),f(.4))]
    smooth=[ft(scaled,0,1,.83,.5,.5),ft(d,0,1,.3,.05,.15),ft(scaled,0,1,.91,.4,.5),f(.837)]
    return scaled,amount,gate,d,gains+smooth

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
    lib.rs_loss_flux_v2_reset.argtypes=[C.POINTER(Bank),C.c_int32]
    lib.rs_loss_flux_v2_configure.argtypes=[C.POINTER(Controls),C.POINTER(Settings)]
    lib.rs_loss_flux_v2_tick.argtypes=[C.POINTER(Bank),C.c_float,C.POINTER(Settings)]
    lib.rs_loss_flux_v2_apply.argtypes=[C.POINTER(Bank),C.POINTER(Controls),C.POINTER(Targets)]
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
        for i in range(4):
            off,key=0x20+i*0x70,10+i*10
            struct.pack_into('<6i',handler,off,key,key+1,key+4,key+3,key+2,-1)
            struct.pack_into('<i',handler,off+0x20,11+i+offset)
            struct.pack_into('<i',handler,off+0x60,ord('O') if i!=1 else ord('N'))
            struct.pack_into('<Q',handler,off+0x68,C.addressof(handler)+off+0x70 if i<3 else 0)
            reset(C.addressof(handler)+off+0x28,11+i+offset)
        struct.pack_into('<Q',handler,0x15020,C.addressof(handler)+0x20)
        bank=Bank();assert lib.rs_loss_flux_v2_reset(C.byref(bank),offset)
        rng=random.Random(fs+offset)
        for tick in range(512):
            p=Controls(*(rng.random() for _ in range(5)),int(tick%11!=0),int(tick%7!=0),int(tick%13!=0))
            if tick%17==0:p.amount=0
            if tick%19==0:p.magnitude=0
            if tick%23==0:p.flux=0
            if tick%29==0:p.amount=.1;p.magnitude=1
            cfg=Settings();assert lib.rs_loss_flux_v2_configure(C.byref(p),C.byref(cfg))
            scaled,amount,gate,d,settings=expected(p)
            assert bytes(cfg)==struct.pack('<8f',*settings),(tick,'settings',list(cfg.gain)+list(cfg.smooth),settings)
            for i in range(4):
                key=10+i*10
                values.update({key:cfg.gain[i],key+1:f(.424324 if i==1 else 0),key+2:cfg.smooth[i],key+3:f(.656756758 if i==1 else .5)})
                struct.pack_into('<f',handler,0x20+i*0x70+0x24,-1)
            if tick in (61,173,399):
                assert lib.rs_loss_flux_v2_reset(C.byref(bank),offset)
                for i in range(4):handler[0x20+i*0x70+0x1c]=b'\1'
                resets+=1
            drive(handler,fs/64);assert lib.rs_loss_flux_v2_tick(C.byref(bank),fs,C.byref(cfg))
            for i in range(4):
                off=0x20+i*0x70+0x28
                assert bytes(bank.generator[i])==handler.raw[off:off+40],(fs,offset,tick,i,'state',bytes(bank.generator[i]).hex(),handler.raw[off:off+40].hex())
                assert struct.pack('<f',bank.output[i])==struct.pack('<f',values[14+i*10]),(fs,offset,tick,i,'out')
            target=Targets();assert lib.rs_loss_flux_v2_apply(C.byref(bank),C.byref(p),C.byref(target))
            n=[values[14+i*10] for i in range(4)]
            wear=1 if p.balance<.5 else f(f(1-p.balance)*2)
            flutter=1 if p.balance>.5 else f(p.balance*2)
            targets=[f(flutter*amount),f(wear*amount),clamp(f(clamp(f(.5+n[0]),-1,1)+ft(scaled,0,.5,-.5,0,.75))),clamp(f(0.+n[1])),clamp(f(0.+n[2]),-1,1),clamp(f(0.+n[3]),-1,1),d,ft(d,0,1,.1,.68,.5),ft(d,0,1,.25,.88,.5)]
            assert bytes(target)[:36]==struct.pack('<9f',*targets),(fs,offset,tick,'targets',struct.unpack('<9f',bytes(target)[:36]),targets)
            assert target.dsp_enabled==gate
            if p.flux==0:assert target.depth_steer==0
            ticks+=1
    relation=C.CFUNCTYPE(None,C.c_void_p,C.c_int,C.c_int)(base+0x3cba90)
    # Native AddAndClamp opcode 'g', independent of the four-stream fixture.
    relation_cases=0
    struct.pack_into('<4i',handler,0x20,0,1,-1,2)
    struct.pack_into('<i',handler,0x80,ord('g'))
    rng=random.Random(67)
    for a,b in [(0,-.5),(.5,-.5),(1,1),(-1,-1)]+[(rng.uniform(-1,1),rng.uniform(-.5,0)) for _ in range(1000)]:
        values[0],values[1]=f(a),f(b)
        relation(handler,0,0)
        assert struct.pack('<f',values[-1])==struct.pack('<f',clamp(f(f(a)+f(b))))
        relation_cases+=1
    image.close()
    return dict(native_add_and_clamp_cases=relation_cases,binary_sha256=SHA256,sample_rates=list(rates),seed_offsets=[0,100],seeds=[11,12,13,14],ticks=ticks,generator_values=ticks*4,soft_resets=resets,bitwise_state_and_output_equal=True,resource_settings_and_target_cases=ticks,limitations='Synthetic four-node ModelStore, settled resource equations; original observer order, cFlutter v2 audio and CLAP integration excluded.')
if __name__=='__main__':
    p=argparse.ArgumentParser(description=__doc__);p.add_argument('binary',type=Path);p.add_argument('library',type=Path);p.add_argument('--output',type=Path);a=p.parse_args()
    report=json.dumps(compare(a.binary,a.library),indent=2)+'\n'
    if a.output:a.output.write_text(report)
    print(report,end='')
