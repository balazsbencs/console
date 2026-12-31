#!/usr/bin/env python3
import ctypes as C,json,struct,argparse,random
from pathlib import Path
from native_image_v2 import map_image
from compare_native_digital_preamp import SHA256
class State(C.Structure):_fields_=[('a',C.c_float),('b',C.c_float),('feedback',C.c_float),('feed',C.c_float),('rate',C.c_float)]
def run(binary,library):
 data,image,segments=map_image(binary);base=C.addressof(C.c_char.from_buffer(image))
 # Original left-channel arithmetic0x4ff45d..0x4ff4d4, unchanged. Shim supplies
 # original state, target stack slot and denormal constant; epilogue exits before
 # unrelated right-channel/control/audio code. No original instructions moved.
 constant=C.c_float(1e-4)
 stub=bytes.fromhex('554889e5534881ec000200004889fbf30f118510feffff48b8')+struct.pack('<Q',C.addressof(constant))+bytes.fromhex('f30f103848b8')+struct.pack('<Q',base+0x4ff45d)+bytes.fromhex('ffe0')
 image[0x10000:0x10000+len(stub)]=stub
 tail=bytes.fromhex('4881c4000200005b5dc3');image[0x10100:0x10100+len(tail)]=tail
 image[0x4ff4d4:0x4ff4d9]=b'\xe9'+struct.pack('<i',(base+0x10100)-(base+0x4ff4d9))
 native=C.CFUNCTYPE(None,C.c_void_p,C.c_float)(base+0x10000)
 lib=C.CDLL(str(library.resolve()));lib.rs_echo_delay_v2_prepare.argtypes=[C.POINTER(State)]+[C.c_float]*3
 lib.rs_echo_delay_v2_tick.argtypes=[C.POINTER(State)]+[C.c_float]*2;lib.rs_echo_delay_v2_tick.restype=C.c_float
 rng=random.Random(652);ticks=0
 for fs in (32000,44100,48000,88200,96000,176400,192000):
  for latency in (0,32,65,191):
   s=State();lib.rs_echo_delay_v2_prepare(C.byref(s),fs,.25,latency);obj=C.create_string_buffer(0x2d00)
   struct.pack_into('<f',obj,0x2c8c,s.a);struct.pack_into('<f',obj,0x2c94,s.b)
   struct.pack_into('<f',obj,0x2cb0,s.feed);struct.pack_into('<f',obj,0x2cb8,s.feedback)
   seconds=.25
   for i in range(10000):
    if i%1000==0:seconds=C.c_float(rng.uniform(.001,8)).value
    target=C.c_float(seconds-C.c_float(latency/fs).value).value
    native(obj,target);value=lib.rs_echo_delay_v2_tick(C.byref(s),seconds,latency)
    a,b=struct.unpack_from('<f',obj,0x2c8c)[0],struct.unpack_from('<f',obj,0x2c94)[0]
    assert (a,b)==(s.a,value),(fs,latency,i,a,b,s.a,value)
    ticks+=1
 return dict(binary_sha256=SHA256,sample_ticks=ticks,bitwise_equal=True,scope='Original left-channel delay smoother0x4ff45d..0x4ff4d4 with supplied target, coefficients/state and explicit latency context; graph/tap65sample adjustment excluded.')
if __name__=='__main__':
 p=argparse.ArgumentParser();p.add_argument('binary',type=Path);p.add_argument('library',type=Path);p.add_argument('--output',type=Path);a=p.parse_args();r=run(a.binary,a.library)
 if a.output:a.output.write_text(json.dumps(r,indent=2)+'\n')
 print(r)
