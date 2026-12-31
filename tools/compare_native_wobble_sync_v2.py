#!/usr/bin/env python3
"""Compare original v2 note-period clamping and double sync calculations."""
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


class Sync(C.Structure):
    _fields_ = [('rate', C.c_double), ('cycle', C.c_double), ('period', C.c_float)]


def compare(binary, library):
    if platform.system() != 'Linux' or platform.machine() != 'x86_64':
        raise RuntimeError('Probe requires Linux x86_64')
    data = binary.read_bytes()
    if hashlib.sha256(data).hexdigest() != SHA256:
        raise ValueError('Reference hash mismatch')
    image = mmap.mmap(-1, len(data), prot=7)
    image.write(data)
    base = C.addressof(C.c_char.from_buffer(image))
    prologue = bytes.fromhex('55534881ec28010000488dac24200100004889fb')
    setup = bytes.fromhex('f20f108b001b0000f20f118d28ffffff')
    epilogue = bytes.fromhex('4881c4280100005b5dc3')
    wrappers = mmap.mmap(-1, 4096, prot=7)
    addr = C.addressof(C.c_char.from_buffer(wrappers))
    native = []
    regions = ((0x5d80c0, 0x5d8111, -0xd0, -0x110),
               (0x5d848d, 0x5d84de, -0xa0, -0xd8))
    for i, (start, end, rate_local, cycle_local) in enumerate(regions):
        # Copy original double locals to synthetic output slots, without
        # altering the clamp, divisions, floor instruction or subtraction.
        capture = b'\xf2\x0f\x10\x8d' + struct.pack('<i', rate_local)
        capture += bytes.fromhex('f20f118b081b0000')
        capture += b'\xf2\x0f\x10\x8d' + struct.pack('<i', cycle_local)
        capture += bytes.fromhex('f20f118b101b0000') + epilogue
        image[end:end + len(capture)] = capture
        code = prologue + setup + b'\x48\xb8' + struct.pack('<Q', base + start) + b'\xff\xe0'
        wrappers[i * 128:i * 128 + len(code)] = code
        native.append(C.CFUNCTYPE(None, C.c_void_p, C.c_float)(addr + i * 128))
    lib = C.CDLL(str(library.resolve()))
    lib.retro_wobble_sync_calculate.argtypes = [C.c_uint, C.c_float, C.c_double, C.c_double, C.POINTER(Sync)]
    state = C.create_string_buffer(0x1b20)
    rng = random.Random(90123)
    cases = 0
    for layer in range(2):
        low, high = ((.0625, 6), (.01171875, .125))[layer]
        periods = [-1, 0, low, high, low * .999, low * 1.001, high * .999, high * 1.001, 100]
        periods += [rng.uniform(0, 8) for _ in range(256)]
        positions = [-1000000, -1, -.5, -0.0, 0, .5, 1, 1000000]
        positions += [rng.uniform(-10000, 10000) for _ in range(32)]
        for period in periods:
            for position in positions:
                numerator = rng.uniform(0, 4)
                struct.pack_into('<d', state, 0x1488, numerator)
                struct.pack_into('<d', state, 0x1b00, position)
                native[layer](state, period)
                out = Sync()
                assert lib.retro_wobble_sync_calculate(layer, period, position, numerator, C.byref(out))
                assert bytes(out)[:16] == state.raw[0x1b08:0x1b18], (layer, period, position)
                assert 0 <= out.cycle < 1
                cases += 1
    wrappers.close()
    image.close()
    return dict(binary_sha256=SHA256, cases=cases, double_values=cases * 2,
                bitwise_equal=True,
                limits='Original period clamp, divisions and floor/fraction extraction with supplied BarSync position and rate numerator. Excludes host transport mapping, latency correction, waveform offset/cache, oscillator writes and audio.')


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
