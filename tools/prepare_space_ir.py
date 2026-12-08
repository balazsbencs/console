#!/usr/bin/env python3
"""Build a sparse stereo tap table from a local 2.0.1 Sounds.xpak."""
import argparse
import math
import re
from pathlib import Path

from prepare_tone_ir import read_stereo_capture
from unpack_xpak import catalog


MODE_ROW = re.compile(r'^SPACE_MODE\("[^"]+", "([^"]+)", (\d+),', re.M)
TAP_COUNT = 768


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
    args = parser.parse_args()
    data = args.archive.read_bytes()
    entries = catalog(data)
    captures = MODE_ROW.findall(args.modes.read_text())
    if not captures:
        raise ValueError(f"No Space modes in {args.modes}")
    tables = [tap_table(*read_stereo_capture(data, entries, filename, int(makeup)))
              for filename, makeup in captures]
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
