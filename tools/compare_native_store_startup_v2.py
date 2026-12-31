#!/usr/bin/env python3
"""Original Store InstanceId seed setup; synthetic create/write and OS atomic ABI."""
import argparse
import ctypes as C
import json
import mmap
from pathlib import Path
import struct
from native_codec_v2_probe import NativeCodecV2
from compare_native_digital_preamp import SHA256

def compare(binary):
 n=NativeCodecV2(binary);state=C.create_string_buffer(0x210);table=C.create_string_buffer(0x40)
 struct.pack_into('<Q',state,0,C.addressof(table));events=[]
 def create(_,name,flags):
  events.append(('create',C.string_at(name).decode(),flags));return 77
 def put(_,key,value):events.append(('write',key,value))
 def increment(pointer):
  p=C.c_int32.from_address(pointer);p.value=C.c_int32(p.value+1).value;return p.value
 make=C.CFUNCTYPE(C.c_int,C.c_void_p,C.c_void_p,C.c_int)(create)
 write=C.CFUNCTYPE(None,C.c_void_p,C.c_int,C.c_float)(put)
 atomic=C.CFUNCTYPE(C.c_int32,C.c_void_p)(increment)
 struct.pack_into('<Q',table,0,C.cast(make,C.c_void_p).value);struct.pack_into('<Q',table,0x30,C.cast(write,C.c_void_p).value)
 stub=0x14e37d2;slot=stub+6+struct.unpack_from('<i',n.image,stub+2)[0]
 struct.pack_into('<Q',n.image,slot,C.cast(atomic,C.c_void_p).value)
 shim=mmap.mmap(-1,4096,prot=7);base=C.addressof(C.c_char.from_buffer(shim))
 pro=bytes.fromhex('554889e54157415641554154534883ec384989ff')
 code=pro+b'\x48\xb8'+struct.pack('<Q',n.base+0x612f43)+b'\xff\xe0';shim[:len(code)]=code
 end=bytes.fromhex('4883c4385b415c415d415e415f5dc3');shim[128:128+len(end)]=end
 n.image[0x612f85:0x612f91]=b'\x48\xb8'+struct.pack('<Q',base+128)+b'\xff\xe0'
 run=C.CFUNCTYPE(None,C.c_void_p)(base);get=C.CFUNCTYPE(C.c_int32,C.c_void_p)(n.base+0x615240)
 results=[]
 for start in (0,1,7,100,123456):
  struct.pack_into('<i',n.image,0x1a23108,start)
  for ordinal in range(start,start+4):
   events.clear();run(state)
   assert get(state)==ordinal
   assert events==[('create','InstanceId',0),('write',77,float(ordinal))],events
   assert struct.unpack_from('<i',n.image,0x1a23108)[0]==ordinal+1
   results.append(ordinal)
 return dict(binary_sha256=SHA256,cases=len(results),passed=True,seed_source='Store+0x204 copies pre-increment global InstanceId counter at image+0x1a23108; Getter0x615240 returns it. Both Noise constructors on same Store receive same seek seed.',scope='Original ctor segment0x612f43..0x612f84 and original getter, supplied create/write and OSAtomicIncrement32Barrier callback. Full Store ctor, actual per-plugin Store creation sequence, concurrency and host excluded.')
if __name__=='__main__':
 p=argparse.ArgumentParser(description=__doc__);p.add_argument('binary',type=Path);p.add_argument('--output',type=Path);a=p.parse_args();r=compare(a.binary)
 if a.output:a.output.write_text(json.dumps(r,indent=2)+'\n')
 print(json.dumps(r,indent=2))
