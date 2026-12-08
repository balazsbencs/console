#!/usr/bin/env python3
"""Compare the C preamp with an isolated RC-20 2.0.1 numeric instruction slice."""
import argparse
import ctypes as C
import hashlib
import json
import mmap
import platform
import random
import struct
import subprocess
import tempfile
from pathlib import Path

SHA256 = "6d74a315f4ccb55ce5aafb100586718a4b2283443a635475e7c43909f7a34f02"
SHIM = """
.text
.global rs_preamp_probe
.type rs_preamp_probe,@function
rs_preamp_probe:
 push %rbx
 mov %rdi,%rbx
 xorps %xmm11,%xmm11
 movaps sign_mask(%rip),%xmm9
 call *%rsi
 pop %rbx
 ret
.section .rodata
.balign 16
sign_mask:
 .long 0x80000000,0x80000000,0x80000000,0x80000000
.section .note.GNU-stack,"",@progbits
"""


class Preamp(C.Structure):
    _fields_ = [(name, C.c_float) for name in
                ("gain", "compensation", "out_gain", "knee", "slew", "phase_reversal")]
    _fields_ += [("previous", C.c_float * 2)]


def compare(binary, library):
    if platform.system() != "Linux" or platform.machine() != "x86_64":
        raise RuntimeError("The numeric probe requires Linux x86_64")
    data = binary.read_bytes()
    if hashlib.sha256(data).hexdigest() != SHA256:
        raise ValueError("Binary does not match the reviewed 2.0.1 instruction offsets")
    image = mmap.mmap(-1, len(data), prot=mmap.PROT_READ | mmap.PROT_WRITE | mmap.PROT_EXEC)
    image.write(data)
    base = C.addressof(C.c_char.from_buffer(image))
    # End the numeric preamp slice before the original quantizer begins.
    image[0x4d7366:0x4d736b] = bytes.fromhex("41 0f 28 c6 c3")
    port = C.CDLL(str(library.resolve())).retro_digital_preamp_sample
    port.argtypes = [C.POINTER(Preamp), C.c_uint, C.c_float]
    port.restype = C.c_float
    maximum_error = 0
    count = 0
    random_source = random.Random(67)
    with tempfile.TemporaryDirectory(prefix="retro-preamp-") as directory:
        root = Path(directory)
        source = root / "probe.S"
        module = root / "probe.so"
        source.write_text(SHIM)
        subprocess.run(["cc", "-shared", "-fPIC", str(source), "-o", str(module)], check=True)
        native = C.CDLL(str(module)).rs_preamp_probe
        native.argtypes = [C.c_void_p, C.c_float, C.c_void_p, C.c_void_p]
        native.restype = C.c_float
        for phase in (0, .1, .7):
            for knee in (0, .35, 1):
                for slew in (.001, .1, 10):
                    state = C.create_string_buffer(0x1100)
                    struct.pack_into("<f", state, 0xf44, phase)
                    struct.pack_into("<4f", state, 0xf4c, slew, knee, 1, 0)
                    preamp = Preamp(1, 1, 1, knee, slew, phase, (C.c_float * 2)(0, 0))
                    for _ in range(500):
                        value = random_source.uniform(-12, 12)
                        expected = native(state, value, base + 0x4d7235, base + 0x1512680)
                        actual = port(C.byref(preamp), 0, value)
                        maximum_error = max(maximum_error, abs(expected - actual))
                        count += 1
    image.close()
    if maximum_error >= 1e-6:
        raise AssertionError(f"Native preamp mismatch {maximum_error}")
    return {"binary_sha256": SHA256, "samples": count, "max_absolute_error": maximum_error,
            "scope": "Amplified band through saturation, phase reversal and slew limiting",
            "limits": "Excludes parameter smoothing, quantizer and complete plugin lifecycle"}


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("binary", type=Path)
    parser.add_argument("library", type=Path)
    parser.add_argument("--output", type=Path)
    args = parser.parse_args()
    report = json.dumps(compare(args.binary, args.library), indent=2) + "\n"
    if args.output:
        args.output.write_text(report)
    print(report, end="")


if __name__ == "__main__":
    main()
