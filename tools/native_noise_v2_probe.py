#!/usr/bin/env python3
"""Original v2 Noise Tone numeric slices with supplied caches and buffers."""
import ctypes as C
import mmap
import struct
from native_wobble_v2_probe import NativeWobbleV2


class NativeNoiseToneV2(NativeWobbleV2):
    def __init__(self, binary):
        super().__init__(binary)
        self.libm = C.CDLL('libm.so.6')
        for f in (self.libm.sinf, self.libm.cosf):
            f.argtypes = [C.c_float]; f.restype = C.c_float
        @C.CFUNCTYPE(C.c_double, C.c_float)
        def sincos(angle):
            return struct.unpack('<d', struct.pack('<2f', self.libm.sinf(angle), self.libm.cosf(angle)))[0]
        self.keep.append(sincos)
        struct.pack_into('<Q', self.image, 0x17e7758, C.cast(sincos, C.c_void_p).value)
        struct.pack_into('<Q', self.image, 0x17e7728, C.cast(self.libm.exp10f, C.c_void_p).value)
        self.state = C.create_string_buffer(0x1200)
        self.audio = (C.c_float * 128)()
        self.channels = (C.c_void_p * 2)(C.addressof(self.audio), C.addressof(self.audio) + 256)
        self.shim = mmap.mmap(-1, 4096, prot=7)
        address = C.addressof(C.c_char.from_buffer(self.shim))
        prologue = bytes.fromhex('554889e54157415641554154534881ec280a00004989fd')
        epilogue = bytes.fromhex('4881c4280a00005b415c415d415e415f5dc3')
        for offset, entry in ((0, 0x558fb7), (64, 0x559493)):
            code = prologue + b'\x48\xb8' + struct.pack('<Q', self.base + entry) + b'\xff\xe0'
            self.shim[offset:offset+len(code)] = code
        self.shim[128:128+len(epilogue)] = epilogue
        for exit_address in (0x5590b5, 0x5596b4):
            self.image[exit_address:exit_address+12] = b'\x48\xb8' + struct.pack('<Q', address+128) + b'\xff\xe0'
        self.image[0x55859b:0x5585a4] = bytes.fromhex('4883c4105b415e5dc3')
        for function in (0x569090, 0x5690f0, 0x569190):
            self.image[function] = 0xc3  # excluded sample-player preparation
        self.prepare_fn = C.CFUNCTYPE(None, C.c_void_p)(self.base+0x558420)
        self.control_fn = C.CFUNCTYPE(None, C.c_void_p)(address)
        self.filter_fn = C.CFUNCTYPE(None, C.c_void_p)(address+64)

    def prepare(self, rate, tone):
        C.memset(self.state, 0, C.sizeof(self.state))
        struct.pack_into('<Q', self.state, 0x1118, C.addressof(self.channels))
        struct.pack_into('<i', self.state, 0x1194, 2)
        self.f32(0xe8, rate)
        self.f32(0xf98, 1); self.f32(0xf9c, 1)
        self.state[0xad4] = b'\x01'
        self.prepare_fn(self.state)
        self.set(tone)

    def set(self, tone):
        self.f32(0x2c0, tone)

    def process(self, left, right):
        assert len(left) == len(right) == 64
        for i, value in enumerate(left+right): self.audio[i] = value
        self.control_fn(self.state); self.filter_fn(self.state)
        return list(self.audio[:64]), list(self.audio[64:])


class NativeNoiseFollowV2(NativeNoiseToneV2):
    def __init__(self, binary):
        super().__init__(binary)
        self.gains = (C.c_float * 64)()
        self.output = (C.c_void_p * 1)(C.addressof(self.gains))
        self.model = C.create_string_buffer(8)
        self.vtable = C.create_string_buffer(0x40)
        self.playing = True
        self.getter = C.CFUNCTYPE(C.c_float, C.c_void_p, C.c_int)(lambda *_: float(self.playing))
        struct.pack_into('<Q', self.model, 0, C.addressof(self.vtable))
        struct.pack_into('<Q', self.vtable, 0x38, C.cast(self.getter, C.c_void_p).value)
        address = C.addressof(C.c_char.from_buffer(self.shim))
        prologue = bytes.fromhex('554889e54157415641554154534881ec280a00004989fd')
        code = prologue + b'\x48\xb8' + struct.pack('<Q', self.base+0x559215) + b'\xff\xe0'
        self.shim[192:192+len(code)] = code
        self.image[0x559285:0x559291] = b'\x48\xb8' + struct.pack('<Q', address+128) + b'\xff\xe0'
        self.process_fn = C.CFUNCTYPE(None, C.c_void_p)(address+192)

    def prepare(self, rate, follow, playing):
        C.memset(self.state, 0, C.sizeof(self.state))
        struct.pack_into('<Q', self.state, 0x1118, C.addressof(self.channels))
        struct.pack_into('<Q', self.state, 0x10e8, C.addressof(self.output))
        struct.pack_into('<Q', self.state, 0xa90, C.addressof(self.model))
        struct.pack_into('<i', self.state, 0x1194, 2)
        self.f32(0xe8, rate)
        for offset, value in ((0x420, .5), (0x8a8, .94), (0x508, 3.000000238418579),
                              (0x5f0, .009999999776482582), (0x6d8, 2.9970028400421143),
                              (0x7c0, .015235929749906063), (0x990, 79.99999237060547)):
            self.f32(offset, value)
        self.set(follow, playing)
        self.filter_initialized = False

    def set(self, follow, playing):
        self.f32(0x338, follow); self.playing = bool(playing)

    def process(self, left, right):
        assert len(left) == len(right) == 64
        for i, value in enumerate(left+right): self.audio[i] = value
        for i in range(64): self.gains[i] = 123
        self.process_fn(self.state)
        if struct.unpack_from('<f', self.state, 0x338)[0] < C.c_float(.005).value and self.playing:
            assert all(value == 123 for value in self.gains)
            return [1.] * 64
        self.filter_initialized = True
        return list(self.gains)
