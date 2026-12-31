#!/usr/bin/env python3
"""Composed physical Codec channel, fixed size and supplied seed."""
import argparse,ctypes as C,json,random,struct,math
from pathlib import Path
from native_codec_v2_probe import NativeCodecV2
from compare_native_codec_lossy_v2 import Params
from compare_native_digital_preamp import SHA256
class ChannelParams(C.Structure):_fields_=[(s,C.c_float) for s in ('smooth','factor','exponent')]+[('enable',C.c_int),('soft',C.c_int),('freeze',C.c_int),('probability',C.c_float),('length',C.c_float),('soft_max',C.c_float),('lossy',Params)]
def compare(binary,library,prepared=False):
 lib=C.CDLL(str(library.resolve()));lib.rs_codec_channel_v2_create.argtypes=[C.c_uint,C.c_float,C.c_uint];lib.rs_codec_channel_v2_create.restype=C.c_void_p
 lib.rs_codec_channel_v2_set.argtypes=[C.c_void_p,C.POINTER(ChannelParams)];lib.rs_codec_channel_v2_process.argtypes=[C.c_void_p,C.POINTER(C.c_float),C.c_size_t];lib.rs_codec_channel_v2_destroy.argtypes=[C.c_void_p]
 lib.rs_codec_channel_v2_reset.argtypes=[C.c_void_p];lib.rs_codec_channel_v2_rng.argtypes=[C.c_void_p,C.c_int];lib.rs_codec_channel_v2_rng.restype=C.c_uint
 lib.rs_codec_channel_v2_prime.argtypes=[C.c_void_p,C.c_uint,C.c_uint32]
 lib.rs_codec_v2_fft_size.argtypes=[C.c_float]
 lib.rs_codec_channel_v2_create_prepared.argtypes=[C.c_float,C.c_uint]
 lib.rs_codec_channel_v2_create_prepared.restype=C.c_void_p
 rng=random.Random(222);worst=0;cases=0
 for size in (1024,2048,4096):
  for rate in ((32000,44100,48000,88200,96000,176400,192000) if prepared else (44100,48000,96000)):
   if (prepared and lib.rs_codec_v2_fft_size(rate)!=size) or (not prepared and size==4096):continue
   for threshold,phase,motion,soft in ((-60,0,0,0),(-20,.7,0,0),(-6,.7,.5,0),(-20,.7,.5,1)):
    native=NativeCodecV2(binary);seed=243
    struct.pack_into('<I',native.state,0x320,seed);native.prepare(rate,size,kept_bins=512 if prepared else size//2)
    mathlib=C.CDLL('libm.so.6')
    for f in (mathlib.sinf,mathlib.cosf):f.argtypes=[C.c_float];f.restype=C.c_float
    @C.CFUNCTYPE(C.c_double,C.c_float)
    def sincos(x):return struct.unpack('<d',struct.pack('<2f',mathlib.sinf(x),mathlib.cosf(x)))[0]
    struct.pack_into('<Q',native.image,0x17e7758,C.cast(sincos,C.c_void_p).value)
    p=ChannelParams(.6,.8,1.1,1,soft,1,.8,.8,.49,Params(rate,threshold,6,phase,motion,100,12000,7,1,0,0))
    for off,value in ((0x290,p.smooth),(0x294,p.factor),(0x29c,p.exponent),(0x2a0,rate),(0x2ac,threshold),(0x2b0,6),(0x2b8,phase),(0x2bc,motion),(0x2cc,12000),(0x2d0,100)):struct.pack_into('<f',native.state,off,value)
    
    for off,value in ((0x2c8,100),(0x2c4,12000),(0x2dc,.49),(0x2f0,.49)):struct.pack_into('<f',native.state,off,value)
    native.state[0x2d5]=bytes([soft]);native.state[0x3b8]=b'\1';struct.pack_into('<2fI',native.state,0x3bc,.8,.8,seed)
    struct.pack_into('<i',native.state,0x2b4,7);native.state[0x2aa]=b'\1';native.state[0x2d4]=b'\1'
    s=lib.rs_codec_channel_v2_create_prepared(rate,seed) if prepared else lib.rs_codec_channel_v2_create(size,rate,seed);assert s;assert lib.rs_codec_channel_v2_set(s,C.byref(p));peak=0
    def prime(timestamp,phase):
     period=size//256
     end_batch=(size-size//4)//64+timestamp//64-1
     wait=(phase-end_batch)%period*64
     struct.pack_into('<4Q',native.state,0x238,size-size//4-wait,0,0,2*size-size//4-wait)
     assert lib.rs_codec_channel_v2_prime(s,phase,timestamp)
    if prepared:prime(64*(cases%5),2*(cases%2))
    for block in range(128):
     if block==64:
      native.reset_fn(native.state);struct.pack_into('<4Q',native.state,0x238,size-size//4,0,0,2*size-size//4);lib.rs_codec_channel_v2_reset(s)
      if prepared:prime(64*(1+cases%7),2*((cases+1)%2))
     source=[rng.uniform(-.3,.3) for _ in range(64)];want=native.process(source);a=(C.c_float*64)(*source)
     at=0
     for count in ((1,7,13,3,29,11) if block%2 else (64,)):
      lib.rs_codec_channel_v2_process(s,C.cast(C.byref(a,at*4),C.POINTER(C.c_float)),count);at+=count
     assert lib.rs_codec_channel_v2_rng(s,0)==struct.unpack_from('<I',native.state,0x320)[0]
     if p.freeze:assert lib.rs_codec_channel_v2_rng(s,1)==struct.unpack_from('<I',native.state,0x3c4)[0]
     peak=max(peak,max(abs(x-y) for x,y in zip(a,want)))
    assert peak<2e-5,(size,rate,threshold,phase,motion,peak)
    worst=max(worst,peak);cases+=1;lib.rs_codec_channel_v2_destroy(s)
 return dict(binary_sha256=SHA256,cases=cases,prepared_rate_rule=prepared,batch_phase_zero_and_two=prepared,samples=cases*8192,max_abs_error=worst,absolute_tolerance=2e-5,passed=True,scope='Composed native channel vs C STFT+formant+lossy tables/threshold/quantize/Blur/motion/hard cut, supplied seed. Soft prefilter/residual path included with supplied .49 clamp; FFT freeze included, physical probability/length .8 and caller seed243; packet repeat/outer Flux/stereo/rack/host excluded.')
if __name__=='__main__':
 p=argparse.ArgumentParser();p.add_argument('binary',type=Path);p.add_argument('library',type=Path);p.add_argument('--output',type=Path);p.add_argument('--prepared',action='store_true');a=p.parse_args();r=compare(a.binary,a.library,a.prepared)
 if a.output:a.output.write_text(json.dumps(r,indent=2)+'\n')
 print(json.dumps(r))
