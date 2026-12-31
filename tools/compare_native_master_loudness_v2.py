#!/usr/bin/env python3
"""Original weighted loudness accumulation with synthetic numeric state."""
import argparse,ctypes as C,json,random,struct
from pathlib import Path
from native_noise_v2_probe import NativeNoiseToneV2
from compare_native_digital_preamp import SHA256
class Meter(C.Structure):
 _fields_=[('coeff',(C.c_float*7)*2),('history',((C.c_float*4)*8)*2),('rate',C.c_float),('channels',C.c_int),('integration_frames',C.c_float),('feedback',C.c_float),('energy',C.c_float),('peak',C.c_float)]
def compare(binary,library):
 n=NativeNoiseToneV2(binary);lib=C.CDLL(str(library.resolve()))
 lib.rs_master_loudness_v2_prepare.argtypes=[C.POINTER(Meter),C.c_float,C.c_int,C.c_float,C.c_float]
 lib.rs_master_loudness_v2_process.argtypes=[C.POINTER(Meter),C.POINTER(C.POINTER(C.c_float)),C.c_size_t,C.c_float]
 run=C.CFUNCTYPE(None,C.c_void_p,C.POINTER(C.POINTER(C.c_float)),C.c_int,C.c_float)(n.base+0x3b23d0)
 prepare=C.CFUNCTYPE(None,C.c_void_p,C.c_int,C.c_float,C.c_float,C.c_float)(n.base+0x3b20c0)
 lib.rs_master_loudness_v2_read.argtypes=[C.POINTER(Meter),C.c_int];lib.rs_master_loudness_v2_read.restype=C.c_float
 lib.rs_master_loudness_v2_drain.argtypes=[C.POINTER(Meter),C.c_size_t]
 read=[C.CFUNCTYPE(C.c_float,C.c_void_p)(n.base+x) for x in (0x3b28d0,0x3b2920)]
 drain=C.CFUNCTYPE(None,C.c_void_p,C.c_int)(n.base+0x3b2620)
 stub=0x14e4354;slot=stub+6+struct.unpack_from('<i',n.image,stub+2)[0]
 struct.pack_into('<Q',n.image,slot,C.cast(n.libm.log10f,C.c_void_p).value)
 rng=random.Random(394);samples=cases=0
 for fs in (1000,22050,44100,48000,96000,192000,1536000):
  for channels in (0,1,2,8):
   s=Meter();native=C.create_string_buffer(0x150)
   assert lib.rs_master_loudness_v2_prepare(C.byref(s),fs,channels,3,4)
   prepare(native,channels,fs,3,4)
   # Compare actual coefficient values; cached alpha/cosine slots unused by C.
   for off in (0,28):assert native.raw[off:off+20]==bytes(s)[off:off+20],(fs,channels,'coeff')
   for block in range(256):
    arrays=[(C.c_float*64)(*[rng.uniform(-1,1) if block%9 else 0 for _ in range(64)]) for _ in range(channels)]
    ptrs=(C.POINTER(C.c_float)*channels)(*arrays);gain=C.c_float(.7).value
    run(native,ptrs,64,gain);lib.rs_master_loudness_v2_process(C.byref(s),ptrs,64,gain)
    assert native.raw[0x38:0x138]==bytes(s)[0x38:0x138],(fs,channels,block,'history')
    assert native.raw[0x148:0x150]==bytes(s)[0x148:0x150],(fs,channels,block,'energy',struct.unpack_from('<2f',native,0x148),s.energy,s.peak)
    for peak in (0,1):
     assert struct.pack('<f',read[peak](native))==struct.pack('<f',lib.rs_master_loudness_v2_read(C.byref(s),peak)),(fs,channels,block,'readout')
    if block%13==0:
     drain(native,73);lib.rs_master_loudness_v2_drain(C.byref(s),73)
     assert native.raw[0x38:0x150]==bytes(s)[0x38:0x150],(fs,channels,block,'drain')
    samples+=64*channels
   cases+=1
 return dict(binary_sha256=SHA256,cases=cases,channel_samples=samples,bitwise_equal=True,scope='Original prepare0x3b20c0 and accumulate0x3b23d0 with supplied numeric state; includes native silent drain0x3b2620 and energy/peak dB readouts0x3b28d0/0x3b2920; excludes model publish cadence, GUI presence-gating, complete Match behavior and original host.')
if __name__=='__main__':
 p=argparse.ArgumentParser();p.add_argument('binary',type=Path);p.add_argument('library',type=Path);p.add_argument('--output',type=Path);a=p.parse_args();r=compare(a.binary,a.library)
 if a.output:a.output.write_text(json.dumps(r,indent=2)+'\n')
 print(r)
