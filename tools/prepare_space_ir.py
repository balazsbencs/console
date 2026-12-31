#!/usr/bin/env python3
"""Build sparse tables and optional complete normalized Space captures locally."""
import argparse
import math
import hashlib
import json
import struct
import re
from pathlib import Path

from prepare_tone_ir import read_capture_bytes, read_stereo_capture, read_stereo_pcm24
from unpack_xpak import catalog


MODE_ROW = re.compile(r'^SPACE_MODE\("[^"]+", "([^"]+)", (\d+),', re.M)
TONE_ROW = re.compile(r'^TONE_CAPTURE\((\d+), "([^"]+)", "([^"]+)", ([\d.]+)\)', re.M)
TONE_TABLE = Path(__file__).resolve().parents[1] / 'src/dsp/tone_captures_v2.inc'
TONE_LUA = re.compile(r'\{\s*(\d+),\s*"[^"]+",\s*"([^"]+)",\s*fileName\s*=\s*"([^"]*)"'
                      r'(?:\s*,\s*level\s*=\s*([\d.]+))?\s*\}')
TAP_COUNT = 768


def tone_captures(data, entries):
    table = [(int(i), name, filename, float(db)) for i, name, filename, db
             in TONE_ROW.findall(TONE_TABLE.read_text())]
    original = read_capture_bytes(data, entries, 'RC20v2_ToneFilterIrs.lua').decode()
    expected = [(int(i), name, filename, float(db or 0)) for i, name, filename, db
                in TONE_LUA.findall(original)]
    if expected != [(0, 'None', '', 0.0), *table]:
        raise ValueError('Tone capture table and original option list differ')
    return table


def tap_table(rate, channels):
    left, right = channels
    energy = [l*l + r*r for l, r in zip(left, right)]
    count = len(energy)
    selected = [
        max(range(i * count // TAP_COUNT, (i + 1) * count // TAP_COUNT), key=energy.__getitem__)
        for i in range(TAP_COUNT)
    ]
    gain = math.sqrt(sum(energy) / sum(energy[i] for i in selected))
    return [(round(i * 48000 / rate), left[i] * gain, right[i] * gain) for i in selected]


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("archive", type=Path)
    parser.add_argument("output", type=Path)
    parser.add_argument("modes", type=Path)
    parser.add_argument("--full-dir", type=Path,
                        help="also export every frame as little-endian interleaved stereo float32")
    parser.add_argument("--native-dir", type=Path,
                        help="export raw decoded planar PCM for native Space preparation")
    args = parser.parse_args()
    data = args.archive.read_bytes()
    entries = catalog(data)
    captures = MODE_ROW.findall(args.modes.read_text())
    if not captures:
        raise ValueError(f"No Space modes in {args.modes}")
    if args.native_dir:
        args.native_dir.mkdir(parents=True, exist_ok=True)
        manifest = {"format": "RSIR plus rate/frame count, planar float32 LE", "captures": [],
                    "archive_sha256": hashlib.sha256(data).hexdigest()}
        native = [(f"space-{index:02d}", filename) for index, (filename, _) in enumerate(captures, 1)]
        native += [("tone-01", "Tandberg 1 MinPhase.wav"), ("tone-02", "Ribbon Mics Far MinPhase.wav")]
        native += [(f"tone-ir-{index:02d}", filename)
                   for index, _, filename, _ in tone_captures(data, entries)]
        for label, filename in native:
            rate, channels = read_stereo_pcm24(data, entries, filename)
            frames = len(channels[0])
            target = args.native_dir / f"{label}.rsir"
            pcm = b"".join(struct.pack("<f", x / 8388608.0) for channel in channels for x in channel)
            payload = struct.pack("<4sII", b"RSIR", rate, frames) + pcm
            target.write_bytes(payload)
            manifest["captures"].append({"type": label, "file": target.name, "source": filename,
                                         "rate": rate, "frames": frames,
                                         "sha256": hashlib.sha256(payload).hexdigest()})
        (args.native_dir / "manifest.json").write_text(json.dumps(manifest, indent=2) + "\n")
    decoded = [read_stereo_capture(data, entries, filename, int(makeup))
               for filename, makeup in captures]
    if args.full_dir:
        args.full_dir.mkdir(parents=True, exist_ok=True)
        manifest = {"format": "interleaved-stereo-float32-le", "archive_sha256":
                    hashlib.sha256(data).hexdigest(), "normalization":
                    "0.125 * 10^(makeup_db/20) / sqrt(sum(raw_signed24_pcm^2)/2)",
                    "resampling": "none", "decay_envelope": "none", "captures": []}
        for index, ((filename, makeup), (rate, channels)) in enumerate(zip(captures, decoded), 1):
            target = args.full_dir / f"space-{index:02d}.f32"
            payload = b"".join(struct.pack("<ff", left, right)
                               for left, right in zip(*channels))
            target.write_bytes(payload)
            manifest["captures"].append({"type": index, "source": filename,
                "makeup_db": int(makeup), "rate": rate, "frames": len(channels[0]),
                "file": target.name, "sha256": hashlib.sha256(payload).hexdigest()})
        (args.full_dir / "manifest.json").write_text(json.dumps(manifest, indent=2) + "\n")
    tables = [tap_table(rate, channels) for rate, channels in decoded]
    max_frame = max(table[-1][0] for table in tables)
    lines = [
        f"enum {{ RS_SPACE_REF_TAPS = {TAP_COUNT}, RS_SPACE_REF_LAST_FRAME = {max_frame} }};",
        "static const rs_space_ir_tap reference_space_ir[][RS_SPACE_REF_TAPS] = {",
    ]
    for table in tables:
        lines.append("    {")
        for frame, left, right in table:
            lines.append(f"        {{ {frame}, {{ {left.hex()}f, {right.hex()}f }} }},")
        lines.append("    },")
    lines.append("};")
    args.output.write_text("\n".join(lines) + "\n")


if __name__ == "__main__":
    main()
