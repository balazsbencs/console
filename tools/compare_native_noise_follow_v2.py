#!/usr/bin/env python3
"""Original stereo Noise Follow envelope slice versus C, using supplied physical defaults.

The original numeric control/filter/envelope instructions execute against
synthetic cached metadata, stereo input and scratch output. No texture playback
or complete original Noise process runs. Zero Follow with HostIsPlaying true
checks native state reset and the C adapter's explicit unity-output contract.
"""
import argparse
import ctypes as C
import json
import math
import mmap
from pathlib import Path
import random
import struct
from native_bitcolor_probe import ROOT


class Follow(C.Structure):
    _fields_ = [('rate', C.c_float), ('requested', C.c_float), ('coefficient', C.c_float*5),
                ('history', C.c_float*4), ('envelope', C.c_float), ('peak', C.c_float),
                ('attack', C.c_float), ('release', C.c_float), ('ceiling', C.c_float),
                ('detector_scale', C.c_float), ('offset', C.c_float), ('recenter', C.c_float),
                ('maximum', C.c_float), ('remaining', C.c_uint),
                ('playing', C.c_bool), ('bypass', C.c_bool)]


from native_noise_v2_probe import NativeNoiseFollowV2
from compare_native_digital_preamp import SHA256

def main():
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument('binary', type=Path)
    ap.add_argument('--library', type=Path, default=ROOT/'build-release/libretro_dsp.so')
    ap.add_argument('--report', type=Path, default=ROOT/'analysis/re/native-noise-follow-v2-comparison.json')
    args = ap.parse_args()
    if not args.library.is_file():
        ap.error(f'Library not found: {args.library}')
    if not args.report.parent.is_dir() or args.report.is_dir():
        ap.error(f'Invalid report path: {args.report}')
    lib = C.CDLL(str(args.library.resolve()))
    lib.rs_noise_follow_prepare.argtypes = [C.c_void_p, C.c_float]
    lib.rs_noise_follow_prepare.restype = C.c_bool
    lib.rs_noise_follow_set.argtypes = [C.c_void_p, C.c_float]
    lib.rs_noise_follow_set.restype = C.c_bool
    lib.rs_noise_follow_set_playing.argtypes = [C.c_void_p, C.c_bool]
    lib.rs_noise_follow_reset.argtypes = [C.c_void_p]
    lib.rs_noise_follow_process_v2.argtypes = [C.c_void_p, C.POINTER(C.c_float),
                                          C.POINTER(C.c_float), C.POINTER(C.c_float), C.c_size_t]
    native = NativeNoiseFollowV2(args.binary)
    rates = [1000, 22050, 44100, 44117, 48000, 48001, 96000, 192000, 1536000]
    follows = [0, .001, .004999, .005, .005001, .1, .49, .5, .51, .9, 1]
    changes = {3: 0, 7: .5, 17: 1, 31: .001, 47: .25, 79: .49,
               111: .51, 151: .9, 191: 0, 223: 1}
    counts = dict(scenarios=0, gain_samples=0, state_bytes=0)
    for rate in rates:
        for follow in follows:
            for dynamic in [False, True]:
                state = C.create_string_buffer(C.sizeof(Follow))
                current, playing = C.c_float(follow).value, True
                assert lib.rs_noise_follow_prepare(state, rate)
                assert lib.rs_noise_follow_set(state, current)
                lib.rs_noise_follow_set_playing(state, playing)
                native.prepare(rate, current, playing)
                rng = random.Random(rate)
                for block in range(256):
                    if dynamic and block in changes:
                        current = C.c_float(changes[block]).value
                        assert lib.rs_noise_follow_set(state, current)
                    if dynamic:
                        playing = (block//13)%2 == 0
                        lib.rs_noise_follow_set_playing(state, playing)
                    native.set(current, playing)
                    if block == 128:
                        lib.rs_noise_follow_reset(state)
                        native.prepare(rate, current, playing)
                    scale = [0., .00001, .01, .3, 1., 4., 100.][block%7]
                    left = [C.c_float(math.sin((block*64+i)*.071)*scale).value for i in range(64)]
                    right = [C.c_float(rng.uniform(-scale, scale)).value for i in range(64)]
                    if block%11 == 0:
                        right = [-value for value in left]
                    elif block%11 == 1:
                        left = right = [C.c_float(scale).value]*64
                    expected = native.process(left, right)
                    l, r, output = (C.c_float*64)(*left), (C.c_float*64)(*right), (C.c_float*64)()
                    offset = 0
                    for chunk in ([1, 7, 13, 3, 29, 11] if block%2 else [64]):
                        pointer = lambda array: C.cast(C.byref(array, offset*4), C.POINTER(C.c_float))
                        lib.rs_noise_follow_process_v2(state, pointer(l), pointer(r), pointer(output), chunk)
                        offset += chunk
                    for index, (x, y) in enumerate(zip(expected, output)):
                        assert math.isfinite(y) and struct.pack('<f', x) == struct.pack('<f', y), (
                            rate, follow, dynamic, block, index, x, y)
                    snapshot = Follow.from_buffer(state)
                    original = native.state.raw
                    for name, position in [('rate', 0xe8), ('requested', 0x338),
                                           ('envelope', 0x10d8), ('peak', 0x10dc)]:
                        assert struct.pack('<f', getattr(snapshot, name)) == original[position:position+4], (
                            'state', rate, follow, dynamic, block, name, getattr(snapshot, name),
                            struct.unpack_from('<f', original, position)[0])
                        counts['state_bytes'] += 4
                    assert bytes(snapshot.history) == original[0x10c8:0x10d8], (
                        'history', rate, follow, dynamic, block)
                    counts['state_bytes'] += 16
                    if native.filter_initialized:
                        assert bytes(snapshot.coefficient) == original[0x10ac:0x10c0], (
                            'coefficients', rate, follow, dynamic, block)
                        counts['state_bytes'] += 20
                    assert snapshot.playing == playing
                    assert snapshot.bypass == (current < C.c_float(.005).value and playing)
                    counts['gain_samples'] += 64
                counts['scenarios'] += 1
    report = dict(reference_sha256=SHA256, **counts, max_error=0, state_bit_exact=True, sample_rates=rates,
                  follows=follows, irregular_partitions=[1, 7, 13, 3, 29, 11],
                  scope='Original stereo Follow control/filter/envelope slice 559215 / 55967c..559f6a (returns before sample-player render)',
                  limitations=['Synthetic metadata caches, no constructor or complete Noise process',
                               'Follow below .005 with playing=true checks native bypass states and C unity contract',
                               'Stereo active input; settled resource defaults; shared Linux libm',
                               'Coefficient state compared after original first Setup; C prepares this cache eagerly'])
    args.report.write_text(json.dumps(report, indent=2)+'\n')
    print(json.dumps(report))


if __name__ == '__main__':
    main()
