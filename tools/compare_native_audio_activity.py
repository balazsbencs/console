#!/usr/bin/env python3
"""Execute original cAudioInBlock activity scan with synthetic connected links."""
import argparse
import ctypes as C
import hashlib
import json
import math
import mmap
from pathlib import Path
import platform
import random
import struct
from compare_native_digital_preamp import SHA256


def compare(binary, library):
    if platform.system() != 'Linux' or platform.machine() != 'x86_64':
        raise RuntimeError('Probe requires Linux x86_64')
    data = binary.read_bytes()
    if hashlib.sha256(data).hexdigest() != SHA256:
        raise ValueError('Reference hash mismatch')
    image = mmap.mmap(-1, len(data), prot=7); image.write(data)
    base = C.addressof(C.c_char.from_buffer(image))
    run = C.CFUNCTYPE(None, C.c_void_p, C.c_int, C.c_int)(base + 0x4b6670)
    port = C.CDLL(str(library.resolve())).rs_audio_activity64
    port.argtypes = [C.POINTER(C.c_float)] * 2; port.restype = C.c_uint32
    state, context = C.create_string_buffer(0x140), C.create_string_buffer(32)
    links = [C.create_string_buffer(32) for _ in range(3)]
    for link in links: link[0x1c] = b'\x01'  # already processed: exclude downstream dispatch
    channel_links = (C.c_void_p * 2)(*[C.addressof(x) for x in links[:2]])
    bitmap = C.c_uint64()
    struct.pack_into('<Q', state, 0xf0, C.addressof(context))
    struct.pack_into('<Q', state, 0xf8, C.addressof(links[2]))
    struct.pack_into('<Q', state, 0x100, C.addressof(channel_links))
    struct.pack_into('<Q', state, 0x118, C.addressof(bitmap))
    struct.pack_into('<i', context, 16, 2)
    cases = 0
    def check(left, right):
        nonlocal cases
        arrays = [(C.c_float * 64)(*x) for x in (left, right)]
        pointers = (C.c_void_p * 2)(*[C.addressof(x) for x in arrays])
        struct.pack_into('<Q', context, 8, C.addressof(pointers))
        bitmap.value = 3  # original clears inactive bits
        run(state, 0, 0)
        expected = bitmap.value & 3
        assert port(*arrays) == expected, (cases, expected)
        assert struct.unpack_from('<f', context, 24)[0] == bool(expected)
        cases += 1
    threshold = struct.unpack_from('<f', data, 0x1512638)[0]
    special = (0, -0.0, threshold, -threshold, threshold * 1.01, -threshold * 1.01,
               threshold * .99, -threshold * .99, 1, -1, math.inf, -math.inf, math.nan)
    for c in range(2):
        for i in range(64):
            for value in special:
                rows = [[0] * 64 for _ in range(2)]; rows[c][i] = value
                check(*rows)
    rng = random.Random(20261214)
    for _ in range(4096):
        rows = [[rng.choice(special) if rng.random() < .05 else 0 for _ in range(64)] for _ in range(2)]
        check(*rows)
    image.close()
    return dict(binary_sha256=SHA256, cases=cases, bitwise_equal=True,
                process='0x4b6670', threshold=threshold, stride_frames=4, frames=64,
                limits='Original input activity scan and per-channel bitmap, synthetic context and pre-marked links. Downstream dispatch, engine buffering, filter activity propagation and host lifecycle excluded.')


if __name__ == '__main__':
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument('binary', type=Path); p.add_argument('library', type=Path); p.add_argument('--output', type=Path)
    args = p.parse_args(); report = json.dumps(compare(args.binary, args.library), indent=2) + '\n'
    if args.output: args.output.write_text(report)
    print(report, end='')
