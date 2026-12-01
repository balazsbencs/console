#!/usr/bin/env python3
"""Compare the C oversampler with the isolated v2.0.1 IIR stages on Linux x86_64."""

import argparse
import ctypes as ct
import hashlib
import mmap
import platform
import random
import shutil
import struct
import subprocess
import tempfile
from pathlib import Path

from compare_native_tape import AudioBlock, FloatPointer, REFERENCE_SHA256


class Stage(ct.Structure):
    _fields_ = [("up", (ct.c_float * 7) * 2), ("down", (ct.c_float * 7) * 2),
                ("odd", ct.c_float * 2)]


class Oversampling(ct.Structure):
    _fields_ = [
        ("stage", Stage * 2), ("previous_input", ct.c_float * 2), ("previous_output", ct.c_float * 2),
        ("correction", ct.c_float), ("alpha", ct.c_float), ("stages", ct.c_uint), ("latency", ct.c_uint),
    ]


HighRate = (ct.c_float * 256) * 2


def _sincos_shim(directory):
    source = directory / "sincos.c"
    library = directory / "sincos.so"
    source.write_text(
        "#include <math.h>\n"
        "struct pair { double sine, cosine; };\n"
        "struct pair darwin_sincos(double arg) {\n"
        "    return (struct pair){sin(arg), cos(arg)};\n"
        "}\n"
    )
    subprocess.run(["cc", "-shared", "-fPIC", str(source), "-lm", "-o", str(library)], check=True)
    return ct.CDLL(str(library))


def compare(base, library):
    library.rs_dist_oversampling_prepare.argtypes = [ct.POINTER(Oversampling), ct.c_uint]
    library.rs_dist_oversampling_up.argtypes = [
        ct.POINTER(Oversampling), FloatPointer, FloatPointer, ct.POINTER(HighRate), ct.c_size_t,
    ]
    library.rs_dist_oversampling_down.argtypes = [
        ct.POINTER(Oversampling), ct.POINTER(HighRate), FloatPointer, FloatPointer, ct.c_size_t,
    ]
    library.rs_dist_oversampling_finish_batch.argtypes = [ct.POINTER(Oversampling)]
    for function in (library.rs_dist_oversampling_prepare, library.rs_dist_oversampling_up,
                     library.rs_dist_oversampling_down, library.rs_dist_oversampling_finish_batch):
        function.restype = None

    make = ct.CFUNCTYPE(None, ct.c_void_p, ct.c_size_t, ct.c_size_t, ct.c_int,
                       ct.c_bool, ct.c_bool)(base + 0xC1DA50)
    prepare = ct.CFUNCTYPE(None, ct.c_void_p, ct.c_size_t)(base + 0xC1DCD0)
    latency = ct.CFUNCTYPE(ct.c_float, ct.c_void_p)(base + 0xC1DB50)
    up = ct.CFUNCTYPE(None, ct.POINTER(AudioBlock), ct.c_void_p, ct.POINTER(AudioBlock))(base + 0xC1E230)
    down = ct.CFUNCTYPE(None, ct.c_void_p, ct.POINTER(AudioBlock))(base + 0xC1E630)
    destroy = ct.CFUNCTYPE(None, ct.c_void_p)(base + 0xC1DB30)
    rng = random.Random(741)
    count_up = count_down = 0

    for stages in (1, 2):
        native = ct.create_string_buffer(0x1C0)
        make(native, 2, stages, 1, True, True)
        prepare(native, 64)
        try:
            port = Oversampling()
            library.rs_dist_oversampling_prepare(ct.byref(port), 1 << stages)
            assert latency(native) == port.latency
            assert struct.unpack_from("<f", native, 0x1B8)[0] == port.correction
            for block in range(128):
                frames = 64
                signal = [(ct.c_float * frames)(*(rng.uniform(-1, 1) for _ in range(frames)))
                          for _ in range(2)]
                source = AudioBlock((FloatPointer * 2)(*signal), 2, 0, frames)
                raised = AudioBlock()
                up(ct.byref(raised), native, ct.byref(source))
                assert raised.frames == frames << stages
                intermediate = HighRate()
                library.rs_dist_oversampling_up(ct.byref(port), *signal, ct.byref(intermediate), frames)
                for channel in range(2):
                    size = raised.frames * ct.sizeof(ct.c_float)
                    assert ct.string_at(raised.channels[channel], size) == ct.string_at(
                        intermediate[channel], size
                    ), (stages, block, channel, "upsampling")
                result = [(ct.c_float * frames)() for _ in range(2)]
                destination = AudioBlock((FloatPointer * 2)(*result), 2, 0, frames)
                down(native, ct.byref(destination))
                library.rs_dist_oversampling_down(ct.byref(port), ct.byref(intermediate), *signal, frames)
                assert [bytes(c) for c in signal] == [bytes(c) for c in result], (stages, block, "downsampling")
                library.rs_dist_oversampling_finish_batch(ct.byref(port))
                count_up += raised.frames * 2
                count_down += frames * 2
        finally:
            destroy(native)
        print(f"{1 << stages}x latency and Thiran correction match: {port.latency} samples, {port.correction:.9f} correction.")
    print(f"Oversampling matched bit for bit across {count_up:,} upsampled and {count_down:,} downsampled samples.")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--reference", type=Path, required=True)
    parser.add_argument("--library", type=Path, default=Path("build-release/libretro_dsp.so"))
    args = parser.parse_args()
    if platform.system() != "Linux" or platform.machine() != "x86_64":
        parser.error("this isolated comparison requires Linux x86_64")
    objdump = shutil.which("llvm-objdump-19") or shutil.which("llvm-objdump")
    if not objdump:
        parser.error("llvm-objdump is required for Mach-O rebases")
    data = args.reference.read_bytes()
    if hashlib.sha256(data).hexdigest() != REFERENCE_SHA256:
        parser.error("reference digest differs from the inspected v2.0.1 slice")

    libc = ct.CDLL(None)
    libm = ct.CDLL("libm.so.6")
    libcpp = ct.CDLL("libstdc++.so.6")
    guard = ct.c_uint64(0x131172AA52EB926D)

    @ct.CFUNCTYPE(None, FloatPointer, ct.c_long, ct.c_ulong)
    def vector_clear(target, stride, count):
        for i in range(count):
            target[i * stride] = 0

    with tempfile.TemporaryDirectory() as temp, mmap.mmap(
        -1, len(data), prot=mmap.PROT_READ | mmap.PROT_WRITE | mmap.PROT_EXEC
    ) as image:
        shim = _sincos_shim(Path(temp))
        image.write(data)
        base = ct.addressof(ct.c_ubyte.from_buffer(image))
        rebases = subprocess.check_output([objdump, "--macho", "--rebase", str(args.reference)], text=True)
        for line in rebases.splitlines():
            fields = line.split()
            if len(fields) == 4 and fields[-1] == "pointer":
                offset = int(fields[2], 16)
                (address,) = struct.unpack_from("<Q", image, offset)
                if 0 < address < len(data):
                    struct.pack_into("<Q", image, offset, base + address)
        imports = {
            0x17E4690: libcpp._ZdlPv, 0x17E46B0: libcpp._Znwm, 0x17E76A8: libc.bzero, 0x17E7728: libm.exp10f,
            0x17E7750: shim.darwin_sincos, 0x17E7820: libm.atan2, 0x17E7880: libc.calloc,
            0x17E7910: libm.cos, 0x17E79C0: libm.exp, 0x17E7A98: libc.free, 0x17E7ED8: libm.log,
            0x17E7F08: libm.logb, 0x17E7F68: libc.malloc, 0x17E7FB8: libc.memcpy, 0x17E7FC0: libc.memmove, 0x17E7FC8: libc.memset,
            0x17E8100: libc.posix_memalign, 0x17E8108: libm.pow, 0x17E82B0: libc.realloc, 0x17E82F8: libm.scalbn,
            0x17E8380: libm.sin, 0x17E84F8: libm.tan, 0x17E85E0: vector_clear,
        }
        struct.pack_into("<Q", image, 0x17E46E0, ct.addressof(guard))
        for offset, function in imports.items():
            struct.pack_into("<Q", image, offset, ct.cast(function, ct.c_void_p).value)
        compare(base, ct.CDLL(str(args.library.resolve())))


if __name__ == "__main__":
    main()
