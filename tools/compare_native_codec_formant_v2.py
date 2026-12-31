#!/usr/bin/env python3
"""Differential envelope/formant check against original channel processing."""
import argparse,ctypes as C,json,random,struct
from pathlib import Path
from native_codec_v2_probe import NativeCodecV2
from compare_native_digital_preamp import SHA256

def compare(binary,library):
 lib=C.CDLL(str(library.resolve()));lib.rs_codec_formant_v2_create.argtypes=[C.c_uint];lib.rs_codec_formant_v2_create.restype=C.c_void_p
 lib.rs_codec_formant_v2_destroy.argtypes=[C.c_void_p]
 fn=lib.rs_codec_formant_v2_process;fn.argtypes=[C.c_void_p,C.POINTER(C.c_float),C.c_float,C.c_float,C.c_float,C.POINTER(C.c_float)]
 worst=0.;cases=0;rng=random.Random(822)
 for size in (1024,2048):
  native=NativeCodecV2(binary);native.prepare(size=size,kept_bins=size//2)
  call=C.CFUNCTYPE(None,C.c_void_p)(native.base+0x523b30)
  sp=struct.unpack_from('<Q',native.state,0x60)[0];ep=struct.unpack_from('<Q',native.state,0x78)[0]
  state=lib.rs_codec_formant_v2_create(size)
  for smooth in (0,.25,.7,.95,1):
   for mode in ('random','silence','impulse'):
    values=[rng.uniform(-10,10) for _ in range(size)] if mode=='random' else [float(mode=='impulse' and i==7) for i in range(size)]
    spectrum=(C.c_float*size)(*values);envelope=(C.c_float*(size//2))();C.memmove(sp,spectrum,size*4)
    struct.pack_into('<f',native.state,0x290,smooth);call(native.state)
    assert fn(state,spectrum,smooth,1,1,envelope)
    expected=(C.c_float*(size//2)).from_address(ep)
    err=max(abs(x-y) for x,y in zip(envelope,expected));worst=max(worst,err)
    assert err<.0002,(size,smooth,mode,err,list(envelope)[:4],list(expected)[:4])
    cases+=1
  lib.rs_codec_formant_v2_destroy(state)
 return dict(binary_sha256=SHA256,cases=cases,max_abs_error=worst,absolute_tolerance=.0002,passed=True,scope='Original 0x523b30 cepstral envelope versus C for 1024/2048, five smoothing values, random/silence/impulse spectra. Formant remapping and full channel excluded.')
if __name__=='__main__':
 p=argparse.ArgumentParser();p.add_argument('binary',type=Path);p.add_argument('library',type=Path);p.add_argument('--output',type=Path);a=p.parse_args();r=compare(a.binary,a.library)
 if a.output:a.output.write_text(json.dumps(r,indent=2)+'\n')
 print(json.dumps(r))
