#!/usr/bin/env python3
"""Original 64-frame meter node, supplied model get/publication callbacks."""
import argparse,ctypes as C,json,random,struct
from pathlib import Path
from native_noise_v2_probe import NativeNoiseToneV2
from compare_native_master_loudness_v2 import Meter
from compare_native_digital_preamp import SHA256

def compare(binary,library):
 n=NativeNoiseToneV2(binary);lib=C.CDLL(str(library.resolve()))
 lib.rs_master_loudness_v2_prepare.argtypes=[C.POINTER(Meter),C.c_float,C.c_int,C.c_float,C.c_float]
 lib.rs_master_loudness_v2_block.argtypes=[C.POINTER(Meter),C.POINTER(C.POINTER(C.c_float)),C.POINTER(C.c_float),C.c_float]
 lib.rs_master_loudness_v2_block.restype=C.c_float
 seconds=3.;published=[];events=[];model=C.create_string_buffer(32)
 get=C.CFUNCTYPE(C.c_float,C.c_void_p,C.c_int)(lambda *_:seconds)
 write=C.CFUNCTYPE(None,C.c_void_p,C.c_float)(lambda _,v:published.append(v))
 access=C.CFUNCTYPE(C.c_void_p,C.c_void_p)(lambda _:C.addressof(model))
 commit=C.CFUNCTYPE(None,C.c_void_p)(lambda _:events.append('publish'))
 for addr,fn in ((0x60f750,get),(0x12c2e0,write),(0x60f450,access),(0x60fd50,commit)):
  n.image[addr:addr+12]=b'\x48\xb8'+struct.pack('<Q',C.cast(fn,C.c_void_p).value)+b'\xff\xe0'
 stub=0x14e4354;slot=stub+6+struct.unpack_from('<i',n.image,stub+2)[0]
 struct.pack_into('<Q',n.image,slot,C.cast(n.libm.log10f,C.c_void_p).value)
 prepare=C.CFUNCTYPE(None,C.c_void_p,C.c_int,C.c_float,C.c_float,C.c_float)(n.base+0x3b20c0)
 run=C.CFUNCTYPE(None,C.c_void_p,C.c_void_p)(n.base+0x530440)
 rng=random.Random(921);blocks=materialized=0
 for fs in (1000,22050,44100,48000,96000,192000,1536000):
  for channels in (1,2,8):
   state=C.create_string_buffer(0x580);s=Meter();seconds=3.
   prepare(C.addressof(state)+0x418,channels,fs,seconds,4)
   lib.rs_master_loudness_v2_prepare(C.byref(s),fs,channels,seconds,4)
   struct.pack_into('<f',state,0x568,seconds);struct.pack_into('<i',state,0x14c,channels)
   for block in range(160):
    if block in (31,60,90):seconds={31:.001,60:.1,90:3.}[block]
    activity=0. if block<3 or 32<=block<60 or block>=92 else (.7 if block%3 else -.4)
    arr=[(C.c_float*64)(*[rng.uniform(-1,1) for _ in range(64)]) for _ in range(channels)]
    carr=[(C.c_float*64)(*a) for a in arr]
    ptrs=(C.POINTER(C.c_float)*channels)(*arr);cptrs=(C.POINTER(C.c_float)*channels)(*carr)
    buf=C.create_string_buffer(32);struct.pack_into('<Q',buf,8,C.addressof(ptrs));struct.pack_into('<i',buf,16,channels);struct.pack_into('<f',buf,24,activity)
    published.clear();events.clear();run(state,buf)
    ca=C.c_float(activity);value=lib.rs_master_loudness_v2_block(C.byref(s),cptrs,C.byref(ca),seconds)
    assert len(published)==1 and events==['publish']
    assert struct.pack('<f',value)==struct.pack('<f',published[0]),(fs,channels,block,value,published)
    assert struct.pack('<f',ca.value)==buf.raw[24:28]
    assert state.raw[0x450:0x568]==bytes(s)[0x38:0x150],(fs,channels,block,'state')
    for a,b in zip(arr,carr):assert bytes(a)==bytes(b)
    materialized+=activity==0 and ca.value==1;blocks+=1
 return dict(binary_sha256=SHA256,blocks=blocks,cases=21,materialized_silent_blocks=materialized,bitwise_equal=True,scope='Original0x530440 meter-node numeric block, original core helpers, supplied integration-model getter and publication callbacks. Every block emits one float publication and commit; graph activity markers, zero materialization, drain/floor and live integration changes covered. Does not establish GUI Match, presence node, model observer ordering or host behavior.')
if __name__=='__main__':
 p=argparse.ArgumentParser();p.add_argument('binary',type=Path);p.add_argument('library',type=Path);p.add_argument('--output',type=Path);a=p.parse_args();r=compare(a.binary,a.library)
 if a.output:a.output.write_text(json.dumps(r,indent=2)+'\n')
 print(json.dumps(r,indent=2))
