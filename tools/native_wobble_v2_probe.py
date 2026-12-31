#!/usr/bin/env python3
"""Synthetic v2 Wobbler kernel fixture; no constructor or original host runs."""
import ctypes as C
import hashlib
import mmap
import platform
import struct
from pathlib import Path
from compare_native_digital_preamp import SHA256


class NativeWobbleV2:
    def __init__(self, binary, fs=48000):
        if platform.system() != 'Linux' or platform.machine() != 'x86_64':
            raise RuntimeError('Probe requires Linux x86_64')
        data = Path(binary).read_bytes()
        if hashlib.sha256(data).hexdigest() != SHA256:
            raise ValueError('Reference hash mismatch')
        self.image = mmap.mmap(-1, len(data), prot=7)
        self.image.write(data)
        self.base = C.addressof(C.c_char.from_buffer(self.image))
        for i, address in enumerate(struct.unpack_from('<11Q', data, 0x180aec0)):
            struct.pack_into('<Q', self.image, 0x180aec0 + i * 8, self.base + address)
        self.state = C.create_string_buffer(0x1b20)
        self.keep = []
        # Original virtual smoothing reset used when processing resumes.
        vtable = C.create_string_buffer(0x98); self.keep.append(vtable)
        struct.pack_into('<Q', vtable, 0x90, self.base + 0x5d7360)
        struct.pack_into('<Q', self.state, 0, C.addressof(vtable))
        self.fs = fs
        for address in (0x60f750, 0x60aa30, 0x60f870):
            self.image[address:address + 5] = bytes.fromhex('f30f1007c3')
        self.image[0x60f450:0x60f454] = bytes.fromhex('4889f8c3')
        self.image[0x60fd50] = 0xc3  # feedback model notification only
        self.image[0x4bff50:0x4bff55] = bytes.fromhex('f20f1007c3')
        libm, libc = C.CDLL('libm.so.6'), C.CDLL(None)
        for stub, name, lib in ((0x14e3f88, 'expf', libm), (0x14e3d7e, 'exp10', libm), (0x14e43f0, 'memcpy', libc)):
            slot = stub + 6 + struct.unpack_from('<i', data, stub + 2)[0]
            struct.pack_into('<Q', self.image, slot, C.cast(getattr(lib, name), C.c_void_p).value)
        guard = C.c_uint64(0x12345678); self.keep.append(guard)
        struct.pack_into('<Q', self.image, 0x17e46e0, C.addressof(guard))
        for offset, value in ((0x158, 1), (0x190, .4), (0x278, .1), (0x360, 1), (0x448, 10),
                              (0x530, 1), (0x650, 1), (0x568, .25), (0x688, .03125),
                              (0x818, 1), (0x1bc, .8), (0x13e8, 1 / fs), (0x1af8, 1 / 64),
                              (0x1acc, 3), (0x1ad0, 1), (0x1ad4, 1)):
            self.f32(offset, value)
        self.state[0x13f4] = b'\x01'
        self.state[0x1404] = b'\x01'
        for offset, value in ((0x14c, 2), (0x13f0, 2 * int(fs * .02) + 1),
                              (0x1afc, 10), (0x1b00, 10), (0x1408, -1)):
            struct.pack_into('<i', self.state, offset, value)
        # Execute original filter/smoother coefficient preparation rather than
        # rebuilding those constants in Python. Allocation/lifecycle code is
        # excluded; the ABI wrapper provides r14, xmm4 and stack scratch.
        self.f32(0x1574, 1)
        self.image[0x5d7297:0x5d72a0] = bytes.fromhex('4883c448415e5dc390')
        wrapper = mmap.mmap(-1, 4096, prot=7)
        code = bytes.fromhex('5541564883ec48488d6c24404989fe0f28e0')
        code += b'\x48\xb8' + struct.pack('<Q', self.base + 0x5d700a) + b'\xff\xe0'
        wrapper[:len(code)] = code
        prepare = C.CFUNCTYPE(None, C.c_void_p, C.c_float)(C.addressof(C.c_char.from_buffer(wrapper)))
        prepare(self.state, fs)
        wrapper.close()
        for offset in range(0x15b8, 0x16bd, 20):
            self.state[offset + 16] = b'\x01'
        length = 2 * int(fs * .02) + 1
        capacity = 1 << (length - 1).bit_length()
        for c in range(2):
            ring = (C.c_float * capacity)(); self.keep.append(ring)
            struct.pack_into('<QII', self.state, 0x1418 + 16 * c, C.addressof(ring), capacity - 1, 0)
            wave = (C.c_float * 64)(); pointer = C.c_void_p(C.addressof(wave))
            self.keep.extend([wave, pointer])
            struct.pack_into('<Q', self.state, 0x16d8 + c * 40, C.addressof(pointer))
        for offset in (0x14a0, 0x14d0, 0x1500, 0x1530):
            struct.pack_into('<Q', self.state, offset, self.base + 0x483d60)
            struct.pack_into('<Q', self.state, offset + 8, self.base + 0x5160b0)
            self.f32(offset + 24, .75); self.f32(offset + 36, 1 / fs)
        for offset in (0x8c0, 0x9a8, 0xc60, 0xd48): self.f32(offset, .5)
        self.process_fn = C.CFUNCTYPE(None, C.c_void_p, C.c_void_p)(self.base + 0x5d7620)

    def align_initial_state(self):
        """Supply the study's initial fade and gain histories; not constructor parity."""
        length = int(C.c_float(C.c_float(self.fs * .5).value / 64).value)
        struct.pack_into('<ii', self.state, 0x1ac0, -length, length)
        self.f32(0x1ad0, 0)  # previous Mix
        self.f32(0x1ad4, 0)  # previous output gain

    def f32(self, offset, value):
        struct.pack_into('<f', self.state, offset, value)

    def process(self, left, right, position=0, numerator=.5, activity=1):
        arrays = [(C.c_float * 64)(*channel) for channel in (left, right)]
        pointers = (C.c_void_p * 2)(*(C.addressof(a) for a in arrays))
        context = C.create_string_buffer(32)
        struct.pack_into('<Q', context, 8, C.addressof(pointers))
        struct.pack_into('<f', context, 24, activity)
        struct.pack_into('<d', self.state, 0x1438, position)
        struct.pack_into('<d', self.state, 0x1488, numerator)
        self.process_fn(self.state, context)
        return [list(a) for a in arrays]


if __name__ == '__main__':
    import sys, math
    native = NativeWobbleV2(sys.argv[1])
    out = native.process([math.sin(i * .1) for i in range(64)], [0] * 64)
    assert all(math.isfinite(x) for row in out for x in row)
    print(out[0][:8])
