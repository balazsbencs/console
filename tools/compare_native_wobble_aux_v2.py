#!/usr/bin/env python3
"""Compare native v2 StereoPhase, Mix/activity and compensation instructions."""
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


class Aux(C.Structure):
    _fields_ = [('stereo', Smooth), ('mix', Smooth), ('activity', Smooth)]


def compare(binary, library):
    if platform.system() != 'Linux' or platform.machine() != 'x86_64':
        raise RuntimeError('Probe requires Linux x86_64')
    data = binary.read_bytes()
    if hashlib.sha256(data).hexdigest() != SHA256:
        raise ValueError('Reference hash mismatch')
    image = mmap.mmap(-1, len(data), prot=7)
    image.write(data)
    base = C.addressof(C.c_char.from_buffer(image))
    image[0x60aa30:0x60aa35] = bytes.fromhex('f30f1007c3')
    prologue = bytes.fromhex('555341544155415641574881ec28020000488dac24200200004889fb')
    epilogue = bytes.fromhex('4881c428020000415f415e415d415c5b5dc3')
    image[0x5d88d9:0x5d88d9 + len(epilogue)] = epilogue
    # Capture computed gain dB before exp10, then return. Native recurrence,
    # branch selection, activity scaling and gain operation order are intact.
    capture = bytes.fromhex('f30f118b001b0000') + epilogue
    image[0x5d9014:0x5d9014 + len(capture)] = capture
    wrappers = mmap.mmap(-1, 4096, prot=7)
    addr = C.addressof(C.c_char.from_buffer(wrappers))
    def entry(offset, start, setup=b''):
        code = prologue + setup + b'\x48\xb8' + struct.pack('<Q', base + start) + b'\xff\xe0'
        wrappers[offset:offset + len(code)] = code
        return C.CFUNCTYPE(None, C.c_void_p)(addr + offset)
    stereo_tick = entry(0, 0x5d8849)
    # Supply physical Wow and scaled Flutter depths in the original locals.
    setup = bytes.fromhex('f30f1083041b0000f30f114580f30f1083081b00000f2985b0feffff')
    setup += bytes.fromhex('0f57c00f298590feffff0f2985a0fefffff30f114590')
    mix_tick = entry(256, 0x5d8a97, setup)
    lib = C.CDLL(str(library.resolve()))
    lib.retro_wobble_aux_smooth_prepare.argtypes = [C.POINTER(Aux), C.c_float]
    lib.retro_wobble_aux_smooth_reset.argtypes = [C.POINTER(Aux)]
    lib.retro_wobble_aux_smooth_tick.argtypes = [C.POINTER(Aux)] + [C.c_float] * 5 + [C.POINTER(C.c_float)]
    rng = random.Random(6811)
    ticks = 0
    for rate in (32000, 44100, 48000, 88200, 96000, 176400, 192000):
        state = C.create_string_buffer(0x1b10)
        aux = Aux()
        lib.retro_wobble_aux_smooth_prepare(C.byref(aux), rate)
        lib.retro_wobble_aux_smooth_reset(C.byref(aux))
        histories = ((0x15e0, aux.stereo), (0x1608, aux.mix), (0x161c, aux.activity))
        for offset, history in histories:
            C.memmove(C.addressof(state) + offset, C.byref(history), C.sizeof(Smooth))
        for i in range(2048):
            if i % 127 == 0:
                lib.retro_wobble_aux_smooth_reset(C.byref(aux))
                for offset, _ in histories:
                    state[offset + 16] = b'\x01'
            stereo = C.c_float(rng.uniform(-.4, .4)).value
            mix = C.c_float((0, .499, .5, 1, rng.random())[i % 5]).value
            depth = C.c_float(0 if i % 8 < 4 else rng.random()).value
            depth2 = C.c_float(0 if i % 8 < 4 else rng.random()).value
            compensation = C.c_float((0, 3, 6, 12)[i % 4]).value
            for offset, value in ((0x770, stereo), (0x818, mix), (0x1b04, depth),
                                  (0x1b08, depth2 * 16384), (0x1acc, compensation)):
                struct.pack_into('<f', state, offset, value)
            stereo_tick(state)
            mix_tick(state)
            output = (C.c_float * 4)()
            assert lib.retro_wobble_aux_smooth_tick(C.byref(aux), stereo, mix, depth, depth2, compensation, output)
            for offset, history in histories:
                assert bytes(history)[:17] == state.raw[offset:offset + 17], (rate, i, hex(offset))
            assert struct.pack('<f', output[3]) == state.raw[0x1b00:0x1b04], (rate, i, 'gain db', output[3], struct.unpack_from('<f', state, 0x1b00)[0])
            ticks += 1
    wrappers.close()
    image.close()
    return dict(binary_sha256=SHA256, ticks=ticks, history_values=ticks * 3,
                gain_db_values=ticks, bitwise_equal=True,
                limits='Isolated stereo and Mix/activity native instructions with supplied model values and depth locals. Excludes exp10, rate mapping, phase reset integration, audio and host lifecycle.')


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
