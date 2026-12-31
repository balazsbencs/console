#!/usr/bin/env python3
"""Synthetic v2 cFlutter audio fixture; no constructor or complete host runs."""
import ctypes as C
import struct
from native_wobble_v2_probe import NativeWobbleV2

class NativeMagneticV2(NativeWobbleV2):
    def __init__(self, binary, fs=48000):
        super().__init__(binary, fs)
        for i, pointer in enumerate(struct.unpack_from('<11Q', self.image, 0x18045b0)):
            struct.pack_into('<Q', self.image, 0x18045b0+i*8, self.base+pointer)
        libm=C.CDLL('libm.so.6')
        for stub,name in ((0x14e3f82,'exp2f'),(0x14e47e6,'tanf'),(0x14e4366,'log2f')):
            slot=stub+6+struct.unpack_from('<i',self.image,stub+2)[0]
            struct.pack_into('<Q',self.image,slot,C.cast(getattr(libm,name),C.c_void_p).value)
        self.image[0x4bbd20]=0xc3  # excluded analysis-output consumers
        self.state=C.create_string_buffer(0x1640)
        self.f32(0xe8,fs)
        struct.pack_into('<i',self.state,0x14c,2)
        self.f32(0x1628,1/64)
        self.aux=[]
        for channel in range(2):
            wave=(C.c_float*64)();pointer=C.c_void_p(C.addressof(wave));self.aux.extend([wave,pointer])
            struct.pack_into('<Q',self.state,0x1240+channel*40,C.addressof(pointer))
        self.set(dict(depth=.4,depth_steer=.1,rate_hz=20,stereo_phase=0,wear_gain=0,wear_pan=0,
                      wear_stereo=0,wear_depth=.2,dropout_steer=1,dropout_amount=0,dropout_min=.1,
                      dropout_max=.25,enabled=1,shape=0,warp=.5,morph=0,filter_xfade=0,min_hz=300,q=.707))
        C.CFUNCTYPE(None,C.c_void_p)(self.base+0x515ce0)(self.state)
        for offset in (0x1098,0x10ac,0x10c0,0x11d0,0x11fc,0x1210,0x1224): self.state[offset]=b'\1'
        self.process_fn=C.CFUNCTYPE(None,C.c_void_p,C.c_void_p)(self.base+0x516200)
        # Supplied deterministic initial dropout histories, matching the C API.
        self.f32(0x10e4,.25);self.f32(0x10e8,.1);self.f32(0x10ec,1/(.25-.1))
    def set(self, p):
        offsets=dict(enabled=0x158,depth=0x190,depth_steer=0x1c8,rate_hz=0x200,stereo_phase=0x2e8,
                     wear_gain=0x730,wear_pan=0x768,wear_stereo=0x7a0,wear_depth=0x7d8,
                     dropout_steer=0x810,dropout_amount=0x848,dropout_min=0x880,dropout_max=0x8b8,
                     shape=0x440,warp=0x478,morph=0x560,filter_xfade=0x8f0,min_hz=0x9d8,q=0xac0)
        for key,value in p.items():self.f32(offsets[key],value)
    def process(self,left,right,position=0,numerator=.5,activity=1,sync=False,period=.0625,latency=0):
        self.f32(0x320,int(sync));self.f32(0x358,period);self.f32(0x648,latency)
        struct.pack_into('<d',self.state,0x1158,position);struct.pack_into('<d',self.state,0x11a8,numerator)
        arrays=[(C.c_float*64)(*x) for x in (left,right)]
        pointers=(C.c_void_p*2)(*(C.addressof(x) for x in arrays));ctx=C.create_string_buffer(32)
        struct.pack_into('<Q',ctx,8,C.addressof(pointers));struct.pack_into('<f',ctx,24,activity)
        self.process_fn(self.state,ctx)
        return [list(a) for a in arrays]
