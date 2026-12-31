#!/usr/bin/env python3
"""Compare v2 shape, depth and noise-scale histories with original instructions."""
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
from compare_native_wobble_smoothing_v2 import Smooth

Pair = C.c_float * 2
Matrix = Pair * 2
SmoothMatrix = (Smooth * 2) * 2


class Bank(C.Structure):
    _fields_ = [('warp', SmoothMatrix), ('morph', SmoothMatrix)]


class Levels(C.Structure):
    _fields_ = [('depth', Smooth * 2), ('noise_scale', Smooth)]


class Wave(C.Structure):
    _fields_ = [('shape', C.c_uint * 2), ('warp', Matrix), ('morph', Matrix)]


def compare(binary, library):
    if platform.system() != 'Linux' or platform.machine() != 'x86_64':
        raise RuntimeError('Probe requires Linux x86_64')
    data = binary.read_bytes()
    if hashlib.sha256(data).hexdigest() != SHA256:
        raise ValueError('Reference hash mismatch')
    image = mmap.mmap(-1, len(data), prot=7)
    image.write(data)
    base = C.addressof(C.c_char.from_buffer(image))
    # Model getters return supplied settled values. Native selection, inversion,
    # scaling, all eight recurrences and oscillator/cache writes stay intact.
    for getter in (0x60f750, 0x60aa30):
        image[getter:getter + 5] = bytes.fromhex('f30f1007c3')
    # Save the ABI's callee-saved registers and provide aligned stack scratch.
    prologue = bytes.fromhex('555341544155415641574881ec28020000488dac24200200004889fb')
    epilogue = bytes.fromhex('4881c428020000415f415e415d415c5b5dc3')
    image[0x5d7d90:0x5d7d90 + len(epilogue)] = epilogue
    wrapper = mmap.mmap(-1, 4096, prot=7)
    code = prologue + b'\x48\xb8' + struct.pack('<Q', base + 0x5d7782) + b'\xff\xe0'
    wrapper[:len(code)] = code
    native = C.CFUNCTYPE(None, C.c_void_p)(C.addressof(C.c_char.from_buffer(wrapper)))
    lib = C.CDLL(str(library.resolve()))
    lib.retro_wobble_shape_smooth_prepare.argtypes = [C.POINTER(Bank), C.c_float]
    lib.retro_wobble_shape_smooth_reset.argtypes = [C.POINTER(Bank)]
    lib.retro_wobble_shape_smooth_tick.argtypes = [C.POINTER(Bank), C.POINTER(Pair), C.POINTER(Pair), C.c_float, C.POINTER(Wave)]
    lib.retro_wobble_shape_smooth_tick.restype = C.c_int
    lib.retro_wobble_level_smooth_prepare.argtypes = [C.POINTER(Levels), C.c_float]
    lib.retro_wobble_level_smooth_reset.argtypes = [C.POINTER(Levels)]
    lib.retro_wobble_level_smooth_tick.argtypes = [C.POINTER(Levels), C.POINTER(C.c_float), C.POINTER(C.c_float)]
    level_offsets = (0x15b8, 0x15cc, 0x15f4)
    level_inputs = (0x190, 0x278, 0x7e0)
    offsets = {'warp': ((0x1630, 0x1644), (0x1680, 0x1694)),
               'morph': ((0x1658, 0x166c), (0x16a8, 0x16bc))}
    inputs = {'warp': ((0x8c0, 0x9a8), (0xc60, 0xd48)),
              'morph': ((0xa90, 0xb78), (0xe30, 0xf18))}
    outputs = {'warp': ((0x14c8, 0x1528), (0x14f8, 0x1558)),
               'morph': ((0x14b0, 0x1510), (0x14e0, 0x1540))}
    rng = random.Random(88031)
    ticks = 0
    rates = (32000, 44100, 48000, 88200, 96000, 176400, 192000)
    for rate in rates:
        state = C.create_string_buffer(0x1b10)
        bank = Bank()
        levels = Levels()
        lib.retro_wobble_level_smooth_prepare(C.byref(levels), rate)
        lib.retro_wobble_level_smooth_reset(C.byref(levels))
        level_states = [levels.depth[0], levels.depth[1], levels.noise_scale]
        for offset, history in zip(level_offsets, level_states):
            C.memmove(C.addressof(state) + offset, C.byref(history), C.sizeof(Smooth))
        wave = Wave()
        wave.shape[:] = (3, 7)
        lib.retro_wobble_shape_smooth_prepare(C.byref(bank), rate)
        lib.retro_wobble_shape_smooth_reset(C.byref(bank))
        for name in offsets:
            for c in range(2):
                for l in range(2):
                    C.memmove(C.addressof(state) + offsets[name][c][l], C.byref(getattr(bank, name)[c][l]), C.sizeof(Smooth))
        values = {}
        for i in range(2048):
            if i % 127 == 0:
                lib.retro_wobble_shape_smooth_reset(C.byref(bank))
                lib.retro_wobble_level_smooth_reset(C.byref(levels))
                for offset in level_offsets:
                    state[offset + 16] = b'\x01'
                for name in offsets:
                    for row in offsets[name]:
                        for offset in row:
                            state[offset + 16] = b'\x01'
            for name in inputs:
                if i % 5 != 1:
                    values[name] = Matrix(*(Pair(*(rng.random() for _ in range(2))) for _ in range(2)))
                if i % 64 in (0, 32):
                    endpoint = 0 if i % 64 == 0 else 1
                    values[name] = Matrix(Pair(endpoint, endpoint), Pair(endpoint, endpoint))
                for c in range(2):
                    for l in range(2):
                        struct.pack_into('<f', state, inputs[name][c][l], values[name][c][l])
            stereo = (0, .499, .5, 1)[i % 4]
            struct.pack_into('<f', state, 0x1000, stereo)
            level_targets = (C.c_float * 3)(*(rng.random() for _ in range(3)))
            for offset, value in zip(level_inputs, level_targets):
                struct.pack_into('<f', state, offset, value)
            native(state)
            level_output = (C.c_float * 3)()
            assert lib.retro_wobble_level_smooth_tick(C.byref(levels), level_targets, level_output)
            for offset, history in zip(level_offsets, level_states):
                assert bytes(history)[:17] == state.raw[offset:offset + 17], (rate, i, offset, 'level state')
            assert lib.retro_wobble_shape_smooth_tick(C.byref(bank), values['warp'], values['morph'], stereo, C.byref(wave))
            for name in offsets:
                for c in range(2):
                    for l in range(2):
                        assert bytes(getattr(bank, name)[c][l])[:17] == state.raw[offsets[name][c][l]:offsets[name][c][l] + 17], (rate, i, name, c, l, 'state')
                        assert struct.pack('<f', getattr(wave, name)[c][l]) == state.raw[outputs[name][c][l]:outputs[name][c][l] + 4], (rate, i, name, c, l, 'output')
            assert tuple(wave.shape) == (3, 7)
            ticks += 1
    wrapper.close()
    image.close()
    return dict(binary_sha256=SHA256, sample_rates=list(rates), ticks=ticks,
                control_values=ticks * 8, level_history_values=ticks * 3, bitwise_state_and_output_equal=True,
                limits='Original shape/depth/noise-scale control instruction region with synthetic settled getters and ABI. Excludes model notifications, Flux generators, scheduler cadence, upstream depth curves, rate mapping, delay and host lifecycle.')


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
