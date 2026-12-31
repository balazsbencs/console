#!/usr/bin/env python3
"""Extract the 33 local v2 Noise captures, validating XPak CRC and stack mapping."""
import argparse
import hashlib
import json
from pathlib import Path
import re
import struct
from unpack_xpak import catalog, decode_stream


def extract(archive, output):
    data = archive.read_bytes()
    entries = catalog(data)
    def payload(name):
        entry = next(e for e in entries if e['name'] == name)
        return decode_stream(data[entry['offset']:entry['offset'] + entry['size']])
    types = re.findall(r"\{\s*(\d+),\s*'([^']+)'", payload('RC20v2_NoiseTypes.lua').decode())
    sample_entry = next(e for e in entries if e['name'] == 'samples.xpak')
    samples = data[sample_entry['offset']:sample_entry['offset'] + sample_entry['size']]
    sample_entries = {e['name']: e for e in catalog(samples)}
    if len(types) != 33 or set(int(i) for i, _ in types) != set(range(33)):
        raise ValueError('Unexpected Noise type mapping')
    output.mkdir(parents=True, exist_ok=True)
    records = []
    for number, name in types:
        stack = payload(f'990102_{int(number):03d}_Noise.stackv3').decode()
        matches = re.findall(r'\t(990102_[^\r\n]+\.nxac)', stack)
        if len(matches) != 1 or Path(matches[0]).name != matches[0]:
            raise ValueError('Unexpected Noise stack')
        filename = matches[0]
        pitch = re.search(r'^Pitch\s+([^\r\n]+)', stack, re.M)
        volumes = re.search(r'^Vol_CL[^\r\n]*\r?\n([^\r\n]+)', stack, re.M)
        zone = re.search(r'^([0-9]+)\t([0-9]+)\t([0-9]+)\t([0-9]+)\t' + re.escape(filename) + r'\r?$',
                         stack, re.M)
        if not (pitch and volumes and zone):
            raise ValueError(f'Could not decode Noise stack metadata: {filename}')
        e = sample_entries[filename]
        clip = decode_stream(samples[e['offset']:e['offset'] + e['size']])
        if len(clip) != e['unpacked'] or not clip.startswith(b'NXAC v1.1\n'):
            raise ValueError('Invalid Noise capture')
        source_frames = struct.unpack_from('<I', clip, 0x108)[0]
        slot, head, jump, at = map(int, zone.groups())
        volume_db = [float(value) for value in volumes[1].split()]
        if (slot, head, jump, at) != (0, source_frames, 0, 0) or volume_db != [0., 0., 0.] or float(pitch[1]) != 1.0:
            raise ValueError(f'Stack needs unsupported routing, pitch or gain: {filename}')
        (output / filename).write_bytes(clip)
        records.append(dict(name=name, id=int(number), file=filename, bytes=len(clip),
                            sha256=hashlib.sha256(clip).hexdigest(),
                            stack=dict(slot=slot, head_frames=head, jump_to=jump, at=at,
                                       volume_db=volume_db, pitch=float(pitch[1]))))
    report = dict(archive_sha256=hashlib.sha256(data).hexdigest(), textures=records)
    (output / '_manifest.json').write_text(json.dumps(report, indent=2) + '\n')
    return report


if __name__ == '__main__':
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument('archive', type=Path)
    p.add_argument('output', type=Path)
    a = p.parse_args()
    report = extract(a.archive, a.output)
    print(f"Extracted {len(report['textures'])} verified Noise textures to {a.output}")
