#!/usr/bin/env python3
import argparse,ctypes as C,json,random,struct
from pathlib import Path
from compare_native_echo_grain_v2 import Grain,Ring
from native_image_v2 import map_image
from compare_native_digital_preamp import SHA256
class Bank(C.Structure):
 _fields_=[('grain',Grain*10),('random',C.c_uint32*624),('index',C.c_uint64),('random_low',C.c_float),('random_high',C.c_float),('voices',C.c_uint64)]+[(k,C.c_float) for k in ('spread_fraction','interval','invert_probability','rate','max_delay','elapsed')]
def run(binary,library):
 data,image,segments=map_image(binary);base=C.addressof(C.c_char.from_buffer(image));lib=C.CDLL(str(library.resolve()))
 args=[C.POINTER(Bank),C.POINTER(Ring),C.POINTER(Ring),C.POINTER(C.c_float),C.POINTER(C.c_float)]+[C.c_float]*4
 native=C.CFUNCTYPE(None,*args)(base+0x5020c0)
 port=lib.rs_echo_scheduler_v2_tick;port.argtypes=args[:-1]
 rng=random.Random(437);pcm=[(C.c_float*4096)(*[rng.uniform(-1,1) for _ in range(4096)]) for _ in range(2)];rings=[Ring(p,4095,1234) for p in pcm];count=0
 for fs in (32000,44100,48000,96000,192000):
  for voices in (1,5,10):
   s=Bank();s.random[0]=42
   for i in range(1,624):s.random[i]=(1812433253*(s.random[i-1]^(s.random[i-1]>>30))+i)&0xffffffff
   s.random_low=-1;s.random_high=1;s.voices=voices;s.spread_fraction=.12;s.interval=.001;s.invert_probability=.3;s.rate=fs;s.max_delay=4095
   t=Bank.from_buffer_copy(s)
   for tick in range(3000):
    a,b,c,d=(C.c_float() for _ in range(4));values=(1500.25,1700.5,-1.25)
    native(C.byref(s),C.byref(rings[0]),C.byref(rings[1]),C.byref(a),C.byref(b),*values,0)
    port(C.byref(t),C.byref(rings[0]),C.byref(rings[1]),C.byref(c),C.byref(d),*values)
    assert bytes(s)==bytes(t) and struct.pack('<2f',a.value,b.value)==struct.pack('<2f',c.value,d.value),(fs,voices,tick,[(i,x,y) for i,(x,y) in enumerate(zip(bytes(s),bytes(t))) if x!=y][:8],a.value,c.value)
    count+=1
 return dict(binary_sha256=SHA256,scheduler_ticks=count,bitwise_equal=True,scope='Original scheduler0x5020c0 and grain reader with supplied rings/control context. Complete Echo delay/Throw/dynamics/host excluded.')
if __name__=='__main__':
 p=argparse.ArgumentParser();p.add_argument('binary',type=Path);p.add_argument('library',type=Path);p.add_argument('--output',type=Path);a=p.parse_args();r=run(a.binary,a.library)
 if a.output:a.output.write_text(json.dumps(r,indent=2)+'\n')
 print(r)
