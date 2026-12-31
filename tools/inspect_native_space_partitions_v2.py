#!/usr/bin/env python3
"""Observe which original Space partition sizes its worker configures."""
import argparse
import ctypes as C
import json
import mmap
from pathlib import Path
import struct

from compare_native_digital_preamp import SHA256
from native_image_v2 import map_image


def inspect(binary):
    raw, image, _ = map_image(binary)
    base = C.addressof(C.c_char.from_buffer(image))
    shim = mmap.mmap(-1, 4096, prot=mmap.PROT_READ | mmap.PROT_WRITE | mmap.PROT_EXEC)
    address = C.addressof(C.c_char.from_buffer(shim))

    def jump(target):
        return b'\x48\xb8' + struct.pack('<Q', target) + b'\xff\xe0'

    # Original worker frame points to the prepared length and channel plan.
    # Exit before allocating FFT/workspace data or publishing the plan.
    prologue = bytes.fromhex('554889e54157415641554154534881ec08230000')
    prologue += bytes.fromhex('89bd20deffff4889b540deffff')
    prologue += jump(base + 0x4f7eca)
    shim[:len(prologue)] = prologue
    epilogue = bytes.fromhex('4881c4082300005b415c415d415e415f5dc3')
    shim[128:128 + len(epilogue)] = epilogue
    image[0x4f7f8b:0x4f7f97] = jump(address + 128)
    image[0x12e7d20] = 0xc3  # plan disposal is outside the selection slice
    image[0x12ef320:0x12ef323] = bytes.fromhex('31c0c3')  # omit FFT object allocation
    libc = C.CDLL(None)
    libc.free.argtypes = [C.c_void_p]
    image[0x12ccb60:0x12ccb6c] = jump(C.cast(libc.malloc, C.c_void_p).value)
    bzero = 0x14e3d24
    slot = bzero + 6 + struct.unpack_from('<i', raw, bzero + 2)[0]
    struct.pack_into('<Q', image, slot, C.cast(libc.bzero, C.c_void_p).value)
    allocate = C.CFUNCTYPE(None, C.c_void_p, C.c_int)(base + 0x12e8cc0)

    records = C.create_string_buffer(0x120)
    channel_plans = (C.c_void_p * 1)(C.addressof(records))
    worker = C.CFUNCTYPE(None, C.c_uint, C.c_void_p)(address)
    cases = []
    for frames in (1, 63, 64, 256, 22048, 22049, 22050, 22051, 264000, 263999, 264001, 800000):
        C.memset(records, 0, C.sizeof(records))
        worker(frames, C.addressof(channel_plans))
        slots = [struct.unpack_from('<II', records, off) for off in (0, 16, 32)]
        selected = [(block, fft) for block, fft in slots if block]
        if frames < 22050:
            expected = [(64, 256), (256, 512)]
        else:
            tail = 2048 if frames < 264000 else 4096
            expected = [(64, 256), (512, 1024), (tail, 2 * tail)]
        assert selected == expected, (frames, selected, expected)
        # The outer initializer wires these three descriptors and spans into
        # its plan structure at 0x4f8340. Supply those exact fields without
        # requesting FFT setup, then execute the native allocation layout.
        plan = C.create_string_buffer(0x68)
        middle = slots[1][0]
        last = slots[2][0]
        spans = (middle or last, (last - middle) if middle else 0, max(0, frames - last))
        struct.pack_into('<3Q2I', plan, 0x48, *(C.addressof(records) + i * 16 for i in range(3)), *spans[:2])
        allocate(plan, frames)
        pointers = [struct.unpack_from('<Q', plan, offset)[0] for offset in (0, 0x18, 0x30)]
        counts = [struct.unpack_from('<I', plan, offset)[0] for offset in (8, 0x20, 0x38)]
        expected_counts = [spans[i] // (fft - block) + 1 if block else 0
                           for i, (block, fft) in enumerate(slots)]
        assert counts == expected_counts, (frames, counts, expected_counts)
        assert pointers[1] - pointers[0] == counts[0] * slots[0][1] * 4
        assert pointers[2] - pointers[1] == counts[1] * slots[1][1] * 4
        libc.free(pointers[0])
        cases.append(dict(prepared_frames=frames, block_lengths=[block for block, _ in selected],
                          fft_lengths=[fft for _, fft in selected], coefficient_spans=[n for n in spans if n],
                          allocated_partitions=[count for count in counts if count]))
    image.close()
    shim.close()
    return dict(binary_sha256=SHA256, cases=cases, passed=True,
                scope='Original worker instructions 0x4f7eca through 0x4f7f8a, descriptor initialization 0x12e7c60 and coefficient buffer layout 0x12e8cc0. Supplied prepared length and outer plan wiring; original FFT objects omitted. No partition transforms, runtime audio or graph latency inferred.')


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('binary', type=Path)
    parser.add_argument('--output', type=Path)
    args = parser.parse_args()
    report = json.dumps(inspect(args.binary), indent=2) + '\n'
    if args.output:
        args.output.write_text(report)
    print(report, end='')
