#!/usr/bin/env python3
import argparse,ctypes as C,json,struct
from pathlib import Path
from native_codec_v2_probe import NativeCodecV2
from compare_native_codec_glitch_audio_v2 import Params
from compare_native_digital_preamp import SHA256

def compare(binary,library):
 lib=C.CDLL(str(library.resolve()));lib.rs_codec_glitch_prepare_v2.argtypes=[C.POINTER(Params),C.c_float,C.c_float,C.c_size_t];lib.rs_codec_glitch_seed_v2.argtypes=[C.c_int];lib.rs_codec_glitch_seed_v2.restype=C.c_uint
 n=NativeCodecV2(binary);n.state=C.create_string_buffer(0xb00);base=C.addressof(n.state);target=[20];rangebuf=C.create_string_buffer(64);struct.pack_into('<f',rangebuf,0x24,1000)
 @C.CFUNCTYPE(C.c_float,C.c_void_p)
 def getter(ptr):return 33 if ptr==base+0x5e8 else 34
 @C.CFUNCTYPE(C.c_float,C.c_void_p)
 def physical(ptr):return target[0]
 @C.CFUNCTYPE(C.c_void_p,C.c_void_p)
 def range_getter(ptr):return C.addressof(rangebuf)
 for off,fn in ((0x60f750,physical),(0x60f870,getter),(0x60f450,range_getter)):n.image[off:off+12]=b'\x48\xb8'+struct.pack('<Q',C.cast(fn,C.c_void_p).value)+b'\xff\xe0'
 call=C.CFUNCTYPE(None,C.c_void_p)(n.base+0x529920);cases=0
 for rate in (32000,44100,48000,88200,96000,176400,192000):
  for ms in (.01,1,7.3,20,100,1000):
   struct.pack_into('<f',n.state,0xe8,rate);struct.pack_into('<f',n.state,0xa58,.49);struct.pack_into('<f',n.state,0xa6c,.49);target[0]=ms;call(n.state);p=Params();cap=struct.unpack_from('<Q',n.state,0xa88)[0]
   assert lib.rs_codec_glitch_prepare_v2(C.byref(p),rate,ms,cap)
   assert p.frames==struct.unpack_from('<Q',n.state,0xa80)[0] and p.fade==struct.unpack_from('<Q',n.state,0xa90)[0]
   for field,off in (('fast_feed',0xa5c),('fast_feedback',0xa64),('slow_feed',0xa70),('slow_feedback',0xa78)):assert getattr(p,field)==struct.unpack_from('<f',n.state,off)[0]
   assert lib.rs_codec_glitch_seed_v2(33)==struct.unpack_from('<I',n.state,0xa24)[0] and lib.rs_codec_glitch_seed_v2(34)==struct.unpack_from('<I',n.state,0xa2c)[0];cases+=1
 return dict(binary_sha256=SHA256,cases=cases,passed=True,scope='Original cGlitch audio prepare vs C frame/fade/envelope/seed formulas; supplied normalized clamps .49, range max1000ms and seed model33/34; bitwise.')
if __name__=='__main__':
 p=argparse.ArgumentParser();p.add_argument('binary',type=Path);p.add_argument('library',type=Path);p.add_argument('--output',type=Path);a=p.parse_args();r=compare(a.binary,a.library)
 if a.output:a.output.write_text(json.dumps(r,indent=2)+'\n')
 print(json.dumps(r))
