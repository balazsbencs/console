#!/usr/bin/env python3
"""Validate native IR loader fixture invariants with supplied decoded samples.
This checks the repaired ABI and native normalization, not C parity.
"""
import argparse
import ctypes as C
import json
from pathlib import Path
import random
from native_space_ir_v2_probe import NativeSpaceIrV2
from compare_native_digital_preamp import SHA256

def run(binary):
    n=NativeSpaceIrV2(binary);cases=[];rng=random.Random(122)
    for count in (8,64,1024,10003):
      left=[C.c_float(rng.uniform(-1,1)).value for _ in range(count)]
      for rate in (44100,48000,96000):
       for size in (.5,1,2):
        a=n.prepare(left,[x*.25 for x in left],rate=rate,stretch=size)
        frames=max(1,int(C.c_float(C.c_float(count).value*C.c_float(C.c_float(rate/48000).value*size).value).value))
        assert len(a[0])==frames,(count,rate,size,len(a[0]),frames)
        energy=[0.,0.]
        for c in range(2):
         for x in a[c]:energy[c]=C.c_float(energy[c]+C.c_float(x*x).value).value
        assert abs(max(energy)-.015625)<3e-7,(count,rate,size,energy)
        assert all(abs(x*.25-y)<1e-8 for x,y in zip(*a))
        cases.append(dict(source_frames=count,output_frames=frames,rate=rate,stretch=size,energy=energy))
    impulse=n.prepare([1.]+[0.]*1023,[0.]*1024)
    assert max(range(1024),key=lambda i:abs(impulse[0][i]))==2
    return dict(binary_sha256=SHA256,cases=cases,passed=True,source_impulse_delay_at_unit_ratio=2,
                scope='Original decoded-WAV loader preparation0x4f70eb..0x4f7ec9 with supplied stereo decoded buffers, config, worker and allocator; excludes decoding, FFT creation, swaps and original host. Not C DSP parity.')
if __name__=='__main__':
 p=argparse.ArgumentParser(description=__doc__);p.add_argument('binary',type=Path);p.add_argument('--output',type=Path);a=p.parse_args();r=run(a.binary)
 if a.output:a.output.write_text(json.dumps(r,indent=2)+'\n')
 print('Passed',len(r['cases']),'native IR fixture cases')
