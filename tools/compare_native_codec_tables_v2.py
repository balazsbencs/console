#!/usr/bin/env python3
"""Compare independent psychoacoustic table construction to original Codec."""
import argparse,ctypes as C,json,struct,math
from pathlib import Path
from native_codec_v2_probe import NativeCodecV2
from compare_native_codec_lossy_v2 import Band,Mask,Range
from compare_native_digital_preamp import SHA256

def compare(binary,library):
 lib=C.CDLL(str(library.resolve()));fn=lib.rs_codec_lossy_v2_tables
 fn.argtypes=[C.c_float,C.c_size_t,C.c_size_t,C.POINTER(Band),C.c_size_t,C.POINTER(C.c_size_t),C.POINTER(Range),C.POINTER(Mask),C.c_size_t,C.POINTER(C.c_size_t)]
 cases=[];worst=0
 for size in (1024,2048):
  for rate in (8000,22050,44100,48000,88200,96000,192000):
   n=NativeCodecV2(binary);n.prepare(rate,size,kept_bins=size//2);bands=(Band*256)();ranges=(Range*256)();masks=(Mask*65536)();nb=C.c_size_t();nm=C.c_size_t()
   assert fn(rate,size,size//2,bands,256,C.byref(nb),ranges,masks,65536,C.byref(nm))
   a,z=struct.unpack_from('<2Q',n.state,0x358);assert nb.value==(z-a)//20
   original=(Band*nb.value).from_address(a);bp=struct.unpack_from('<Q',n.state,0x370)[0];error=0
   for i in range(nb.value):
    b,w=bands[i],original[i];assert (b.first,b.last)==(w.first,w.last),(i,b.first,b.last,w.first,w.last)
    for key in ('center','floor_energy','tilt'):
     x,y=getattr(b,key),getattr(w,key)
     if x==y:continue
     error=max(error,abs(x-y)/max(1,abs(y)));assert math.isfinite(x) and math.isfinite(y) and abs(x-y)<=3e-6*max(1,abs(y)),(size,rate,i,key,x,y)
    a,z=struct.unpack('<2Q',C.string_at(bp+24*i,16));count=(z-a)//8;assert ranges[i].count==count
    for j in range(count):
     native=Mask.from_buffer_copy(C.string_at(a+j*8,8));actual=masks[ranges[i].first+j];assert actual.band==native.band
     error=max(error,abs(actual.weight-native.weight));assert abs(actual.weight-native.weight)<2e-6,(size,rate,i,j,actual.weight,native.weight)
   worst=max(worst,error);cases.append(dict(size=size,rate=rate,bands=nb.value,masks=nm.value,max_scaled_error=error))
 return dict(binary_sha256=SHA256,passed=True,cases=cases,max_scaled_error=worst,scope='Original prepare0x522950 band boundaries, Bark centers, masking floors, tilt, normalized spreading links. Independent C tables; no original prepared table copied into C.')
if __name__=='__main__':
 p=argparse.ArgumentParser(description=__doc__);p.add_argument('binary',type=Path);p.add_argument('library',type=Path);p.add_argument('--output',type=Path);a=p.parse_args();r=compare(a.binary,a.library)
 if a.output:a.output.write_text(json.dumps(r,indent=2)+'\n')
 print(json.dumps(r))
