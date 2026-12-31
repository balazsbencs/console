#!/usr/bin/env python3
"""Neutral Codec STFT numerical comparison; no lossy/formant/freeze parity."""
import argparse
import ctypes as C
import json
import math
from pathlib import Path
import random
from native_codec_v2_probe import NativeCodecV2
from compare_native_digital_preamp import SHA256

def compare(binary,library):
 lib=C.CDLL(str(library.resolve()))
 lib.rs_codec_stft_v2_create.argtypes=[C.c_uint];lib.rs_codec_stft_v2_create.restype=C.c_void_p
 lib.rs_codec_stft_v2_destroy.argtypes=[C.c_void_p]
 lib.rs_codec_stft_v2_reset.argtypes=[C.c_void_p]
 lib.rs_codec_stft_v2_process.argtypes=[C.c_void_p,C.POINTER(C.c_float),C.c_size_t]
 cases=[];rng=random.Random(437);worst=0
 # Absolute bound reflects distinct float FFT arithmetic; no gain/time fitting.
 tolerance=2e-6
 for rate in (32000,44100,48000,88200,96000,176400,192000):
  for size in (1024,2048):
   native=NativeCodecV2(binary);native.prepare(rate,size,kept_bins=size//2)
   s=lib.rs_codec_stft_v2_create(size);assert s
   peak=0;count=0
   for block in range(128):
    if block==64:
     native.reset_fn(native.state)
     import struct
     for off,value in ((0x238,size-size//4),(0x240,0),(0x248,0),(0x250,2*size-size//4)):
      struct.pack_into('<Q',native.state,off,value)
     lib.rs_codec_stft_v2_reset(s)
    source=[C.c_float((1 if i==0 else 0) if block in (0,64) else
        (rng.uniform(-.3,.3) if block%3 else .2*math.sin((block*64+i)*.047))).value for i in range(64)]
    expected=native.process(source);a=(C.c_float*64)(*source)
    at=0
    for n in ((1,7,13,3,29,11) if block%2 else (64,)):
     lib.rs_codec_stft_v2_process(s,C.cast(C.byref(a,at*4),C.POINTER(C.c_float)),n);at+=n
    for x,y in zip(a,expected):assert math.isfinite(x);peak=max(peak,abs(x-y))
    count+=64
   assert peak<=tolerance,(rate,size,peak)
   cases.append(dict(rate=rate,fft_size=size,samples=count,max_abs_error=peak))
   worst=max(worst,peak);lib.rs_codec_stft_v2_destroy(s);native.image.close()
 return dict(binary_sha256=SHA256,cases=cases,max_abs_error=worst,absolute_tolerance=tolerance,passed=True,
  scope='Original neutral channel analysis/synthesis with supplied targets, native window/FFT/reset and explicit cursor priming; independent C float FFT. No aligned gain/time fit. Full Codec spectral features, startup constructors, automatic FFT-size rule, stereo container, graph and original host excluded.')
if __name__=='__main__':
 p=argparse.ArgumentParser(description=__doc__);p.add_argument('binary',type=Path);p.add_argument('library',type=Path);p.add_argument('--output',type=Path);a=p.parse_args();r=compare(a.binary,a.library)
 if a.output:a.output.write_text(json.dumps(r,indent=2)+'\n')
 print('Passed',len(r['cases']),'cases; max error',r['max_abs_error'])
