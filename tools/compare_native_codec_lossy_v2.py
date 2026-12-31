#!/usr/bin/env python3
"""Original spectral helper vs C, using native-prepared immutable band tables."""
import argparse,ctypes as C,json,random,struct
from pathlib import Path
from native_codec_v2_probe import NativeCodecV2
from compare_native_digital_preamp import SHA256
class Band(C.Structure):_fields_=[('first',C.c_int),('last',C.c_int),('center',C.c_float),('floor_energy',C.c_float),('tilt',C.c_float)]
class Mask(C.Structure):_fields_=[('band',C.c_uint),('weight',C.c_float)]
class Range(C.Structure):_fields_=[('first',C.c_uint),('count',C.c_uint)]
class Params(C.Structure):_fields_=[(s,C.c_float) for s in ('rate','threshold_db','tilt_db','phase_random','phase_motion','low_hz','high_hz')]+[(s,C.c_int) for s in ('quantize_levels','bin_filter','difference')]+[('rng',C.c_uint32)]
def compare(binary,library):
 lib=C.CDLL(str(library.resolve()));fn=lib.rs_codec_lossy_v2_process;fn.argtypes=[C.POINTER(C.c_float),C.c_size_t,C.POINTER(Band),C.c_size_t,C.POINTER(Range),C.POINTER(Mask),C.c_size_t,C.POINTER(C.c_float),C.POINTER(Params)]
 native=NativeCodecV2(binary);native.prepare();
 mathlib=C.CDLL('libm.so.6')
 for f in (mathlib.sinf,mathlib.cosf):f.argtypes=[C.c_float];f.restype=C.c_float
 @C.CFUNCTYPE(C.c_double,C.c_float)
 def sincos(x):return struct.unpack('<d',struct.pack('<2f',mathlib.sinf(x),mathlib.cosf(x)))[0]
 struct.pack_into('<Q',native.image,0x17e7758,C.cast(sincos,C.c_void_p).value)
 call=C.CFUNCTYPE(None,C.c_void_p)(native.base+0x524000)
 a,z=struct.unpack_from('<2Q',native.state,0x358);nb=(z-a)//20;bands=(Band*nb).from_buffer_copy(C.string_at(a,nb*20));ranges=(Range*nb)();masks=[];ptr=struct.unpack_from('<Q',native.state,0x370)[0]
 for i in range(nb):
  a,z=struct.unpack('<2Q',C.string_at(ptr+24*i,16));count=(z-a)//8;ranges[i]=Range(len(masks),count)
  for j in range(count):masks.append(Mask.from_buffer_copy(C.string_at(a+j*8,8)))
 masks=(Mask*len(masks))(*masks);sp=struct.unpack_from('<Q',native.state,0x60)[0];phaseptr=struct.unpack_from('<Q',native.state,0x340)[0];phase=(C.c_float*512).from_buffer_copy(C.string_at(phaseptr,2048));rng=random.Random(243);worst=0;cases=0
 for threshold in (-60,-30,-6,1):
  for quant in (0,2,7,20):
   for random_phase,motion in ((0,0),(.7,0),(.7,.5)):
    for cut,diff in ((0,0),(1,0),(0,1)):
     p=Params(48000,threshold,6,random_phase,motion,1000,8000,quant,cut,diff,12345)
     for off,value in ((0x2a0,p.rate),(0x2ac,p.threshold_db),(0x2b0,p.tilt_db),(0x2b8,p.phase_random),(0x2bc,p.phase_motion),(0x2cc,p.high_hz),(0x2d0,p.low_hz)):
      struct.pack_into('<f',native.state,off,value)
     struct.pack_into('<i',native.state,0x2b4,quant);native.state[0x2d4]=bytes([cut]);native.state[0x2c0]=bytes([diff]);struct.pack_into('<I',native.state,0x320,p.rng)
     values=[rng.uniform(-10,10) for _ in range(1024)];source=(C.c_float*1024)(*values);C.memmove(sp,source,4096);call(native.state)
     assert fn(source,1024,bands,nb,ranges,masks,len(masks),phase,C.byref(p))
     want=(C.c_float*1024).from_address(sp);error=max(abs(x-y) for x,y in zip(source,want));worst=max(worst,error)
     assert error<3e-5,(threshold,quant,random_phase,motion,cut,diff,error)
     assert p.rng==struct.unpack_from('<I',native.state,0x320)[0]
     cases+=1
 return dict(binary_sha256=SHA256,cases=cases,max_abs_error=worst,absolute_tolerance=3e-5,passed=True,scope='Original0x524000 and C spectral helper; supplied native-prepared bands/mask/phases, random packed spectra. Native table construction, envelope/formant, STFT composition, freeze/packet and host excluded.')
if __name__=='__main__':
 p=argparse.ArgumentParser(description=__doc__);p.add_argument('binary',type=Path);p.add_argument('library',type=Path);p.add_argument('--output',type=Path);a=p.parse_args();r=compare(a.binary,a.library)
 if a.output:a.output.write_text(json.dumps(r,indent=2)+'\n')
 print(json.dumps(r))
