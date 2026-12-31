#!/usr/bin/env python3
"""Extract source-bound v2 Wobble smoothing constants (static evidence only)."""
import argparse
import hashlib
import json
from pathlib import Path
import struct
from compare_native_digital_preamp import SHA256


def inspect(binary):
    data = binary.read_bytes()
    if hashlib.sha256(data).hexdigest() != SHA256:
        raise ValueError('Reference hash mismatch')
    constants = {hex(a): struct.unpack_from('<f', data, a)[0] for a in
                 (0x1514bdc, 0x14e9738, 0x1514000, 0x1511d34, 0x14e9ad8)}
    # Fourteen consecutive objects: threshold, value, feed, max_step, initial.
    objects = []
    for i in range(14):
        start = 0x15b8 + 20 * i
        objects.append(dict(threshold=hex(start), value=hex(start + 4),
                            feed=hex(start + 8), max_step=hex(start + 12),
                            initial=hex(start + 16)))
    # Resolve the RIP-relative expf stub, rather than assuming an import ordinal.
    stub = 0x14e3f88
    if data[stub:stub + 2] != b'\xff\x25':
        raise ValueError('Unexpected expf stub')
    slot = stub + 6 + struct.unpack_from('<i', data, stub + 2)[0]
    return dict(binary_sha256=SHA256, constants=constants,
                snap_threshold=struct.unpack('<f', struct.pack('<I', 0x3c8637bd))[0],
                expf_stub=hex(stub), expf_import_slot=hex(slot), objects=objects,
                limits='Static extraction; object semantics require saved process/prepare assembly. No native execution or complete Wobble parity established.')


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('binary', type=Path)
    parser.add_argument('--output', type=Path)
    args = parser.parse_args()
    report = json.dumps(inspect(args.binary), indent=2) + '\n'
    if args.output:
        args.output.write_text(report)
    print(report, end='')
