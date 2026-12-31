#!/usr/bin/env python3
"""Compare Codec size selection against original outer prepare instructions."""
import argparse
import ctypes as C
import json
import math
import mmap
from pathlib import Path
import struct

from compare_native_digital_preamp import SHA256
from native_codec_v2_probe import NativeCodecV2


def compare(binary, library):
    native = NativeCodecV2(binary)
    shim = mmap.mmap(-1, 4096, prot=mmap.PROT_READ | mmap.PROT_WRITE | mmap.PROT_EXEC)
    address = C.addressof(C.c_char.from_buffer(shim))
    # Preserve rbx/r14 and align the stack before entering the two original imports.
    prologue = bytes.fromhex('53 41 56 48 83 ec 08 48 89 fb 48 b8')
    prologue += struct.pack('<Q', native.base + 0x51e6b0) + bytes.fromhex('ff e0')
    shim[:len(prologue)] = prologue
    epilogue = bytes.fromhex('89 d0 48 83 c4 08 41 5e 5b c3')
    shim[64:64 + len(epilogue)] = epilogue
    jump = b'\x48\xb8' + struct.pack('<Q', address + 64) + b'\xff\xe0'
    native.image[0x51e6e2:0x51e6e2 + len(jump)] = jump
    original = C.CFUNCTYPE(C.c_uint, C.c_void_p)(address)
    lib = C.CDLL(str(library.resolve()))
    lib.rs_codec_v2_fft_size.argtypes = [C.c_float]
    lib.rs_codec_v2_fft_size.restype = C.c_uint
    state = C.create_string_buffer(0x2440)
    rates = {1000., 8000., 11025., 22050., 32000., 44100., 48000., 88200.,
             96000., 176400., 192000., 384000., 768000., 1536000.}
    for band in range(-5, 6):
        transition = 48000 * math.exp2(band + .5)
        bits, = struct.unpack('<I', struct.pack('<f', transition))
        rates.update(struct.unpack('<f', struct.pack('<I', bits + delta))[0]
                     for delta in range(-16, 17))
    rates = sorted(rate for rate in rates if 1000 <= rate <= 1536000)
    selected = {}
    for rate in rates:
        struct.pack_into('<f', state, 0xe8, rate)
        size = original(state)
        assert size == lib.rs_codec_v2_fft_size(rate), (rate, size)
        assert size == struct.unpack_from('<I', state, 0x243c)[0]
        selected[str(size)] = selected.get(str(size), 0) + 1
    native.image.close()
    shim.close()
    return dict(binary_sha256=SHA256, cases=len(rates), selected_sizes=selected,
                exact=True, scope='Original size-selection instructions 0x51e6b0–0x51e6e1 with system log2f/lroundf; includes neighboring float values around rate transitions. Allocation, preparation and full host excluded.')


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('binary', type=Path)
    parser.add_argument('library', type=Path)
    parser.add_argument('--output', type=Path)
    args = parser.parse_args()
    report = json.dumps(compare(args.binary, args.library), indent=2) + '\n'
    if args.output:
        args.output.write_text(report)
    print(report, end='')
