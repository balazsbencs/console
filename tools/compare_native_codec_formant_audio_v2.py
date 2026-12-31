#!/usr/bin/env python3
import argparse,ctypes as C,json,random,struct,math
from pathlib import Path
from native_codec_v2_probe import NativeCodecV2
from compare_native_digital_preamp import SHA256

def compare(binary,library):
 lib=C.CDLL(str(library.resolve()));callback=C.CFUNCTYPE(None,C.c_void_p,C.POINTER(C.c_float),C.c_uint)
 for name in ('stft','formant'):
  f=getattr(lib,'rs_codec_'+name+'_v2_create');f.argtypes=[C.c_uint];f.restype=C.c_void_p
  getattr(lib,'rs_codec_'+name+'_v2_destroy').argtypes=[C.c_void_p]
 lib.rs_codec_stft_v2_process.argtypes=[C.c_void_p,C.POINTER(C.c_float),C.c_size_t]
 lib.rs_codec_stft_v2_set_processor.argtypes=[C.c_void_p,callback,C.c_void_p]
 lib.rs_codec_formant_v2_process.argtypes=[C.c_void_p,C.POINTER(C.c_float),C.c_float,C.c_float,C.c_float,C.c_void_p]
 rng=random.Random(243);worst=0;cases=0
 for size in (1024,2048):
  for smooth,factor,exponent in ((0,1,1),(.4,.5,1),(.8,2,1),(.6,1,.8),(.95,1,1.3)):
   native=NativeCodecV2(binary);native.prepare(size=size,kept_bins=size//2)
   for off,value in ((0x290,smooth),(0x294,factor),(0x29c,exponent)):struct.pack_into('<f',native.state,off,value)
   s=lib.rs_codec_stft_v2_create(size);f=lib.rs_codec_formant_v2_create(size)
   @callback
   def process(context,sp,n):lib.rs_codec_formant_v2_process(f,sp,smooth,factor,exponent,None)
   lib.rs_codec_stft_v2_set_processor(s,process,None);peak=0
   for block in range(128):
    values=[rng.uniform(-.3,.3) for _ in range(64)];want=native.process(values);a=(C.c_float*64)(*values);lib.rs_codec_stft_v2_process(s,a,64)
    peak=max(peak,max(abs(x-y) for x,y in zip(a,want)))
   assert peak<2e-5,(size,smooth,factor,exponent,peak)
   worst=max(worst,peak);cases+=1
   lib.rs_codec_stft_v2_destroy(s);lib.rs_codec_formant_v2_destroy(f)
 return dict(binary_sha256=SHA256,cases=cases,samples=cases*8192,max_abs_error=worst,absolute_tolerance=2e-5,passed=True,scope='Original channel vs C STFT+cepstral formant with physical targets; no loss, packet, stereo or host validation.')
if __name__=='__main__':
 p=argparse.ArgumentParser();p.add_argument('binary',type=Path);p.add_argument('library',type=Path);p.add_argument('--output',type=Path);a=p.parse_args();r=compare(a.binary,a.library)
 if a.output:a.output.write_text(json.dumps(r,indent=2)+'\n')
 print(json.dumps(r))
