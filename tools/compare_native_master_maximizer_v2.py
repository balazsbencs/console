#!/usr/bin/env python3
"""Original maximizer0x534ab0 with supplied coefficient/control plans."""
import argparse,ctypes as C,json,random,struct
from pathlib import Path
from native_noise_v2_probe import NativeNoiseToneV2
from compare_native_digital_preamp import SHA256
class State(C.Structure):
 _fields_=[('pre',((C.c_float*4)*2)*4),('post',((C.c_float*4)*2)*4),('dc',((C.c_float*2)*2)*4),('reduction',(C.c_float*2)*4)]
class Params(C.Structure):
 _fields_=[('pre',C.c_float*7),('post',C.c_float*7)]+[(s,C.c_float) for s in ('input_gain','correction','drive','shape_gain','shape_mix','shape','shape_ceiling','ceiling','release','output_gain','wet','dc_feed','dc_feedback')]+[('stages',C.c_uint),('channels',C.c_uint)]
def compare(binary,library):
 n=NativeNoiseToneV2(binary);lib=C.CDLL(str(library.resolve()))
 lib.rs_master_maximizer_v2_shape.argtypes=[C.POINTER(State),C.POINTER(Params),C.c_uint,C.c_uint,C.c_float];lib.rs_master_maximizer_v2_shape.restype=C.c_float
 run=C.CFUNCTYPE(C.c_float,C.c_void_p,C.c_int,C.c_float)(n.base+0x534ab0)
 state=C.create_string_buffer(0x1600);ctx=(C.c_void_p*13)();s=State();p=Params();stride=C.c_size_t(0);index=C.c_int(0);stageidx=C.c_int(0)
 coeff=(C.c_float*7)();post=(C.c_float*7)();coefptr=C.c_void_p(C.addressof(coeff));postptr=C.c_void_p(C.addressof(post));corr=C.c_float(1);corrptr=C.c_void_p(C.addressof(corr))
 ctx[1]=C.addressof(index);ctx[2]=C.addressof(stride);ctx[3]=C.addressof(state);ctx[4]=C.addressof(stageidx);ctx[5]=C.addressof(coefptr);ctx[6]=C.addressof(corrptr);ctx[12]=C.addressof(postptr)
 for i,name in ((0,'input_gain'),(7,'drive'),(8,'shape_gain'),(9,'shape_mix'),(10,'shape'),(11,'shape_ceiling')):ctx[i]=C.addressof(p)+getattr(Params,name).offset
 rng=random.Random(599);samples=cases=0
 for shape in (0,.25,.5,1):
  for wet in (0,.3,1):
   p.shape=shape;p.shape_mix=wet;p.shape_ceiling=.91;p.input_gain=1.3;p.drive=1.8;p.shape_gain=.87;p.correction=corr.value=.93
   coeff[:]=p.pre[:]=(.8,.1,.03,-.05,.01,0,0);post[:]=p.post[:]=(.7,.12,.02,-.08,.015,0,0)
   for stage in range(4):
    stageidx.value=stage
    for ch in range(2):
     for _ in range(256):
      x=C.c_float(rng.uniform(-2,2)).value
      a=run(ctx,ch,x);b=lib.rs_master_maximizer_v2_shape(C.byref(s),C.byref(p),stage,ch,x)
      assert struct.pack('<f',a)==struct.pack('<f',b),(shape,wet,stage,ch,a,b)
      for offset,h in ((0x13b0,s.pre),(0x1430,s.post)):
       start=offset+stage*32+ch*16;assert state.raw[start:start+16]==bytes(h[stage][ch])
      samples+=1
   cases+=1

 lib.rs_master_maximizer_v2_plan.argtypes=[C.POINTER(Params),C.c_float,C.c_float,C.c_float]
 setup=C.CFUNCTYPE(None,C.c_void_p,C.c_int,C.c_float,C.c_float,C.c_float)(n.base+0x5128f0)
 plan_cases=0
 for fs in (1000,22050,44100,48000,96000,192000,1536000):
  for hz in (10,500,2000,20000):
   for db in (-24,-6,0,6,24):
    assert lib.rs_master_maximizer_v2_plan(C.byref(p),fs,hz,db)
    for kind,actual in ((7,p.pre),(6,p.post)):
     plan=(C.c_float*7)();setup(plan,kind,C.c_float(hz/fs),.7070000171661377,db)
     assert bytes(plan)[:20]==bytes(actual)[:20],(fs,hz,db,kind,list(plan),list(actual))
    plan_cases+=1
 # Whole original node with model values supplied, oversampling disabled, and
 # fixed filter plans supplied in place of native coefficient preparation.
 base=C.addressof(state);values={}
 def value(pointer,*_):return values[pointer-base]
 getter=C.CFUNCTYPE(C.c_float,C.c_void_p,C.c_int)(value)
 smooth=C.CFUNCTYPE(C.c_float,C.c_void_p,C.c_float)(value)
 toggle=C.CFUNCTYPE(C.c_float,C.c_void_p)(lambda pointer:1. if pointer-base==0x160 else 0.)
 def coefficients(pointer,kind,*_):
  src=p.pre if kind==7 else p.post;C.memmove(pointer,C.addressof(src),28)
 preparecoef=C.CFUNCTYPE(None,C.c_void_p,C.c_int,C.c_float,C.c_float,C.c_float)(coefficients)
 model=C.create_string_buffer(0x100)
 access=C.CFUNCTYPE(C.c_void_p,C.c_void_p)(lambda _:C.addressof(model))
 write=C.CFUNCTYPE(None,C.c_void_p,C.c_float)(lambda *_:None)
 commit=C.CFUNCTYPE(None,C.c_void_p)(lambda *_:None)
 for addr,fn in ((0x60f750,getter),(0x60f480,smooth),(0x60f870,toggle),(0x60f450,access),(0x12c2e0,write),(0x60fd50,commit)):
  n.image[addr:addr+12]=b'\x48\xb8'+struct.pack('<Q',C.cast(fn,C.c_void_p).value)+b'\xff\xe0'
 stub=0x14e4354;slot=stub+6+struct.unpack_from('<i',n.image,stub+2)[0]
 struct.pack_into('<Q',n.image,slot,C.cast(n.libm.log10f,C.c_void_p).value)
 node=C.CFUNCTYPE(None,C.c_void_p,C.c_void_p)(n.base+0x533d20)
 lib.rs_master_maximizer_v2_process.argtypes=[C.POINTER(State),C.POINTER(Params),C.POINTER(C.c_float),C.POINTER(C.c_float),C.c_size_t]
 plans=[C.create_string_buffer(64*28),C.create_string_buffer(64*28),(C.c_float*64)(),(C.c_float*64)()]
 blocks=0
 for fs in (1000,44100,48000,96000,192000):
  for layers in (1,2,4):
   for release in (0,.002,.1):
    C.memset(state,0,C.sizeof(state));s=State();p.stages=layers;p.channels=2;p.input_gain=1.3;p.correction=1;p.drive=1.8;p.shape_gain=.87;p.shape_mix=.7;p.shape=.3;p.shape_ceiling=.91;p.ceiling=.6;p.output_gain=1.2;p.wet=.8;p.dc_feed=.99;p.dc_feedback=.98
    import math
    lib.rs_master_maximizer_v2_plan(C.byref(p),fs,500,0)
    p.release=math.exp(-1/(release*fs)) if release else 0
    values.update({0xa70:p.input_gain,0xb58:p.output_gain,0x988:p.wet,0xef8:layers,0x11b0:500.,0x10c8:1.,0x6d0:p.drive,0x7b8:p.shape_gain,0x8a0:p.shape_mix,0x330:p.shape,0x5e8:p.shape_ceiling,0x500:p.ceiling,0x418:0.,0xc40:release})
    struct.pack_into('<f',state,0xe8,fs);struct.pack_into('<i',state,0x14c,2)
    struct.pack_into('<f',state,0x155c,1.);struct.pack_into('<2f',state,0x156c,p.dc_feed,p.dc_feedback)
    for off,plan in zip((0x14f0,0x1508,0x1520,0x1538),plans):struct.pack_into('<Q',state,off,C.addressof(plan))
    for block in range(32):
     arr=[(C.c_float*64)(*[rng.uniform(-1,1) if block<24 else 0 for _ in range(64)]) for ch in range(2)]
     carr=[(C.c_float*64)(*a) for a in arr];ptrs=(C.POINTER(C.c_float)*2)(*arr)
     buf=C.create_string_buffer(32);struct.pack_into('<Q',buf,8,C.addressof(ptrs));struct.pack_into('<i',buf,16,2);struct.pack_into('<f',buf,24,1.)
     node(state,buf);lib.rs_master_maximizer_v2_process(C.byref(s),C.byref(p),carr[0],carr[1],64)
     for ch in range(2):
      assert bytes(arr[ch])==bytes(carr[ch]),(fs,layers,release,block,ch,'audio',next((i,float(a),float(b)) for i,(a,b) in enumerate(zip(arr[ch],carr[ch])) if a!=b))
     for stage in range(layers):
      for ch in range(2):
       for offset,h in ((0x13b0,s.pre),(0x1430,s.post)):
        start=offset+stage*32+ch*16;assert state.raw[start:start+16]==bytes(h[stage][ch]),'filter state'
       start=0x14b0+stage*16+ch*8;assert state.raw[start:start+8]==bytes(s.dc[stage][ch]),'DC state'
      for ch in range(2):assert state.raw[0x1384+ch*16+stage*4:0x1388+ch*16+stage*4]==struct.pack('<f',s.reduction[stage][ch]),'reduction state'
     blocks+=1

 return dict(binary_sha256=SHA256,cases=cases,samples=samples,bitwise_equal=True,outer_blocks=blocks,coefficient_plans=plan_cases,scope='Original0x533d20 full node supplied control getter/smoother, native pre/post coefficient preparation, oversampling disabled: release, stereo link, DC, wet/dry, layers and persistent histories compared bitwise. Also original0x534ab0 complete pre-filter/waveshaper/post-filter core; supplied stable coefficients and physical control values,4layers2channels, all states and output compared. 140 independent complementary-shelf plans compared bitwise; dynamic tilt automation, native model smoothing, oversampling and original host excluded.')
if __name__=='__main__':
 p=argparse.ArgumentParser();p.add_argument('binary',type=Path);p.add_argument('library',type=Path);p.add_argument('--output',type=Path);a=p.parse_args();r=compare(a.binary,a.library)
 if a.output:a.output.write_text(json.dumps(r,indent=2)+'\n')
 print(json.dumps(r,indent=2))
