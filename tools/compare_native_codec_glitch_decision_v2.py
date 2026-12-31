#!/usr/bin/env python3
import argparse,ctypes as C,json,struct
from pathlib import Path
from native_codec_v2_probe import NativeCodecV2
from compare_native_digital_preamp import SHA256
class State(C.Structure):_fields_=[('rng',C.c_uint32),('active',C.c_int),('length',C.c_size_t)]
def compare(binary,library):
 lib=C.CDLL(str(library.resolve()));fn=lib.rs_codec_glitch_decide_v2;fn.argtypes=[C.POINTER(State),C.c_float,C.c_float,C.c_float,C.c_float,C.c_size_t,C.c_size_t]
 native=NativeCodecV2(binary);native.state=C.create_string_buffer(0xb00);base=C.addressof(native.state)
 @C.CFUNCTYPE(C.c_float,C.c_void_p)
 def getter(ptr):return .5 if ptr==base+0x248 else .7
 address=C.cast(getter,C.c_void_p).value
 for off in (0x60f750,0x60f870):native.image[off:off+12]=b'\x48\xb8'+struct.pack('<Q',address)+b'\xff\xe0'
 call=C.CFUNCTYPE(C.c_uint64,C.c_void_p,C.c_size_t,C.c_float,C.c_float)(native.base+0x52a240);cases=0
 # Prepared model getters supplied .5 packet-size control and .7 variance.
 for amount in (0,.05,.2,.7,1):
  for transient in (0,.1,.7):
   for frames in (1,64,1001,2048):
    struct.pack_into('<Q',native.state,0xa80,frames);struct.pack_into('<Q',native.state,0xa88,4096);struct.pack_into('<I',native.state,0xa24,243);native.state[0xa28]=b'\0';state=State(243,0,0)
    for i in range(500):
     want=call(native.state,0,amount,transient)&255;got=fn(C.byref(state),amount,transient,.5,.7,frames,4096)
     assert got==want and state.rng==struct.unpack_from('<I',native.state,0xa24)[0],(amount,transient,frames,i)
     if got:assert state.length==struct.unpack_from('<Q',native.state,0x9f8)[0]
     cases+=1
 return dict(binary_sha256=SHA256,decisions=cases,passed=True,scope='Original cGlitch decision0x52a240 vs C, supplied physical getters .5/.7; exact state/RNG/repeat length. Packet audio/transient extraction excluded.')
if __name__=='__main__':
 p=argparse.ArgumentParser();p.add_argument('binary',type=Path);p.add_argument('library',type=Path);p.add_argument('--output',type=Path);a=p.parse_args();r=compare(a.binary,a.library)
 if a.output:a.output.write_text(json.dumps(r,indent=2)+'\n')
 print(json.dumps(r))
