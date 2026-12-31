#!/usr/bin/env python3
import argparse,ctypes as C,json,struct,random
from pathlib import Path
from native_codec_v2_probe import NativeCodecV2
from compare_native_digital_preamp import SHA256
class Params(C.Structure):_fields_=[(s,C.c_float) for s in ('amount','mix','packet','variance','transient','fast_feed','fast_feedback','slow_feed','slow_feedback')]+[('frames',C.c_size_t),('fade',C.c_size_t)]
def compare(binary,library):
 lib=C.CDLL(str(library.resolve()));lib.rs_codec_glitch_audio_v2_create.argtypes=[C.c_size_t,C.c_uint32,C.c_uint32];lib.rs_codec_glitch_audio_v2_create.restype=C.c_void_p;lib.rs_codec_glitch_audio_v2_set.argtypes=[C.c_void_p,C.POINTER(Params)];lib.rs_codec_glitch_audio_v2_process.argtypes=[C.c_void_p,C.POINTER(C.c_float),C.POINTER(C.c_float),C.c_size_t];lib.rs_codec_glitch_audio_v2_destroy.argtypes=[C.c_void_p]
 lib.rs_codec_glitch_audio_v2_reset.argtypes=[C.c_void_p]
 rng=random.Random(222);worst=0;cases=0
 for frames,transient in ((64,0),(255,0),(1001,0),(64,.5),(255,.5),(1001,.5)):
  for amount in (.1,.7):
   native=NativeCodecV2(binary);native.state=C.create_string_buffer(0xb00);base=C.addressof(native.state)
   @C.CFUNCTYPE(C.c_float,C.c_void_p)
   def getter(ptr):return {0x160:amount,0x7b8:.8,0x500:1,0x248:.5,0x330:.7,0x418:transient}.get(ptr-base,0)
   for off in (0x60f750,0x60f870):native.image[off:off+12]=b'\x48\xb8'+struct.pack('<Q',C.cast(getter,C.c_void_p).value)+b'\xff\xe0'
   native.image[0x60fd50]=0xc3
   struct.pack_into('<i',native.state,0x14c,2);native.state[0x328]=native.state[0x5e0]=b'\1';struct.pack_into('<3Q',native.state,0xa80,frames,4096,16)
   arrays=[]
   for c in range(2):
    for off in (0x988,0x9b8):
     buf=(C.c_float*4096)();arrays.append(buf);ptr=C.addressof(buf);struct.pack_into('<3Q',native.state,off+c*24,ptr,ptr+4096*4,ptr+4096*4)
    struct.pack_into('<I',native.state,0xa24+c*8,243+c)
   p=Params(amount,.8,.5,.7,transient*4,.01,.99,.001,.999,frames,16);s=lib.rs_codec_glitch_audio_v2_create(4096,243,244);assert lib.rs_codec_glitch_audio_v2_set(s,C.byref(p))
   struct.pack_into('<f',native.state,0xa5c,.01);struct.pack_into('<f',native.state,0xa64,.99);struct.pack_into('<f',native.state,0xa70,.001);struct.pack_into('<f',native.state,0xa78,.999)
   call=C.CFUNCTYPE(None,C.c_void_p,C.c_void_p)(native.base+0x52a490)
   peak=0
   for block in range(512):
    if block==256:
     C.CFUNCTYPE(None,C.c_void_p)(native.base+0x529fc0)(native.state);lib.rs_codec_glitch_audio_v2_reset(s)
    a=(C.c_float*64)(*[rng.uniform(-1,1) for _ in range(64)]);b=(C.c_float*64)(*[rng.uniform(-1,1) for _ in range(64)]);x=(C.c_float*64)(*a);y=(C.c_float*64)(*b);ptrs=(C.c_void_p*2)(C.addressof(a),C.addressof(b));ctx=C.create_string_buffer(32);struct.pack_into('<Q',ctx,8,C.addressof(ptrs));call(native.state,ctx)
    at=0
    for n in ((1,7,13,3,29,11) if block%2 else (64,)):
     lib.rs_codec_glitch_audio_v2_process(s,C.cast(C.byref(x,at*4),C.POINTER(C.c_float)),C.cast(C.byref(y,at*4),C.POINTER(C.c_float)),n);at+=n
    peak=max(peak,max(abs(i-j) for i,j in zip(a,x)),max(abs(i-j) for i,j in zip(b,y)))
   assert peak==0,(frames,amount,peak)
   cases+=1;worst=max(worst,peak);lib.rs_codec_glitch_audio_v2_destroy(s)
 return dict(binary_sha256=SHA256,cases=cases,samples=cases*512*64*2,max_abs_error=worst,passed=True,scope='Original cGlitch repeat audio vs C, supplied physical getters, frame/crossfade size and envelope coefficients; transient sensitivity0/.5, native64 contexts, irregular C partitions and midstream reset; model-advance callback stubbed with fixed params.')
if __name__=='__main__':
 p=argparse.ArgumentParser();p.add_argument('binary',type=Path);p.add_argument('library',type=Path);p.add_argument('--output',type=Path);a=p.parse_args();r=compare(a.binary,a.library)
 if a.output:a.output.write_text(json.dumps(r,indent=2)+'\n')
 print(json.dumps(r))
