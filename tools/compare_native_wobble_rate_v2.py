#!/usr/bin/env python3
"""Compare settled free-rate writes and per-channel phase increments."""
import argparse
import ctypes as C
import hashlib
import json
import mmap
from pathlib import Path
import platform
import random
import struct
from compare_native_digital_preamp import SHA256

Matrix = (C.c_float * 2) * 2


class Rate(C.Structure):
    _fields_ = [('hz', Matrix), ('increment', Matrix), ('scale', Matrix)]


def compare(binary, library):
    if platform.system() != 'Linux' or platform.machine() != 'x86_64':
        raise RuntimeError('Probe requires Linux x86_64')
    data = binary.read_bytes()
    if hashlib.sha256(data).hexdigest() != SHA256:
        raise ValueError('Reference hash mismatch')
    image = mmap.mmap(-1, len(data), prot=7)
    image.write(data)
    base = C.addressof(C.c_char.from_buffer(image))
    image[0x60f750:0x60f755] = bytes.fromhex('f30f1007c3')
    prologue = bytes.fromhex('55534881ec28010000488dac24200100004889fb')
    epilogue = bytes.fromhex('4881c4280100005b5dc3')
    wrappers = mmap.mmap(-1, 4096, prot=7)
    addr = C.addressof(C.c_char.from_buffer(wrappers))
    native = []
    for i, (start, end) in enumerate(((0x5d8195, 0x5d81e6), (0x5d829e, 0x5d82e0))):
        image[end:end + len(epilogue)] = epilogue
        # Native Wow loads an unrelated sync branch operand from this local;
        # return patch stops before that branch. Initialize it explicitly.
        setup = bytes.fromhex('0f57c0f30f11857cffffff')
        code = prologue + setup + b'\x48\xb8' + struct.pack('<Q', base + start) + b'\xff\xe0'
        wrappers[i * 128:i * 128 + len(code)] = code
        native.append(C.CFUNCTYPE(None, C.c_void_p)(addr + i * 128))
    lib = C.CDLL(str(library.resolve()))
    lib.retro_wobble_rate_prepare.argtypes = [C.POINTER(Rate), C.c_float]
    lib.retro_wobble_rate_apply.argtypes = [C.POINTER(Rate), C.POINTER(C.c_float), C.c_uint]
    rng = random.Random(33111)
    cases = 0
    hz_offsets = ((0x14c0, 0x1520), (0x14f0, 0x1550))
    increment_offsets = ((0x14bc, 0x151c), (0x14ec, 0x154c))
    scale_offsets = ((0x14c4, 0x1524), (0x14f4, 0x1554))
    rates = (32000, 44100, 48000, 88200, 96000, 176400, 192000)
    for fs in rates:
        port = Rate()
        assert lib.retro_wobble_rate_prepare(C.byref(port), fs)
        state = C.create_string_buffer(0x1b10)
        for c in range(2):
            for l in range(2):
                # Include independent channel scales, as represented in native state.
                port.scale[c][l] *= (1, .9, 1.1, .75)[c * 2 + l]
                struct.pack_into('<f', state, scale_offsets[c][l], port.scale[c][l])
        for i in range(2048):
            hz = (C.c_float * 2)(rng.uniform(.1, 4), rng.uniform(6, 20))
            mask = i % 4
            for layer in range(2):
                if mask & (1 << layer):
                    struct.pack_into('<f', state, (0x360, 0x448)[layer], hz[layer])
                    native[layer](state)
            assert lib.retro_wobble_rate_apply(C.byref(port), hz, mask)
            for c in range(2):
                for l in range(2):
                    for field, offset in (('hz', hz_offsets[c][l]), ('increment', increment_offsets[c][l])):
                        assert struct.pack('<f', getattr(port, field)[c][l]) == state.raw[offset:offset + 4], (fs, i, c, l, field)
            cases += 1
    wrappers.close()
    image.close()
    return dict(binary_sha256=SHA256, sample_rates=list(rates), cases=cases,
                compared_cache_values=cases * 8, bitwise_equal=True,
                limits='Original free-rate cache writes with supplied physical-Hz getters and per-channel scales. Excludes normalized metadata callback, dirty/sync branch selection, transport and audio.')


if __name__ == '__main__':
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument('binary', type=Path)
    p.add_argument('library', type=Path)
    p.add_argument('--output', type=Path)
    args = p.parse_args()
    report = json.dumps(compare(args.binary, args.library), indent=2) + '\n'
    if args.output:
        args.output.write_text(report)
    print(report, end='')
