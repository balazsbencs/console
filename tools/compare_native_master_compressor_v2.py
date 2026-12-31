#!/usr/bin/env python3
"""Original compressor envelope transitions with supplied prepared plans."""
import argparse,ctypes as C,json,random,struct
from itertools import product
from pathlib import Path
from native_noise_v2_probe import NativeNoiseToneV2
from compare_native_digital_preamp import SHA256
class Envelope(C.Structure):_fields_=[('value',C.c_float*24)]
class Plan(C.Structure):_fields_=[('coefficient',C.c_float*15)]
class State(C.Structure):_fields_=[('envelope',Envelope*4),('reduction_db',C.c_float)]
class Params(C.Structure):_fields_=[('envelope',Plan*4)]+[(s,C.c_float) for s in ('threshold_db','ratio','knee_db','shape','linear_log_mix','pre_post_mix')]
def compare(binary,library):
 n=NativeNoiseToneV2(binary);lib=C.CDLL(str(library.resolve()))
 lib.rs_master_compressor_v2_envelope_tick.argtypes=[C.POINTER(Envelope),C.POINTER(Plan),C.c_float,C.c_int];lib.rs_master_compressor_v2_envelope_tick.restype=C.c_float
 run=[C.CFUNCTYPE(C.c_float,C.c_void_p,C.c_void_p,C.c_float)(n.base+a) for a in (0x4f18e0,0x4f1b10)]
 rng=random.Random(631);ticks=cases=0
 for decreasing in (0,1):
  for mix in (0,.25,.5,1):
   for amount in (0,.1,1):
    for overshoot in (0,.5):
     native=Envelope();s=Envelope();p=Plan()
     p.coefficient[:]=[.8,.99,.96,.999,.92,.97,.94,.98,2,amount,mix,-.5,.5,overshoot,.9]
     for tick in range(512):
      x=C.c_float(rng.uniform(-60,12) if tick%13 else 0).value
      a=run[decreasing](C.byref(native),C.byref(p),x);b=lib.rs_master_compressor_v2_envelope_tick(C.byref(s),C.byref(p),x,decreasing)
      assert struct.pack('<f',a)==struct.pack('<f',b),(decreasing,mix,amount,overshoot,tick,a,b)
      assert bytes(native)==bytes(s),(decreasing,mix,amount,overshoot,tick,'state')
      ticks+=1
     cases+=1
 lib.rs_master_compressor_v2_envelope_prepare.argtypes=[C.POINTER(Envelope),C.POINTER(Plan)]+[C.c_float]*5
 prepare=C.CFUNCTYPE(None,C.c_void_p,C.c_float)(n.base+0x4f0240)
 prepared=0
 for fs in (1000,22050,44100,48000,96000,192000,1536000):
  for attack,release in ((0,0),(0,.1),(.005,0),(.005,.1),(.02,.5)):
   for am,rm in ((0,0),(1,1),(-1,2)):
    native=Envelope();s=Envelope();p=Plan()
    native.value[0]=s.value[0]=.7
    for off,value in ((0x1c,attack),(0x34,release),(0x20,am),(0x38,rm)):native.value[off//4]=value
    prepare(C.byref(native),fs);assert lib.rs_master_compressor_v2_envelope_prepare(C.byref(s),C.byref(p),fs,attack,release,am,rm)
    for i,off in enumerate((0x24,0x28,0x3c,0x40,0x2c,0x30,0x44,0x48)):
     assert struct.pack('<f',p.coefficient[i])==struct.pack('<f',native.value[off//4]),(fs,attack,release,am,rm,i,p.coefficient[i],native.value[off//4])
    for off in (4,20,84):assert native.value[off//4]==s.value[off//4]
    prepared+=1

 def pattern(dst,src,count):
  chunk=C.string_at(src,16);C.memmove(dst,(chunk*((count+15)//16))[:count],count)
 fill=C.CFUNCTYPE(None,C.c_void_p,C.c_void_p,C.c_size_t)(pattern)
 for stub,fn in ((0x14e4402,fill),(0x14e4354,n.libm.log10f),(0x14e44f2,n.libm.powf)):
  slot=stub+6+struct.unpack_from('<i',n.image,stub+2)[0];struct.pack_into('<Q',n.image,slot,C.cast(fn,C.c_void_p).value)
 lib.rs_master_compressor_v2_gain64.argtypes=[C.POINTER(State),C.POINTER(Params),C.POINTER(C.c_float)]
 gain64=C.CFUNCTYPE(None,C.c_void_p,C.POINTER(C.c_float))(n.base+0x4edd90)
 blocks=0
 for ratio,shape,threshold,knee in product((1,1.2,2,4),(.25,.5,1),(-60,-12,0),(0,6,30)):
  for mix in (0,.25,1):
   for prepost in (0,.5,1):
    native=C.create_string_buffer(0x300);s=State();p=Params();p.threshold_db=threshold;p.ratio=ratio;p.knee_db=knee;p.shape=shape;p.linear_log_mix=mix;p.pre_post_mix=prepost
    for off,value in ((0x2a0,threshold),(0x2a4,ratio),(0x2a8,knee),(0x2ac,shape),(0x2b0,C.c_float(1/ratio).value-1),(0x2b4,(C.c_float(1/ratio).value-1)),(0x2bc,1),(0x2d4,mix),(0x2d8,prepost)):
     struct.pack_into('<f',native,off,value)
    for env in range(4):
     p.envelope[env].coefficient[:]=[.8,.99,.96,.999,.92,.97,.94,.98,2,.1,.25,-.5,.5,0,.9]
     for off,value in zip((0x24,0x28,0x3c,0x40,0x2c,0x30,0x44,0x48,0x4c,0x08,0x50,0x0c,0x10,0x58,0x5c),p.envelope[env].coefficient):struct.pack_into('<f',native,env*96+off,value)
     # Reset the positive gain envelope to unity, as native reset does.
     if env==2:
      for off in (4,20):struct.pack_into('<f',native,env*96+off,1);s.envelope[env].value[off//4]=1
    for block in range(32):
     array=(C.c_float*64)(*[rng.uniform(-1,1) if block<24 else 0 for _ in range(64)]);clone=(C.c_float*64)(*array)
     gain64(native,array);lib.rs_master_compressor_v2_gain64(C.byref(s),C.byref(p),clone)
     assert bytes(array)==bytes(clone),(ratio,mix,prepost,block,next((i,float(a),float(b)) for i,(a,b) in enumerate(zip(array,clone)) if a!=b))
     assert native.raw[0x2f4:0x2f8]==struct.pack('<f',s.reduction_db),(ratio,mix,prepost,block,'readout')
     for env in range(4):
      for off in (4,20,84):assert native.raw[env*96+off:env*96+off+4]==struct.pack('<f',s.envelope[env].value[off//4]),(ratio,mix,prepost,block,env,off)
     blocks+=1

 return dict(binary_sha256=SHA256,cases=cases,ticks=ticks,gain_blocks=blocks,prepared_plans=prepared,bitwise_equal=True,scope='Original0x4edd90 downward feed-forward gain64: ratios1/1.2/2/4, shapes.25/.5/1,3thresholds3knees, linear/log and pre/post blends, all active histories and readout bitwise. Native0x4f0240 preparation105plans bitwise. Original0x4f18e0 and0x4f1b10 complete single-sample envelope transitions with supplied prepared plans, both attack directions, mixed release paths, adaptive coefficients and bounded overshoot. Upward gate, RMS detector, feedback recursion, full stereo audio wrapper and original host excluded.')
if __name__=='__main__':
 p=argparse.ArgumentParser();p.add_argument('binary',type=Path);p.add_argument('library',type=Path);p.add_argument('--output',type=Path);a=p.parse_args();r=compare(a.binary,a.library)
 if a.output:a.output.write_text(json.dumps(r,indent=2)+'\n')
 print(json.dumps(r,indent=2))
