#!/usr/bin/env python3
import ctypes as C,json,random,struct,argparse
from pathlib import Path
from native_image_v2 import map_image
from compare_native_digital_preamp import SHA256

def run(binary,library):
 data,image,segments=map_image(binary);base=C.addressof(C.c_char.from_buffer(image))
 lib=C.CDLL(str(library.resolve()));fn=C.CFUNCTYPE(C.c_float,C.c_void_p,C.c_void_p,C.c_float)(base+0x502b10)
 port=lib.rs_echo_smoothing_v2_tick;port.argtypes=[C.c_float,C.c_void_p,C.c_void_p];port.restype=C.c_float
 rng=random.Random(921);ticks=0
 for mode in (0,.25,.5,1):
  for adaptive in (0,1):
   for inertia in (0,.8):
    a=(C.c_float*22)();b=(C.c_float*22)()
    p=(C.c_float*15)(.9,.7,.8,.6,.5,.3,.2,.1,2,adaptive,mode,-.5,.5,inertia,.9)
    for i in range(5000):
     x=C.c_float(rng.uniform(-2,2)).value
     n=fn(a,p,x);c=port(x,b,p)
     assert struct.pack('<f',n)==struct.pack('<f',c),(mode,adaptive,inertia,i,n,c)
     assert bytes(a)==bytes(b),(mode,adaptive,inertia,i)
     ticks+=1
 return dict(binary_sha256=SHA256,control_ticks=ticks,bitwise_equal=True,scope='Native0x502b10 supplied-context smoother only; caller control mapping and complete Echo audio excluded.')
if __name__=='__main__':
 p=argparse.ArgumentParser();p.add_argument('binary',type=Path);p.add_argument('library',type=Path);p.add_argument('--output',type=Path);a=p.parse_args();r=run(a.binary,a.library)
 if a.output:a.output.write_text(json.dumps(r,indent=2)+'\n')
 print(r)
