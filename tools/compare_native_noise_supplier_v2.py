#!/usr/bin/env python3
"""Original supplier0x569410 with bounded decoded-source callbacks, not stack host."""
import argparse
import ctypes as C
import json
import math
from pathlib import Path
import struct
from native_image_v2 import map_image
from compare_native_digital_preamp import SHA256

READ=C.CFUNCTYPE(C.c_uint,C.c_void_p,C.c_uint32,C.c_uint,C.POINTER(C.c_float),C.POINTER(C.c_float))
SEEK=C.CFUNCTYPE(C.c_uint32,C.c_void_p,C.c_uint32)
class Supplier(C.Structure):
    _fields_=[('phase',C.c_double),('step',C.c_double)]+[(k,C.c_uint32) for k in ('frames','scaled','position','available')]+[('unity',C.c_int),('loop',C.c_int),('ring',(C.c_float*128)*2),('read',READ),('context',C.c_void_p)]

def run(binary,library):
    lib=C.CDLL(str(library.resolve()))
    lib.rs_noise_supplier_v2_prepare.argtypes=[C.POINTER(Supplier),C.c_double,C.c_float,C.c_double,C.c_uint32,C.c_int,READ,C.c_void_p]
    lib.rs_noise_supplier_v2_process.argtypes=[C.POINTER(Supplier),C.c_uint,C.POINTER(C.c_float),C.POINTER(C.c_float)]
    lib.rs_noise_supplier_v2_seek.argtypes=[C.POINTER(Supplier),C.c_uint32,SEEK]
    data,image,segments=map_image(binary);base=C.addressof(C.c_char.from_buffer(image))
    libc=C.CDLL(None)
    stub=0x14e3d24;slot=stub+6+struct.unpack_from('<i',data,stub+2)[0]
    struct.pack_into('<Q',image,slot,C.cast(libc.bzero,C.c_void_p).value)
    native=C.CFUNCTYPE(C.c_uint,C.c_void_p,C.c_uint,C.POINTER(C.c_float),C.POINTER(C.c_float))(base+0x569410)
    native_seek=C.CFUNCTYPE(C.c_int,C.c_void_p,C.c_uint32)(base+0x569b00)
    cases=samples=calls=seeks=0
    for frames in (8,63,64,65,257,10003):
      source=[[C.c_float(math.sin(i*.071+c)*.4).value for i in range(frames)] for c in range(2)]
      for rate in (32000,44100,48000,96000,192000):
       for speed in (.5,1,1.3,2):
        for loop in (0,1):
         # Deliberately short reads require refill retries, including128-wrap.
         def read(_,at,count,left,right):
            n=min(count,27,max(0,frames-at))
            for i in range(n):
                left[i]=source[0][at+i]
                if right:right[i]=source[1][at+i]
            return n
         callback=READ(read);table=(C.c_void_p*9)();table[8]=C.cast(callback,C.c_void_p).value
         get_frames=C.CFUNCTYPE(C.c_uint,C.c_void_p)(lambda _:frames)
         get_rate=C.CFUNCTYPE(C.c_float,C.c_void_p)(lambda _:48000)
         table[2]=C.cast(get_frames,C.c_void_p).value;table[3]=C.cast(get_rate,C.c_void_p).value
         seek=SEEK(lambda _,index:index)
         table[4]=C.cast(seek,C.c_void_p).value
         obj=(C.c_void_p*1)(C.addressof(table));state=C.create_string_buffer(0x458)
         ratio=rate/(speed*48000);step=1/ratio;scaled=int(frames*ratio);unity=int(rate==48000 and speed==1)
         struct.pack_into('<Q',state,0x10,C.addressof(obj))
         struct.pack_into('<d',state,0x18,rate);struct.pack_into('<d',state,0x28,speed)
         state[0x3a]=bytes([loop])
         s=Supplier();assert lib.rs_noise_supplier_v2_prepare(C.byref(s),rate,48000,speed,frames,loop,callback,None)
         for block in range(80):
            n=(64,1,7,63,3,29)[block%6]
            if block in (0,10,30,50,70):
                pos={0:scaled//4,10:0,30:scaled//3,50:max(0,scaled-1),70:scaled}[block]
                assert native_seek(state,pos)==lib.rs_noise_supplier_v2_seek(C.byref(s),pos,seek)
                assert s.phase==struct.unpack_from('<d',state,0x450)[0]
                assert s.available==struct.unpack_from('<I',state,0x48)[0]
                seeks+=1
            expected=[(C.c_float*n)(),(C.c_float*n)()];actual=[(C.c_float*n)(),(C.c_float*n)()]
            got=native(state,n,*expected);actual_got=lib.rs_noise_supplier_v2_process(C.byref(s),n,*actual)
            assert got==actual_got,(frames,rate,speed,loop,block,got,actual_got)
            for c in range(2):
                assert bytes(expected[c])==bytes(actual[c]),(frames,rate,speed,loop,block,c,list(expected[c]),list(actual[c]))
                off=0x4c+c*512
                assert state.raw[off:off+512]==bytes(s.ring[c]),('ring',frames,rate,speed,loop,block,c)
            assert s.phase==struct.unpack_from('<d',state,0x450)[0],('phase',frames,rate,speed,loop,block)
            assert (s.position,s.available)==struct.unpack_from('<2I',state,0x44)
            assert s.step==struct.unpack_from('<d',state,0x30)[0]
            assert s.scaled==struct.unpack_from('<I',state,0x40)[0]
            assert s.unity==state.raw[0x39]
            calls+=1;samples+=2*n
         cases+=1
    image.close()
    return dict(binary_sha256=SHA256,cases=cases,calls=calls,seeks=seeks,compared_channel_samples=samples,bitwise_equal=True,
                scope='Original 0x569410 and 0x569b00 with lazy metadata preparation, seek prefill, supplied rates/speed, loop flag and short-read decoded stereo callbacks. Output, phase, counters and ring histories match. Real start seed, stack ownership and whole original host are outside this fixture.')

if __name__=='__main__':
    p=argparse.ArgumentParser(description=__doc__);p.add_argument('binary',type=Path);p.add_argument('library',type=Path);p.add_argument('--output',type=Path);a=p.parse_args();r=run(a.binary,a.library)
    if a.output:a.output.write_text(json.dumps(r,indent=2)+'\n')
    print(json.dumps(r))
