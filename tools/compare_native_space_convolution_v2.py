#!/usr/bin/env python3
"""Compare the C complete FIR with original three-tier Space convolution."""
import argparse
import ctypes as C
import json
import math
from pathlib import Path
import random
import struct

from compare_native_digital_preamp import SHA256
from native_codec_v2_probe import NativeCodecV2


def compare(binary, library):
    native = NativeCodecV2(binary)
    for fn in (native.libm.sinf, native.libm.cosf):
        fn.argtypes = [C.c_float]
        fn.restype = C.c_float

    @C.CFUNCTYPE(C.c_double, C.c_float)
    def sincos(x):
        return struct.unpack('<d', struct.pack('<2f', native.libm.sinf(x), native.libm.cosf(x)))[0]

    struct.pack_into('<Q', native.image, 0x17e7758, C.cast(sincos, C.c_void_p).value)
    pointer, unsigned = C.c_void_p, C.c_uint

    def entry(address, result, *args):
        return C.CFUNCTYPE(result, *args)(native.base + address)

    setup_partition = entry(0x12e7c60, None, pointer, unsigned, pointer)
    initialize = entry(0x4f8340, None, pointer)
    build = entry(0x12e8c80, None, pointer, pointer, unsigned, pointer)
    publish = entry(0x12e9500, None, pointer, pointer)
    process = entry(0x12ea3b0, None, pointer, pointer, pointer, pointer, unsigned, pointer)
    destroy = entry(0x4f6c80, None, C.POINTER(pointer), pointer)
    alloc = entry(0x12ccb60, pointer, C.c_size_t)
    free = entry(0x12ccb90, None, pointer)
    native.libc.calloc.argtypes = [C.c_size_t, C.c_size_t]
    native.libc.calloc.restype = pointer
    lib = C.CDLL(str(library.resolve()))
    pcm = C.POINTER(C.c_float)
    lib.rs_full_convolution_create.argtypes = [pcm, pcm, C.c_size_t]
    lib.rs_full_convolution_create.restype = pointer
    lib.rs_full_convolution_process.argtypes = [pointer, pcm, pcm, pcm, pcm, C.c_size_t]
    lib.rs_full_convolution_destroy.argtypes = [pointer]
    rng = random.Random(901)
    # Distinct float FFTs use different summation and partition lengths.
    tolerance = 2e-6
    cases = []
    for length in (32, 513, 22049, 22050, 263999, 264000):
        middle = 0 if length < 22050 else 512
        last = 256 if length < 22050 else 2048 if length < 264000 else 4096
        for signal in ('impulse', 'deterministic noise'):
            state = pointer(native.libc.calloc(1, 0x120))
            assert state.value
            data = (C.c_float * length)(*(rng.uniform(-1, 1) * .003 for _ in range(length)))
            data[0] = .125
            setup_partition(state, 64, None)
            if middle:
                setup_partition(state.value + 16, middle, None)
            setup_partition(state.value + 32, last, None)
            initialize(state)
            scratch = pointer.from_address(state.value + 0x110).value
            assert scratch
            plan, runtime = state.value + 0x30, state.value + 0x98
            build(plan, data, length, scratch)
            publish(plan, runtime)
            study = lib.rs_full_convolution_create(data, data, length)
            assert study
            line = alloc(64 * 4)
            assert line
            expected = (C.c_float * 64).from_address(line)
            actual = (C.c_float * 64)()
            unused = (C.c_float * 64)()
            source = (C.c_float * 64)()
            error = 0.
            peak = (0, 0.)
            total = ((length + 2048 + 63) // 64) * 64
            try:
                for at in range(0, total, 64):
                    for i in range(64):
                        if signal == 'impulse':
                            value = float(at + i == 0)
                        else:
                            value = rng.uniform(-.3, .3) if at + i < 2048 else 0.
                        source[i] = expected[i] = value
                    process(plan, runtime, line, line, 64, scratch)
                    lib.rs_full_convolution_process(study, source, source, actual, unused, 64)
                    for i, (a, b) in enumerate(zip(expected, actual)):
                        assert math.isfinite(a) and math.isfinite(b)
                        error = max(error, abs(a - b))
                        if abs(a) > peak[1]:
                            peak = (at + i, abs(a))
                assert error < tolerance, (length, signal, error)
                if signal == 'impulse':
                    assert peak[0] == 0 and abs(peak[1] - .125) < tolerance
                    assert abs(actual[-1]) < tolerance
                cases.append(dict(ir_frames=length, input=signal, compared_samples=total,
                                  max_abs_error=error, original_peak_at=peak[0]))
            finally:
                free(line)
                lib.rs_full_convolution_destroy(study)
                destroy(C.byref(state), None)
    native.image.close()
    return dict(binary_sha256=SHA256, cases=cases, max_abs_error=max(c['max_abs_error'] for c in cases),
                absolute_tolerance=tolerance, passed=True,
                scope='Original worker plan build/publish and convolution 0x12ea3b0 vs C complete FIR using identical prepared mono coefficients. Native 64-frame calls, exact timeline, no fitted gain. Space capture decode, load scheduling, swap, filters and full host excluded.')


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('binary', type=Path)
    parser.add_argument('library', type=Path)
    parser.add_argument('--output', type=Path)
    args = parser.parse_args()
    result = compare(args.binary, args.library)
    if args.output:
        args.output.write_text(json.dumps(result, indent=2) + '\n')
    print(f'{len(result["cases"])} cases, peak error {result["max_abs_error"]}')
