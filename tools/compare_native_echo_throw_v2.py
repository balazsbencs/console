#!/usr/bin/env python3
import argparse,ctypes as C,json,random,struct
from pathlib import Path
from native_image_v2 import map_image
from compare_native_digital_preamp import SHA256
class State(C.Structure):
 _fields_=[('raw',C.c_ubyte*68)]
def run(binary,library):
 data,image,segments=map_image(binary);base=C.addressof(C.c_char.from_buffer(image));lib=C.CDLL(str(library.resolve()))
 native=C.CFUNCTYPE(None,C.c_void_p,C.c_int,C.c_void_p,C.c_float)(base+0x501df0)
 port=lib.rs_echo_throw_v2_tick;port.argtypes=[C.c_void_p,C.c_void_p,C.c_float,C.c_int]
 rng=random.Random(67);cases=0
 for fs in (32000,44100,48000,88200,96000,176400,192000):
  for only in (0,1):
   a=State();struct.pack_into('<2f',a,0,fs,64/fs);b=State.from_buffer_copy(a)
   controls=C.create_string_buffer(28);struct.pack_into('<5f',controls,0,1,2,.25,1.6,6);controls[20]=bytes([only]);struct.pack_into('<f',controls,24,1.5)
   for tick in range(12000):
    gate=int(tick%8000<20 or 3000<tick%8000<4000);trip=C.c_float(rng.uniform(.001,8)).value
    native(C.byref(a),gate,controls,trip);port(C.byref(b),controls,trip,gate)
    assert bytes(a)==bytes(b),(fs,only,tick,[(i,x,y) for i,(x,y) in enumerate(zip(bytes(a),bytes(b))) if x!=y][:8])
    # Supply identical ramp completion histories as the external audio caller.
    for off,target in ((44,48),(56,60)):
     v=struct.unpack_from('<f',a,target)[0];struct.pack_into('<f',a,off,v);struct.pack_into('<f',b,off,v)
    cases+=1
 # Recovered outer control policy, retaining audio-ramp histories between ticks.
 prepare=lib.rs_echo_throw_v2_prepare;prepare.argtypes=[C.c_void_p,C.c_float]
 control=lib.rs_echo_throw_v2_control;control.argtypes=[C.c_void_p,C.c_float,C.c_int,C.POINTER(C.c_int),C.c_int]+[C.c_float]*4
 advance=lib.rs_echo_throw_v2_audio_tick;advance.argtypes=[C.c_void_p]
 bridge_cases=0
 for fs in (32000,44100,48000,88200,96000,176400,192000):
  for only in (0,1):
   a=State();prepare(C.byref(a),fs);b=State.from_buffer_copy(a);previous=C.c_int();last=0
   controls=C.create_string_buffer(28);struct.pack_into('<5f',controls,0,1,2,1.6,6,.08);controls[20]=bytes([only]);struct.pack_into('<f',controls,24,1.5)
   for tick in range(1200):
    gate=int(tick%800<20 or 300<tick%800<400);trip=C.c_float(rng.uniform(.001,8)).value
    native(C.byref(a),gate and last,controls,trip);last=gate
    control(C.byref(b),trip,gate,C.byref(previous),only,2,6,1.6,1.5)
    assert bytes(a)==bytes(b),('bridge',fs,only,tick)
    for i in range(64):
     # Independent transcription of the caller's add/sub clamp branches.
     for off,target,step in ((44,48,52),(56,60,64)):
      v,t,d=struct.unpack_from('<3f',a,off)
      n=C.c_float(v+d if t>v else v-d).value
      n=min(n,t) if t>v else max(n,t)
      struct.pack_into('<f',a,off,n)
     advance(C.byref(b));assert bytes(a)==bytes(b)
    bridge_cases+=1
 return dict(binary_sha256=SHA256,control_ticks=cases,caller_policy_ticks=bridge_cases,bitwise_equal=True,scope='Original0x501df0 control helper with supplied controls and audio-ramp histories; caller gate/control policy tested against native helper; audio ramp branches transcribed, full mixing and original host excluded.')
if __name__=='__main__':
 p=argparse.ArgumentParser();p.add_argument('binary',type=Path);p.add_argument('library',type=Path);p.add_argument('--output',type=Path);a=p.parse_args();r=run(a.binary,a.library)
 if a.output:a.output.write_text(json.dumps(r,indent=2)+'\n')
 print(r)
