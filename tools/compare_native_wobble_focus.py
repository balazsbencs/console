#!/usr/bin/env python3
"""Compare Wobble's resource-declared Focus chain with native hp6/lp6 leaves."""
import argparse
import ctypes as C
import hashlib
import json
import math
import mmap
from pathlib import Path
import platform
import struct
from compare_native_digital_preamp import SHA256


class Leaf(C.Structure):
    _fields_ = [('target', C.c_float), ('current', C.c_float), ('history', C.c_float), ('bypass', C.c_int)]


class Focus(C.Structure):
    _fields_ = [('rate', C.c_float), ('slew_feed', C.c_float), ('low_hz', C.c_float), ('high_hz', C.c_float),
                ('leaf', (Leaf * 4) * 2)]


class NativeFocus:
    """Original leaves in an already hash-checked mapped native image."""
    def __init__(self, base, fs):
        self.set_fn = C.CFUNCTYPE(None, C.c_void_p, C.c_int, C.c_float)(base + 0x4aae90)
        self.prepare_fn = C.CFUNCTYPE(None, C.c_void_p, C.c_int, C.c_float)(base + 0x4ab080)
        self.reset_fn = C.CFUNCTYPE(None, C.c_void_p)(base + 0x4ab180)
        self.process_fn = C.CFUNCTYPE(None, C.c_void_p, C.c_int, C.c_int,
            C.POINTER(C.c_bool), C.c_void_p, C.c_void_p)(base + 0x4ab1a0)
        self.leaves = [[C.create_string_buffer(0x28) for _ in range(4)] for _ in range(2)]
        for row in self.leaves:
            for i, leaf in enumerate(row):
                struct.pack_into('<if', leaf, 8, int(i < 2), fs)
                self.set_fn(leaf, 0, 20 if i < 2 else 20000)
                self.prepare_fn(leaf, 64, fs)

    def set(self, low, high):
        for row in self.leaves:
            for i, leaf in enumerate(row): self.set_fn(leaf, 0, low if i < 2 else high)

    def process(self, left, right, active):
        original = [[C.c_float(value).value if active else 0 for value in row] for row in (left, right)]
        band = [(C.c_float * 64)(*row) for row in original]
        silent = not active
        for i in range(4):
            flags = [C.c_bool(silent), C.c_bool(silent)]
            for c in range(2): self.process_fn(self.leaves[c][i], 64, 0, C.byref(flags[c]), band[c], band[c])
            if not flags[0].value and flags[1].value:
                for j in range(64): band[1][j] = 0
            silent = flags[0].value and flags[1].value
        remainder = [[C.c_float(original[c][i] - band[c][i]).value for i in range(64)] for c in range(2)]
        return band, remainder, not silent


def compare(binary, library):
    if platform.system() != 'Linux' or platform.machine() != 'x86_64':
        raise RuntimeError('Probe requires Linux x86_64')
    data = binary.read_bytes()
    if hashlib.sha256(data).hexdigest() != SHA256:
        raise ValueError('Reference hash mismatch')
    image = mmap.mmap(-1, len(data), prot=7); image.write(data)
    base = C.addressof(C.c_char.from_buffer(image))
    libm = C.CDLL('libm.so.6')
    stub = 0x14e3f88; slot = stub + 6 + struct.unpack_from('<i', data, stub + 2)[0]
    struct.pack_into('<Q', image, slot, C.cast(libm.expf, C.c_void_p).value)
    native_set = C.CFUNCTYPE(None, C.c_void_p, C.c_int, C.c_float)(base + 0x4aae90)
    native_prepare = C.CFUNCTYPE(None, C.c_void_p, C.c_int, C.c_float)(base + 0x4ab080)
    native_reset = C.CFUNCTYPE(None, C.c_void_p)(base + 0x4ab180)
    native_process = C.CFUNCTYPE(None, C.c_void_p, C.c_int, C.c_int,
        C.POINTER(C.c_bool), C.c_void_p, C.c_void_p)(base + 0x4ab1a0)
    lib = C.CDLL(str(library.resolve()))
    lib.retro_wobble_focus_prepare.argtypes = [C.POINTER(Focus), C.c_float]
    lib.retro_wobble_focus_set.argtypes = [C.POINTER(Focus), C.c_float, C.c_float]
    lib.retro_wobble_focus_reset.argtypes = [C.POINTER(Focus)]
    lib.retro_wobble_focus_process.argtypes = [C.POINTER(Focus)] + [C.POINTER(C.c_float)] * 4 + [C.c_int]
    rates = (32000, 44100, 48000, 88200, 96000, 176400, 192000)
    ticks = samples = resets = 0
    for fs in rates:
        port = Focus(); assert lib.retro_wobble_focus_prepare(C.byref(port), fs)
        leaves = [[C.create_string_buffer(0x28) for _ in range(4)] for _ in range(2)]
        for c in range(2):
            for i, leaf in enumerate(leaves[c]):
                struct.pack_into('<if', leaf, 8, int(i < 2), fs)
                native_set(leaf, 0, 20 if i < 2 else 20000)
                native_prepare(leaf, 64, fs)
        for tick in range(2048):
            cutoffs = {32: (150, 8000), 64: (330, 3300), 96: (1000, 8000), 128: (20, 20000),
                1024: (3000, 3000), 1056: (20, 20000), 1152: (8000, 250), 1184: (20, 20000),
                1568: (500, 9000), 2016: (20, 20000)}
            if tick in cutoffs:
                low, high = cutoffs[tick]
                assert lib.retro_wobble_focus_set(C.byref(port), low, high)
                for c in range(2):
                    for i, leaf in enumerate(leaves[c]): native_set(leaf, 0, low if i < 2 else high)
            if tick in (1088, 1536):
                lib.retro_wobble_focus_reset(C.byref(port)); resets += 1
                for row in leaves:
                    for leaf in row: native_reset(leaf)
            active = not (448 <= tick < 960 or 1792 <= tick < 1900)
            original = [[C.c_float(math.sin((tick * 64 + i) * (.071 if c == 0 else .053)) * .4).value
                         if active and (c == 0 or tick % 5) else 0 for i in range(64)] for c in range(2)]
            expected = [(C.c_float * 64)(*row) for row in original]
            silent = not active
            for i in range(4):
                flags = [C.c_bool(silent), C.c_bool(silent)]
                for c in range(2): native_process(leaves[c][i], 64, 0, C.byref(flags[c]), expected[c], expected[c])
                if not flags[0].value and flags[1].value:
                    for j in range(64): expected[1][j] = 0
                silent = flags[0].value and flags[1].value
            band = [(C.c_float * 64)(*row) for row in original]
            remainder = [(C.c_float * 64)() for _ in range(2)]
            assert lib.retro_wobble_focus_process(C.byref(port), *band, *remainder, active) == int(not silent)
            for c in range(2):
                for j in range(64):
                    assert struct.pack('<f', band[c][j]) == struct.pack('<f', expected[c][j]), (fs, tick, c, j, band[c][j], expected[c][j])
                    assert struct.pack('<f', remainder[c][j]) == struct.pack('<f', original[c][j] - expected[c][j])
                    samples += 1
                for i, leaf in enumerate(leaves[c]):
                    for name, offset in (('target', 0x14), ('current', 0x1c), ('history', 0x20)):
                        assert struct.pack('<f', getattr(port.leaf[c][i], name)) == leaf.raw[offset:offset + 4], (fs, tick, c, i, name)
                    assert port.leaf[c][i].bypass == leaf.raw[0x24]
                    assert struct.pack('<f', port.slew_feed) == leaf.raw[0x18:0x1c]
            ticks += 1
    image.close()
    return dict(binary_sha256=SHA256, sample_rates=list(rates), ticks=ticks,
        compared_band_samples=samples, compared_remainder_samples=samples,
        soft_resets=resets, bitwise_equal=True,
        limits='Original hp6/lp6 setter, preparation, soft reset and process execute with synthetic leaf states. Four-stage topology and stereo silence combination follow shipped Lua and native chain disassembly. Covers coefficient slew, endpoint bypass, crossed bands, silent tails, activity return, single-channel input, all leaf histories and bypass flags. Full cPlugChain constructor/parser, cContainer pull graph, Wobbler composition and original host do not run.')


if __name__ == '__main__':
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument('binary', type=Path); p.add_argument('library', type=Path); p.add_argument('--output', type=Path)
    a = p.parse_args(); result = json.dumps(compare(a.binary, a.library), indent=2) + '\n'
    if a.output: a.output.write_text(result)
    print(result, end='')
