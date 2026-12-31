#!/usr/bin/env python3
"""Compare isolated v2 prepare and Warp smoothing instructions with C."""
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


class Smooth(C.Structure):
    _fields_ = [('threshold', C.c_float), ('value', C.c_float),
                ('feed', C.c_float), ('max_step', C.c_float), ('initial', C.c_ubyte)]


def compare(binary, library):
    if platform.system() != 'Linux' or platform.machine() != 'x86_64':
        raise RuntimeError('Probe requires Linux x86_64')
    data = binary.read_bytes()
    if hashlib.sha256(data).hexdigest() != SHA256:
        raise ValueError('Reference hash mismatch')
    image = mmap.mmap(-1, len(data), prot=mmap.PROT_READ | mmap.PROT_WRITE | mmap.PROT_EXEC)
    image.write(data)
    base = C.addressof(C.c_char.from_buffer(image))
    libc = C.CDLL('libm.so.6')
    struct.pack_into('<Q', image, 0x17e79d8, C.cast(libc.expf, C.c_void_p).value)
    # Synthetic ABI entry/exit only. The arithmetic and conditional branches
    # stay at their original offsets, with their original RIP-relative data.
    image[0x5d7119:0x5d7122] = bytes.fromhex('4883c448415e5dc390')
    image[0x5d77f6:0x5d7800] = bytes.fromhex('4881c4280100005b5dc3')
    wrappers = mmap.mmap(-1, 4096, prot=mmap.PROT_READ | mmap.PROT_WRITE | mmap.PROT_EXEC)
    addr = C.addressof(C.c_char.from_buffer(wrappers))
    prep = bytes.fromhex('5541564883ec48488d6c24404989fe0f28e0')
    prep += b'\x48\xb8' + struct.pack('<Q', base + 0x5d70ac) + b'\xff\xe0'
    tick = bytes.fromhex('55534881ec28010000488dac24200100004889fb')
    tick += b'\x48\xb8' + struct.pack('<Q', base + 0x5d7793) + b'\xff\xe0'
    wrappers[:len(prep)] = prep
    wrappers[128:128 + len(tick)] = tick
    native_prep = C.CFUNCTYPE(None, C.c_void_p, C.c_float)(addr)
    native_tick = C.CFUNCTYPE(None, C.c_void_p, C.c_float)(addr + 128)
    lib = C.CDLL(str(library.resolve()))
    lib.retro_wobble_smooth_prepare.argtypes = [C.POINTER(Smooth), C.c_float]
    lib.retro_wobble_smooth_tick.argtypes = [C.POINTER(Smooth), C.c_float]
    lib.retro_wobble_smooth_tick.restype = C.c_float
    state = C.create_string_buffer(0x1b10)
    rng = random.Random(8912)
    ticks = 0
    rates = (32000, 44100, 48000, 88200, 96000, 176400, 192000)
    for rate in rates:
        native_prep(state, rate)
        port = Smooth()
        lib.retro_wobble_smooth_prepare(C.byref(port), rate)
        assert bytes(port)[:4] == state.raw[0x15b8:0x15bc]
        assert bytes(port)[8:16] == state.raw[0x15c0:0x15c8]
        # Also test non-settled coefficients, threshold equality and step limits.
        for feed, step in ((port.feed, port.max_step), (.01, .1), (.5, .016384), (1, 2)):
            port.feed, port.max_step = feed, step
            port.initial = 1
            C.memmove(C.addressof(state) + 0x1630, C.byref(port), C.sizeof(port))
            targets = [0, 0, 1, 1, .5, .5000001, .4999999] + [rng.random() for _ in range(1024)]
            for i, target in enumerate(targets):
                if i % 97 == 0:
                    port.initial = 1
                    state[0x1640] = b'\x01'
                # Native fragment performs Warp inversion, so feed its model
                # value and reproduce the same float subtraction for C.
                model = C.c_float(target).value
                physical = C.c_float(1 - model).value
                native_tick(state, model)
                lib.retro_wobble_smooth_tick(C.byref(port), physical)
                assert bytes(port)[:17] == state.raw[0x1630:0x1641], (rate, i, feed, step)
                ticks += 1
    wrappers.close()
    image.close()
    return dict(binary_sha256=SHA256, sample_rates=list(rates), ticks=ticks,
                bitwise_state_equal=True,
                limits='Isolated native prepare and first Warp smoother; synthetic ABI/state and Linux expf. Excludes scheduler, other mappings, delay, and host lifecycle.')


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
