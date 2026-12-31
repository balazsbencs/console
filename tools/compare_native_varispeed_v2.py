#!/usr/bin/env python3
"""Compare stereo Varispeed processing with the shipped x86-64 kernel."""

import argparse
import ctypes as C
import hashlib
import json
import math
from pathlib import Path
import struct
import subprocess
import tempfile

from compare_native_digital_preamp import SHA256
from native_image_v2 import map_image


class Varispeed(C.Structure):
    _fields_ = [
        ('history', C.c_void_p),
        *((name, C.c_size_t) for name in ('capacity', 'head', 'available')),
        *((name, C.c_float) for name in ('sample_rate', 'max_delay', 'delay', 'rate',
            'target_rate', 'rate_step', 'play_gain', 'mix', 'target_mix', 'fade', 'fade_step')),
        *((name, C.c_double) for name in ('beat', 'tempo', 'tempo_inc', 'last_grid')),
        ('remaining', C.c_uint),
        *((name, C.c_bool) for name in ('initial', 'initial_mix', 'fading', 'playing')),
    ]


def compare(binary, library, shim, scenarios):
    _, image, _ = map_image(binary)
    math_lib = C.CDLL('libm.so.6')
    libc = C.CDLL('libc.so.6')
    libc.free.argtypes = [C.c_void_p]
    libc.free.restype = None
    base = C.addressof(C.c_char.from_buffer(image))

    @C.CFUNCTYPE(None, C.c_void_p, C.c_size_t)
    def clear(pointer, size):
        C.memset(pointer, 0, size)

    for stub, symbol in ((0x14e3d24, clear), (0x14e4366, math_lib.log2f),
                         (0x14e3f82, math_lib.exp2f), (0x14e3da8, shim.varispeed_sincos)):
        slot = stub + 6 + struct.unpack_from('<i', image, stub + 2)[0]
        struct.pack_into('<Q', image, slot, C.cast(symbol, C.c_void_p).value)
    native_process = C.CFUNCTYPE(None, C.c_void_p, C.c_void_p)(base + 0x5af6d0)
    port = C.CDLL(str(library.resolve()))
    port.rs_varispeed_prepare.argtypes = (C.POINTER(Varispeed), C.c_float)
    port.rs_varispeed_prepare.restype = C.c_bool
    fp = C.POINTER(C.c_float)
    port.rs_varispeed_process.argtypes = (C.POINTER(Varispeed), C.c_uint, C.c_float,
                                         C.c_float, C.c_double, fp, fp, C.c_size_t)
    port.rs_varispeed_process.restype = None

    def scenario(rate, octave, bpm, period, start_beat, blocks, controls, changes=None):
        state = Varispeed()
        assert port.rs_varispeed_prepare(C.byref(state), rate)
        history = [(C.c_float * state.capacity)() for _ in range(2)]
        native = C.create_string_buffer(0xe40)
        model_values = [0, bpm, 0, start_beat, 0, 0]

        @C.CFUNCTYPE(C.c_float, C.c_void_p, C.c_int)
        def model_get(_, index):
            return model_values[index]

        vtable = (C.c_void_p * 8)()
        vtable[7] = C.cast(model_get, C.c_void_p).value
        model = C.c_void_p(C.addressof(vtable))

        def write(offset, fmt, *values):
            struct.pack_into('<' + fmt, native, offset, *values)

        def raw(offset, value):
            write(offset + 0xc8, 'f', value)
            write(offset + 0xe0, 'B', 1)

        def scaled(offset, value):
            write(offset + 0xcc, 'f', value)
            write(offset + 0xe1, 'B', 1)

        initial_octave, initial_magnitude, _ = controls(octave, 0)
        initial_steps = min(initial_octave, int((initial_octave + 1) * initial_magnitude))
        write(0xe8, 'f', rate)
        write(0x14c, 'i', 2)
        write(0xd58, 'Q', C.addressof(model))
        write(0xd68, '5i', 1, 0, 3, 5, 4)
        write(0xd80, 'd', 1 / rate)
        # Force the first transport read to establish the supplied anchor.
        write(0xd90, 'd', -1)
        for channel, samples in enumerate(history):
            write(0xdc0 + 16 * channel, 'QII', C.addressof(samples), state.capacity - 1, 0)
        write(0xde0, 'f', .016384)
        write(0xde8, 'ff', 1, 16384 / (.02 * rate))
        write(0xdf0, 'B', 1)
        write(0xdf4, 'f', rate * 8)
        write(0xdfc, 'ffff', 2 ** -initial_steps, 2 ** -initial_steps, 1, 1)
        write(0xe20, 'B', 1)
        write(0xd28, 'Q', 1)
        write(0xd4c, 'B', 1)
        raw(0x158, 1)
        raw(0x7b0, period)
        for offset, value in ((0x410, 1), (0x4f8, .4), (0x5e0, .4), (0x6c8, bool(bpm)), (0x898, .002)):
            scaled(offset, value)
        state.playing = bool(bpm)
        state.tempo = bpm
        state.beat = start_beat
        batch = C.create_string_buffer(0x20)
        native_audio = [(C.c_float * 64)() for _ in range(2)]
        candidate_audio = [(C.c_float * 64)() for _ in range(2)]
        pointers = (C.c_void_p * 2)(*[C.addressof(ch) for ch in native_audio])
        struct.pack_into('<Qi', batch, 8, C.addressof(pointers), 2)
        try:
            for block in range(blocks):
                speed, magnitude, mix = controls(octave, block)
                frame = block * 64
                if changes and block in changes:
                    beat, bpm = changes[block]
                    model_values[1] = bpm
                    model_values[3] = beat
                    model_values[4] = frame / 16777216
                    scaled(0x6c8, bool(bpm))
                    state.beat, state.tempo, state.playing = beat, bpm, bool(bpm)
                    state.last_grid = -math.inf
                raw(0x240, 2 ** -speed)
                scaled(0x328, magnitude)
                scaled(0x980, mix)
                for i in range(64):
                    native_audio[0][i] = candidate_audio[0][i] = .8 * math.sin(.075 * (frame + i))
                    native_audio[1][i] = candidate_audio[1][i] = .6 * math.cos(.103 * (frame + i))
                struct.pack_into('<fi', batch, 0x18, 1, frame)
                native_process(native, batch)
                for offset, count in ((0, 1), (1, 17), (18, 46)):
                    port.rs_varispeed_process(C.byref(state), speed, magnitude, mix, 4 * period,
                        *(C.cast(C.byref(ch, 4 * offset), fp) for ch in candidate_audio), count)
                for channel, (expected, actual) in enumerate(zip(native_audio, candidate_audio)):
                    if bytes(expected) != bytes(actual):
                        index = next(i for i in range(64) if bytes(expected)[i*4:i*4+4] != bytes(actual)[i*4:i*4+4])
                        raise AssertionError((rate, octave, bpm, period, start_beat, frame + index,
                                              channel, expected[index], actual[index], state.delay,
                                              struct.unpack_from('<f', native, 0xdf8)[0]))
        finally:
            libc.free(state.history)
        return blocks * 128

    return sum(scenario(*case) for case in scenarios)


def transitions(octave, block):
    speed = octave if block < 90 else octave % 3 + 1 if block < 130 else 0
    return speed, 1, 1 if block < 90 else .4


def magnitude_changes(octave, block):
    magnitude = (1, .74, .49, .24, 0, .75, .5, .25, 1)[min(8, block // 80)]
    return octave, magnitude, 1 if block < 240 else .5


def constant(octave, _):
    return octave, 1, 1


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('binary', type=Path)
    parser.add_argument('library', type=Path)
    parser.add_argument('--output', type=Path)
    args = parser.parse_args()
    rates = (32000, 44100, 48000, 88200, 96000, 176400, 192000)
    groups = {
        'speed_mix_off': [(rate, speed, 0, .5, 0, 460, transitions)
                           for rate in rates for speed in (1, 2, 3)],
        'magnitude_thresholds': [(rate, speed, 0, .5, 0, 720, magnitude_changes)
                                 for rate in rates for speed in (1, 2, 3)],
        'sixteenth_note': [(rate, speed, 120, .0625, 0, 720, constant)
                           for rate in rates for speed in (1, 2, 3)],
        'fractional_timing': [(rate, 3, 137.25, .0625, -.1328125, 720, constant)
                              for rate in rates],
        'clock_reanchors': [(48000, 2, 120, .0625, 0, 770, constant,
                             {151: (2.625, 120), 277: (-.875, 180), 475: (.375, 0), 618: (.875, 80)})],
        'unsynced_delay_limit': [(32000, 3, 0, .5, 0, 5600,
                                  lambda speed, block: (speed if block < 4800 else 0, 1, 1))],
        'all_resync_options': [(48000, 2, 160, 2 ** exponent, 1.375, 2600, constant)
                               for exponent in range(-4, 2)],
    }
    result = dict(binary_sha256=SHA256,
                  library_sha256=hashlib.sha256(args.library.read_bytes()).hexdigest(),
                  scope='Shipped 0x5af6d0 audio and 0x4bff50 clock with supplied model, history, and imports',
                  runs={})
    with tempfile.TemporaryDirectory() as temp:
        source = Path(temp) / 'sincos.c'
        source.write_text('#include <math.h>\nstruct pair { float sine, cosine; };\n'
                          'struct pair varispeed_sincos(float angle) {\n'
                          '    return (struct pair){sinf(angle), cosf(angle)};\n}\n')
        library = source.with_suffix('.so')
        subprocess.run(['cc', '-shared', '-fPIC', str(source), '-lm', '-o', str(library)], check=True)
        shim = C.CDLL(str(library))
        for name, cases in groups.items():
            samples = compare(args.binary, args.library, shim, cases)
            result['runs'][name] = dict(cases=len(cases), channel_samples=samples, bitwise_equal=True)
    print(json.dumps(result, indent=2))
    if args.output:
        args.output.write_text(json.dumps(result, indent=2) + '\n')


if __name__ == '__main__':
    main()
