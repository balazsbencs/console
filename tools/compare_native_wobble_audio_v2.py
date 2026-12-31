#!/usr/bin/env python3
"""Compare whole-kernel v2 synced Wobble with synthetic settled state."""
import ctypes as C
import math
import struct
import argparse
import json
from pathlib import Path
from compare_native_digital_preamp import SHA256
from native_wobble_v2_probe import NativeWobbleV2


class Params(C.Structure):
    _fields_ = [(name, C.c_float) for name in ('wow_depth', 'flutter_depth', 'wow_rate',
        'flutter_rate', 'stereo_phase', 'mix', 'lfo_noise', 'noise_scale', 'enable')]


class Transport(C.Structure):
    _fields_ = [('layers', C.c_uint), ('note_period', C.c_float * 2),
                ('latency_samples', C.c_float), ('position', C.c_double), ('numerator', C.c_double)]


class Wave(C.Structure):
    _fields_ = [('shape', C.c_uint * 2), ('warp', (C.c_float * 2) * 2),
                ('morph', (C.c_float * 2) * 2)]


def compare(binary, library):
    lib = C.CDLL(str(Path(library).resolve()))
    lib.retro_wobble_create.restype = C.c_void_p
    lib.retro_wobble_set.argtypes = [C.c_void_p, C.POINTER(Params)]
    lib.retro_wobble_prepare.argtypes = [C.c_void_p, C.c_float]
    lib.retro_wobble_set_transport.argtypes = [C.c_void_p, C.POINTER(Transport)]
    lib.retro_wobble_set_waveform.argtypes = [C.c_void_p, C.POINTER(Wave)]
    lib.retro_wobble_process.argtypes = [C.c_void_p] + [C.POINTER(C.c_float)] * 4 + [C.c_size_t]
    lib.retro_wobble_destroy.argtypes = [C.c_void_p]
    cases = samples = 0
    for fs in (32000, 44100, 48000, 88200, 96000, 176400, 192000):
        for shape in range(12):
            native = NativeWobbleV2(binary, fs)
            native.align_initial_state()
            core = lib.retro_wobble_create()
            initial_mix = (0, .25, .5, .75, 1)[shape % 5]
            params = Params(.5, .5, .2, .294, 0, initial_mix, 0, 0, 1)
            assert lib.retro_wobble_set(core, C.byref(params))
            native.f32(0x818, initial_mix)
            assert lib.retro_wobble_prepare(core, fs)
            period = (.25, .03125)
            latency = (0, 127, 1024)[shape % 3]
            numerator = (.25, .5, .75)[shape % 3]
            transport = Transport(3, (C.c_float * 2)(*period), latency, -.25, numerator)
            assert lib.retro_wobble_set_transport(core, C.byref(transport))
            warp, morph = (.25, .5, .75)[shape % 3], (0, .5, 1)[shape % 3]
            wave = Wave()
            wave.shape[:] = (shape, (shape + 3) % 12)
            for c in range(2):
                wave.warp[c][:] = (warp, 1 - warp) if c == 0 else (1 - warp, warp)
                wave.morph[c][:] = (morph, 1 - morph) if c == 0 else (1 - morph, morph)
            assert lib.retro_wobble_set_waveform(core, C.byref(wave))
            for offset, value in ((0x850, wave.shape[0]), (0x888, wave.shape[1]),
                                  (0x8c0, 1 - warp), (0x9a8, warp),
                                  (0xa90, morph), (0xb78, 1 - morph), (0x12f0, latency),
                                  (0x1000, 1), (0xc60, 1 - wave.warp[1][0]), (0xd48, 1 - wave.warp[1][1]),
                                  (0xe30, wave.morph[1][0]), (0xf18, wave.morph[1][1])):
                native.f32(offset, value)
            # One long render per rate crosses the full half-second depth
            # fade, including at 192 kHz; other shapes stress transitions.
            for block in range(1600 if shape == 0 else 32):
                if block in (8, 16, 24):
                    wave.shape[0] = (shape + block // 8) % 12
                    wave.shape[1] = (shape + 3 + block // 8) % 12
                    for c in range(2):
                        wave.warp[c][:] = ((.75, .25) if block == 8 else (.25, .75)) if c == 0 else (.5, .5)
                        wave.morph[c][:] = ((1, 0) if block == 16 else (0, 1)) if c == 0 else (.5, 0)
                    assert lib.retro_wobble_set_waveform(core, C.byref(wave))
                    for offset, value in ((0x850, wave.shape[0]), (0x888, wave.shape[1]),
                                          (0x8c0, 1 - wave.warp[0][0]), (0x9a8, 1 - wave.warp[0][1]),
                                          (0xa90, wave.morph[0][0]), (0xb78, wave.morph[0][1]),
                                          (0xc60, 1 - wave.warp[1][0]), (0xd48, 1 - wave.warp[1][1]),
                                          (0xe30, wave.morph[1][0]), (0xf18, wave.morph[1][1])):
                        native.f32(offset, value)
                    params.mix = (.625, .125, initial_mix)[(block // 8) - 1]
                    params.wow_depth, params.flutter_depth = ((.25, .75), (.75, .25), (.5, .5))[(block // 8) - 1]
                    assert lib.retro_wobble_set(core, C.byref(params))
                    native.f32(0x818, params.mix)
                    # Physical getters are supplied explicitly. Both depth
                    # curves are linear, with recovered maxima .8 and .2.
                    lib.retro_scale_fit3.argtypes = [C.c_float] * 4
                    lib.retro_scale_fit3.restype = C.c_float
                    native.f32(0x190, lib.retro_scale_fit3(params.wow_depth, 0, .8, .4))
                    native.f32(0x278, lib.retro_scale_fit3(params.flutter_depth, 0, .2, .1))
                params.lfo_noise = .5 * math.sin(block * .37)
                params.noise_scale = .5 if block < 16 else .25
                assert lib.retro_wobble_set(core, C.byref(params))
                native.f32(0x7a8, params.lfo_noise)
                native.f32(0x7e0, params.noise_scale)
                left = [math.sin((block * 64 + i) * .1) for i in range(64)]
                right = [math.cos((block * 64 + i) * .07) * .4 for i in range(64)]
                position = -.25 + block * 64 * (numerator * C.c_float(1 / fs).value)
                expected = native.process(left, right, position, numerator)
                inputs = [(C.c_float * 64)(*x) for x in (left, right)]
                outputs = [(C.c_float * 64)() for _ in range(2)]
                lib.retro_wobble_process(core, *inputs, *outputs, 64)
                for c in range(2):
                    for i in range(64):
                        assert struct.pack('<f', outputs[c][i]) == struct.pack('<f', expected[c][i]), (fs, shape, block, c, i, outputs[c][i], expected[c][i])
                        samples += 1
            lib.retro_wobble_destroy(core)
            native.image.close()
            cases += 1
    return dict(binary_sha256=SHA256, cases=cases, compared_audio_samples=samples,
                bitwise_equal=True, max_absolute_error=0,
                limits='Complete native v2 kernel with synthetic settled getters, metadata and BarSync state; stereo, both layers synced, shape changes and independent left/right Warp/Morph changes with StereoFlux input selection enabled, five initial Mix values and three simultaneous waveform/Mix/Wow-depth/Flutter-depth transitions per case; changing supplied LFO-noise/noise-scale values and explicitly aligned initial fade, previous Mix and gain; long renders cross the complete depth fade at every rate. All rendered frames compared, including first 64; original startup initialization, Flux generators, constructor, full model lifecycle and original host do not run.')


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('binary', type=Path)
    parser.add_argument('library', type=Path)
    parser.add_argument('--output', type=Path)
    args = parser.parse_args()
    report = json.dumps(compare(args.binary, args.library), indent=2) + '\n'
    if args.output: args.output.write_text(report)
    print(report, end='')
