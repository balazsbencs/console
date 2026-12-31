#!/usr/bin/env python3
"""Validate complete exported captures against a direct FIR oracle (not native FFT)."""
import argparse
import ctypes as C
import hashlib
import json
import math
import random
import struct
from pathlib import Path


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("manifest", type=Path)
    p.add_argument("library", type=Path)
    p.add_argument("output", type=Path)
    args = p.parse_args()
    lib = C.CDLL(str(args.library.resolve()))
    pointer = C.POINTER(C.c_float)
    lib.rs_full_convolution_create.argtypes = [pointer, pointer, C.c_size_t]
    lib.rs_full_convolution_create.restype = C.c_void_p
    lib.rs_full_convolution_process.argtypes = [C.c_void_p, pointer, pointer, pointer, pointer, C.c_size_t]
    lib.rs_full_convolution_reset.argtypes = [C.c_void_p]
    lib.rs_full_convolution_destroy.argtypes = [C.c_void_p]
    manifest = json.loads(args.manifest.read_text())
    results = []
    for item in manifest["captures"]:
        payload = (args.manifest.parent / item["file"]).read_bytes()
        assert hashlib.sha256(payload).hexdigest() == item["sha256"]
        n = item["frames"]
        assert len(payload) == n * 8
        values = list(struct.iter_unpack("<ff", payload))
        left = (C.c_float * n)(*(v[0] for v in values))
        right = (C.c_float * n)(*(v[1] for v in values))
        state = lib.rs_full_convolution_create(left, right, n)
        assert state
        frames = n + 512
        inputs = [(C.c_float * frames)() for _ in range(2)]
        outputs = [(C.c_float * frames)() for _ in range(2)]
        inputs[0][0] = inputs[1][0] = 1
        lib.rs_full_convolution_process(state, *inputs, *outputs, frames)
        impulse_error = max(abs(outputs[c][i] - (values[i][c] if i < n else 0))
                            for c in range(2) for i in range(frames))
        assert impulse_error < 5e-5
        lib.rs_full_convolution_reset(state)
        rng = random.Random(6381 + item["type"])
        for c in range(2):
            for i in range(512):
                inputs[c][i] = rng.uniform(-.4, .4)
        lib.rs_full_convolution_process(state, *inputs, *outputs, frames)
        selected = sorted({0, 63, 64, 65, 1023, 1024, 1025, 8191, 8192, 8193,
                           n - 1, n, frames - 1} |
                          {i * (frames - 1) // 47 for i in range(48)})
        random_error = 0
        for c in range(2):
            for i in selected:
                if i >= frames:
                    continue
                expected = math.fsum(inputs[c][j] * values[i-j][c]
                                     for j in range(max(0, i-n+1), min(i+1, 512)))
                random_error = max(random_error, abs(outputs[c][i] - expected))
        assert random_error < 5e-5
        lib.rs_full_convolution_destroy(state)
        results.append({"type": item["type"], "frames": n, "rate": item["rate"],
                        "capture_sha256": item["sha256"],
                        "impulse_max_abs_error": impulse_error,
                        "random_selected_max_abs_error": random_error})
    root = Path(__file__).resolve().parent.parent
    sources = ["src/dsp/full_convolution.c", "src/dsp/full_convolution.h",
               "tools/prepare_space_ir.py", "tools/prepare_tone_ir.py",
               "tools/validate_full_space_ir.py"]
    args.output.write_text(json.dumps({"source_sha256": {
        name: hashlib.sha256((root / name).read_bytes()).hexdigest() for name in sources},
        "library_sha256": hashlib.sha256(args.library.read_bytes()).hexdigest(),"boundary": "complete normalized capture FIR vs direct convolution",
        "native_kernel_comparison": False, "archive_sha256": manifest["archive_sha256"],
        "normalization": manifest["normalization"], "limits": [
            "Same-rate complete captured FIR only; no native FFT arithmetic comparison",
            "Study normalization shared with existing Tone capture tool; no new native loader fixture",
            "No native sample-rate/stretch resampler or shortened decay envelope equivalence",
            "No full-rack automatic full-IR selection or original host validation"],
        "captures": results}, indent=2) + "\n")
    print(f"Validated {len(results)} complete captures; worst impulse error "
          f"{max(x['impulse_max_abs_error'] for x in results):.3g}; random "
          f"{max(x['random_selected_max_abs_error'] for x in results):.3g}")


if __name__ == "__main__":
    main()
