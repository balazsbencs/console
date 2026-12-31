#!/usr/bin/env python3
import ctypes as C,json,struct,argparse,math
from pathlib import Path
from native_image_v2 import map_image
from compare_native_digital_preamp import SHA256

def run(binary,library):
 data,image,segments=map_image(binary);base=C.addressof(C.c_char.from_buffer(image))
 # Reuse original prologue/epilogue and enter only the recovered return/width
 # stage, excluding scheduler/cache/meter policy. Supply native model getter.
 stub=data[0x5007d0:0x5007e7]+b'\x48\xb8'+struct.pack('<Q',base+0x500f10)+b'\xff\xe0'
 image[0x10000:0x10000+len(stub)]=stub
 width=C.c_float();getter=b'\x48\xb8'+struct.pack('<Q',C.addressof(width))+b'\xf3\x0f\x10\x00\xc3'
 image[0x60f750:0x60f750+len(getter)]=getter
 native=C.CFUNCTYPE(None,C.c_void_p,C.c_void_p)(base+0x10000)
 lib=C.CDLL(str(library.resolve()));lib.make.argtypes=[C.c_float]*5;lib.make.restype=C.c_void_p
 lib.run.argtypes=[C.c_void_p,C.c_float,C.c_void_p,C.c_void_p];lib.destroy.argtypes=[C.c_void_p]
 ticks=0;worst=0
 for fs in (32000,44100,48000,88200,96000,176400,192000):
  for initial,target in ((0,2),(2,0),(1,1),(.2,.8),(1.2,1.9)):
   obj=C.create_string_buffer(0x4000);ring=(C.c_float*8192)();buf=C.create_string_buffer(40)
   l=(C.c_float*64)();r=(C.c_float*64)();cl=(C.c_float*64)();cr=(C.c_float*64)();ptrs=(C.c_void_p*2)(C.addressof(l),C.addressof(r))
   struct.pack_into('<Q',buf,8,C.addressof(ptrs));struct.pack_into('<f',buf,24,1)
   struct.pack_into('<f',obj,0xe8,fs);struct.pack_into('<f',obj,0x2cf4,initial)
   coef=C.c_float(math.exp(C.c_float(C.c_float(10/fs).value*C.c_float(-6.2831854820251465).value).value)).value
   struct.pack_into('<f',obj,0x2d00,C.c_float(1-coef).value);struct.pack_into('<f',obj,0x2d08,coef)
   struct.pack_into('<QII',obj,0x2db0,C.addressof(ring),8191,0)
   struct.pack_into('<3f',obj,0x39f8,.2,1,.0001)
   port=lib.make(fs,initial,.2,1,.0001);width.value=target
   for batch in range(100):
    for i in range(64):l[i]=cl[i]=math.sin((batch*64+i)*.037)*.2;r[i]=cr[i]=math.cos((batch*64+i)*.043)*.1
    native(obj,buf);lib.run(port,width.value,cl,cr)
    for a,b in zip(list(l)+list(r),list(cl)+list(cr)):worst=max(worst,abs(a-b));assert a==b,(fs,initial,target,batch,a,b)
    ticks+=64
   lib.destroy(port)
 return dict(binary_sha256=SHA256,samples=ticks,bitwise_equal=True,max_error=worst,scope='Original return/width stage0x500f10 with original prologue/epilogue and supplied model getter, buffers, ring and controls; graph/cache/meter/full Echo excluded.')
if __name__=='__main__':
 p=argparse.ArgumentParser();p.add_argument('binary',type=Path);p.add_argument('library',type=Path);p.add_argument('--output',type=Path);a=p.parse_args();r=run(a.binary,a.library)
 if a.output:a.output.write_text(json.dumps(r,indent=2)+'\n')
 print(r)
