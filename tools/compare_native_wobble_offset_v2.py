#!/usr/bin/env python3
"""Compare original waveform-dependent sync offset search with C."""
import argparse
import ctypes as C
import hashlib
import json
import mmap
from pathlib import Path
import platform
import struct
from compare_native_digital_preamp import SHA256


def compare(binary, library):
    if platform.system() != 'Linux' or platform.machine() != 'x86_64':
        raise RuntimeError('Probe requires Linux x86_64')
    data = binary.read_bytes()
    if hashlib.sha256(data).hexdigest() != SHA256:
        raise ValueError('Reference hash mismatch')
    image = mmap.mmap(-1, len(data), prot=7)
    image.write(data)
    base = C.addressof(C.c_char.from_buffer(image))
    libm = C.CDLL('libm.so.6')
    struct.pack_into('<Q', image, 0x17e79d8, C.cast(libm.expf, C.c_void_p).value)
    native = C.CFUNCTYPE(C.c_float, C.c_void_p, C.c_float, C.c_float, C.c_float)(base + 0x5d9fb0)
    shapes = [0x483d60] + list(struct.unpack_from('<11Q', data, 0x180aec0))
    lib = C.CDLL(str(library.resolve()))
    port = lib.retro_wobble_sync_offset
    port.argtypes = [C.c_uint, C.c_float, C.c_float, C.c_float, C.POINTER(C.c_float)]
    count = 0
    for shape in range(12):
        for warp in (.01, .25, .5, .75, .99):
            for morph in (0, .25, .75, 1):
                for filter_ratio in (.016666667, .1, .2, 1, 4, 6, 10, 20, 1365.333333):
                    expected = native(base + shapes[shape], warp, morph, filter_ratio)
                    actual = C.c_float()
                    assert port(shape, warp, morph, filter_ratio, C.byref(actual))
                    assert struct.pack('<f', expected) == struct.pack('<f', actual.value), (shape, warp, morph, filter_ratio, expected, actual.value)
                    count += 1
    # Isolate native latency conversion and correction, supplying BarSync's
    # position/numerator and sample duration directly.
    image[0x60f750:0x60f755] = bytes.fromhex('f30f1007c3')
    epilogue = bytes.fromhex('4881c4280100005b5dc3')
    image[0x5d8179:0x5d8179 + len(epilogue)] = epilogue
    bridge = bytes.fromhex('f20f1083001b0000') + b'\x48\xb8' + struct.pack('<Q', base + 0x5d8159) + b'\xff\xe0'
    image[0x5d8081:0x5d8081 + len(bridge)] = bridge
    wrapper = mmap.mmap(-1, 4096, prot=7)
    code = bytes.fromhex('55534881ec28010000488dac24200100004889fb0f57c0f30f1185f0feffff')
    code += b'\x48\xb8' + struct.pack('<Q', base + 0x5d8045) + b'\xff\xe0'
    wrapper[:len(code)] = code
    latency_native = C.CFUNCTYPE(C.c_double, C.c_void_p)(C.addressof(C.c_char.from_buffer(wrapper)))
    latency_port = lib.retro_wobble_sync_correct_position
    latency_port.argtypes = [C.c_double, C.c_double, C.c_float, C.c_float, C.POINTER(C.c_double)]
    state = C.create_string_buffer(0x1b10)
    latency_cases = 0
    for fs in (32000, 44100, 48000, 88200, 96000, 176400, 192000):
        for position in (-1000, -.5, 0, .5, 1000):
            for numerator in (.25, .5, 1, 2):
                for latency in (0, 1, 64, 1024, 4410):
                    struct.pack_into('<f', state, 0x13e8, 1 / fs)
                    struct.pack_into('<f', state, 0x12f0, latency)
                    struct.pack_into('<d', state, 0x1488, numerator)
                    struct.pack_into('<d', state, 0x1b00, position)
                    expected = latency_native(state)
                    actual = C.c_double()
                    assert latency_port(position, numerator, 1 / fs, latency, C.byref(actual))
                    assert struct.pack('<d', expected) == struct.pack('<d', actual.value)
                    latency_cases += 1
    wrapper.close()
    image.close()
    return dict(binary_sha256=SHA256, cases=count, latency_cases=latency_cases, bitwise_equal=True,
                limits='Original complete waveform-offset function with original waveform callbacks and Linux expf; plus isolated native latency correction; excludes cache invalidation, oscillator integration and audio.')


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
