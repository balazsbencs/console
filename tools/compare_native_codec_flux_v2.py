#!/usr/bin/env python3
import argparse,ctypes as C,json,struct,random
from pathlib import Path
from native_codec_v2_probe import NativeCodecV2
from compare_native_loss_flux_v2 import f,ft
from compare_native_digital_preamp import SHA256
class Bank(C.Structure):_fields_=[('generator',(C.c_ubyte*40)*2),('output',C.c_float*2)]
class Controls(C.Structure):_fields_=[(s,C.c_float) for s in ('magnitude','amount','flux','balance')]+[(s,C.c_int) for s in ('enabled','mode','feedback')]
class Target(C.Structure):_fields_=[(s,C.c_float) for s in ('threshold_raw','shift_raw','threshold_db','formant','lossy','shift')]
def compare(binary,library):
 n=NativeCodecV2(binary);lib=C.CDLL(str(library.resolve()));lib.rs_codec_flux_v2_reset.argtypes=[C.POINTER(Bank),C.c_int];lib.rs_codec_flux_v2_tick.argtypes=[C.POINTER(Bank),C.c_float,C.POINTER(Controls),C.POINTER(Target)]
 reset=C.CFUNCTYPE(None,C.c_void_p,C.c_int)(n.base+0x513100);drive=C.CFUNCTYPE(None,C.c_void_p,C.c_float)(n.base+0x3b39b0);ticks=0
 for rate in (32000,44100,48000,88200,96000,176400,192000):
  for offset in (0,100):
   handler=C.create_string_buffer(0x15030);store=C.create_string_buffer(8);table=C.create_string_buffer(64);struct.pack_into('<Q',handler,0x10,C.addressof(store));struct.pack_into('<Q',store,0,C.addressof(table));values={}
   @C.CFUNCTYPE(C.c_float,C.c_void_p,C.c_int)
   def get(_,key):return values[key]
   @C.CFUNCTYPE(None,C.c_void_p,C.c_int,C.c_float)
   def put(_,key,value):values[key]=value
   struct.pack_into('<Q',table,0x38,C.cast(get,C.c_void_p).value);struct.pack_into('<Q',table,0x30,C.cast(put,C.c_void_p).value)
   for i in range(2):
    off=0x20+i*0x70;key=10+i*10;struct.pack_into('<6i',handler,off,key,key+1,key+4,key+3,key+2,-1);struct.pack_into('<i',handler,off+0x20,offset+15+i);struct.pack_into('<i',handler,off+0x60,ord('O'));struct.pack_into('<Q',handler,off+0x68,C.addressof(handler)+off+0x70 if i==0 else 0);reset(C.addressof(handler)+off+0x28,offset+15+i)
   struct.pack_into('<Q',handler,0x15020,C.addressof(handler)+0x20);bank=Bank();lib.rs_codec_flux_v2_reset(C.byref(bank),offset);rng=random.Random(rate+offset)
   for tick in range(512):
    p=Controls(*[rng.random() for _ in range(4)],int(tick%11!=0),int(tick%7!=0),int(tick%13!=0));scaled=f(f(p.magnitude*p.flux)*ft(p.amount,0,1,0,1,.99));gate=p.enabled and p.mode and p.feedback and p.amount*p.magnitude>0
    for i in range(2):
     key=10+i*10;values.update({key:f(scaled*f((.16517852246761,.15982146561146)[i])) if gate else 0,key+1:f((.2410714328289,.125)[i]),key+2:f((.61160713434219,.60803574323654)[i]),key+3:f((.6875,.73928570747375)[i])});struct.pack_into('<f',handler,0x20+i*0x70+0x24,-1)
    target=Target();drive(handler,rate/64);assert lib.rs_codec_flux_v2_tick(C.byref(bank),rate,C.byref(p),C.byref(target))
    for i in range(2):
     off=0x20+i*0x70+0x28;assert bytes(bank.generator[i])==handler.raw[off:off+40],(rate,offset,tick,i);assert bank.output[i]==values[14+i*10]
    ticks+=1
 return dict(binary_sha256=SHA256,ticks=ticks,generator_values=ticks*2,bitwise_state_and_output_equal=True,scope='Original native NoiseGen Drive with two settled Codec nodes seeds15/16 and115/116 vs C. Resource gain/gate equations supplied independently; original observer order, target scaling and rack/host excluded.')
if __name__=='__main__':
 p=argparse.ArgumentParser();p.add_argument('binary',type=Path);p.add_argument('library',type=Path);p.add_argument('--output',type=Path);a=p.parse_args();r=compare(a.binary,a.library)
 if a.output:a.output.write_text(json.dumps(r,indent=2)+'\n')
 print(json.dumps(r))
