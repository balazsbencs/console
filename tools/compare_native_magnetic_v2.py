#!/usr/bin/env python3
"""Compare reconstructed cFlutter v2 with original audio and supplied caches."""
import argparse
import ctypes as C
import json
import math
from pathlib import Path
import struct
from native_magnetic_v2_probe import NativeMagneticV2
from compare_native_digital_preamp import SHA256

class Params(C.Structure):
    _fields_=[(k,C.c_float) for k in ('depth','depth_steer','rate_hz','stereo_phase','wear_gain','wear_pan','wear_stereo','wear_depth','dropout_steer','dropout_amount','dropout_min','dropout_max','enabled')]+[('shape',C.c_uint)]+[(k,C.c_float) for k in ('warp','morph','filter_xfade','min_hz','q')]
class Transport(C.Structure):
    _fields_=[('sync',C.c_int),('note_period',C.c_float),('latency_samples',C.c_float),('position',C.c_double),('rate_numerator',C.c_double)]

def compare(binary,library,synced=False,transitions=False):
    lib=C.CDLL(str(library.resolve()))
    lib.rs_magnetic_v2_create.restype=C.c_void_p
    lib.rs_magnetic_v2_destroy.argtypes=[C.c_void_p]
    lib.rs_magnetic_v2_set.argtypes=[C.c_void_p,C.POINTER(Params)]
    lib.rs_magnetic_v2_prepare.argtypes=[C.c_void_p,C.c_float]
    lib.rs_magnetic_v2_reset.argtypes=[C.c_void_p]
    lib.rs_magnetic_v2_reset_smoothing.argtypes=[C.c_void_p]
    lib.rs_magnetic_v2_set_transport.argtypes=[C.c_void_p,C.POINTER(Transport)]
    lib.rs_magnetic_v2_process.argtypes=[C.c_void_p,C.POINTER(C.c_float),C.POINTER(C.c_float),C.c_size_t,C.c_int]
    samples=cases=0
    for fs in (32000,44100,48000,88200,96000,176400,192000):
      for shape in range(12):
       for xf in (0,.5,1):
        native=NativeMagneticV2(binary,fs)
        state=lib.rs_magnetic_v2_create();assert state
        p=Params(.4,.1,20,.4,.3,-.4,1,.2,.3,.2,.1,.25,1,shape,.5,0,xf,300,.707)
        assert lib.rs_magnetic_v2_set(state,C.byref(p)) and lib.rs_magnetic_v2_prepare(state,fs)
        native.set({k:getattr(p,k) for k,_ in p._fields_});native.f32(0x122c,xf)
        for block in range(32):
            sync=synced
            position=block*64*(.5/fs)
            period=.0625;latency=0;numerator=.5;activity=1
            if transitions:
                # Discontinuous/negative positions are supplied explicitly; no
                # fitted phase, latency or output alignment is permitted.
                period=(.0078125,.015625,.03125,.0625,.125)[(block//3)%5]
                latency=(0,64,1024,2112)[(block//4)%4]
                numerator=(.5,.75,.25)[(block//5)%3]
                position=(-1.25,8.5,.125)[(block//7)%3]+block*64*numerator/fs
                sync=block%11!=0
                activity=int(block not in (6,7,18,19))
                p.enabled=float(block not in (12,13))
                p.depth=0 if block in (22,23,24,25) else .4
                p.wear_depth=0 if block in (24,25) else .2
            if block>=8:
                p.warp=.2+block*.01;p.morph=.2;p.depth_steer=math.sin(block*.2)*.4
                p.wear_gain=math.sin(block*.1)*.5;p.wear_pan=math.cos(block*.2)*.8
                p.min_hz=400;p.q=1.2
            native.set({k:getattr(p,k) for k,_ in p._fields_})
            assert lib.rs_magnetic_v2_set(state,C.byref(p))
            t=Transport(int(sync),period,latency,position,numerator)
            assert lib.rs_magnetic_v2_set_transport(state,C.byref(t))
            left=[C.c_float(math.sin((block*64+i)*.071)*.4).value for i in range(64)]
            right=[C.c_float(math.cos((block*64+i)*.053)*.3).value for i in range(64)]
            if transitions and block in (6,7,18,19):left=[0.]*64;right=[0.]*64
            expected=native.process(left,right,position=position,numerator=numerator,
                                    sync=sync,period=period,latency=latency,activity=activity)
            arrays=[(C.c_float*64)(*x) for x in (left,right)]
            at=0
            for n in ((1,7,13,3,29,11) if block%2 else (64,)):
                ptr=lambda x:C.cast(C.byref(x,at*4),C.POINTER(C.c_float))
                assert lib.rs_magnetic_v2_process(state,ptr(arrays[0]),ptr(arrays[1]),n,activity);at+=n
            for c in range(2):
                for i,(a,b) in enumerate(zip(expected[c],arrays[c])):
                    assert struct.pack('<f',a)==struct.pack('<f',b),(fs,shape,xf,block,c,i,a,b,a-b)
            samples+=128
        cases+=1;lib.rs_magnetic_v2_destroy(state);native.image.close()
    return dict(binary_sha256=SHA256,synced=synced,transitions=transitions,cases=cases,compared_channel_samples=samples,bitwise_equal=True,
                limits='Original cFlutter audio with supplied physical metadata caches, activity and aligned deterministic initial histories. Constructor/graph/Focus and whole original host excluded.')
if __name__=='__main__':
 p=argparse.ArgumentParser(description=__doc__);p.add_argument('binary',type=Path);p.add_argument('library',type=Path);p.add_argument('--output',type=Path);p.add_argument('--sync',action='store_true');p.add_argument('--transitions',action='store_true');a=p.parse_args();report=compare(a.binary,a.library,a.sync,a.transitions)
 if a.output:a.output.write_text(json.dumps(report,indent=2)+'\n')
 print(json.dumps(report))
