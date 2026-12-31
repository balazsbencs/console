#!/usr/bin/env python3
"""Original Echo grain read against C with supplied ring/grain histories."""
import argparse,ctypes as C,json,random,struct
from pathlib import Path
from native_image_v2 import map_image
from compare_native_digital_preamp import SHA256
class Grain(C.Structure):
 _fields_=[('active',C.c_uint8),('pad',C.c_uint8*3)]+[(k,C.c_float) for k in ('rate','offset','phase','duration')]+[('inverted',C.c_uint8),('reserved',C.c_uint8*3),('phase_step',C.c_float),('inverse_duration',C.c_float),('pan',C.c_float*4)]
class Ring(C.Structure):_fields_=[('samples',C.POINTER(C.c_float)),('mask',C.c_uint32),('head',C.c_uint32),('unwritten',C.c_uint32)]
def run(binary,library):
 data,image,segments=map_image(binary);base=C.addressof(C.c_char.from_buffer(image))
 args=[C.POINTER(Grain),C.POINTER(Ring),C.POINTER(Ring),C.POINTER(C.c_float),C.POINTER(C.c_float)]+[C.c_float]*4
 native=C.CFUNCTYPE(None,*args)(base+0x503130);lib=C.CDLL(str(library.resolve()));port=lib.rs_echo_grain_v2_read;port.argtypes=args
 rng=random.Random(453);pcm=[(C.c_float*4096)(*[rng.uniform(-1,1) for _ in range(4096)]) for _ in range(2)]
 rings=[Ring(p,4095,1234) for p in pcm];count=0
 filled=937
 zeroed=[(C.c_float*4096)(*[p[i] if 1 <= (1234-i)&4095 <= filled else 0
                            for i in range(4096)]) for p in pcm]
 fresh=[Ring(p,4095,1234) for p in zeroed]
 dirty=[Ring(p,4095,1234,4096-filled) for p in pcm]
 for _ in range(20000):
  g=Grain();g.active=1;g.rate=rng.choice((32000,44100,48000,96000,192000));g.offset=rng.uniform(-50,50);g.phase=rng.uniform(0,.1);g.duration=.2;g.phase_step=1/g.rate;g.inverse_duration=5;g.inverted=rng.randrange(2);g.pan[:]=[rng.random() for _ in range(4)]
  p=Grain.from_buffer_copy(g);a,b,c,d=(C.c_float(0) for _ in range(4));values=[rng.uniform(1,4000),rng.uniform(1,4000),rng.uniform(-2,2),4095]
  original,candidate=(rings,rings) if _<10000 else (fresh,dirty)
  native(C.byref(g),C.byref(original[0]),C.byref(original[1]),C.byref(a),C.byref(b),*values)
  port(C.byref(p),C.byref(candidate[0]),C.byref(candidate[1]),C.byref(c),C.byref(d),*values)
  assert bytes(g)==bytes(p) and struct.pack('<2f',a.value,b.value)==struct.pack('<2f',c.value,d.value),(_,(a.value,b.value),(c.value,d.value))
  count+=1
 return dict(binary_sha256=SHA256,grain_reader_cases=count,logically_cleared_ring_cases=10000,bitwise_equal=True,scope='Original0x503130 full grain reader and phase termination with supplied grain/ring state. Scheduler RNG, graph, Echo dynamics, tap changing and original host excluded.')
if __name__=='__main__':
 p=argparse.ArgumentParser(description=__doc__);p.add_argument('binary',type=Path);p.add_argument('library',type=Path);p.add_argument('--output',type=Path);a=p.parse_args();r=run(a.binary,a.library)
 if a.output:a.output.write_text(json.dumps(r,indent=2)+'\n')
 print(json.dumps(r))
