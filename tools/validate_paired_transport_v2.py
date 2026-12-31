#!/usr/bin/env python3
"""Verify exact transport event delivery with the rack and SDK Sync Delay."""
import argparse
import hashlib
import json
import math
from pathlib import Path
import struct
from tempfile import TemporaryDirectory

from run_clap_render_v2 import render


RATE = 48000
FRAMES = 32000
UPDATES = [
    dict(sample=7001, tempo=120, start_beats=7001 / 24000, start_seconds=7001 / RATE, playing=False),
    dict(sample=9003, tempo=240, start_beats=37, start_seconds=17, playing=True),
    dict(sample=15033, tempo=60, start_beats=37 + (15033 - 9003) / 12000,
         start_seconds=17 + (15033 - 9003) / RATE, playing=True),
    dict(sample=23027, tempo=60, start_beats=-2, start_seconds=-2, playing=True),
]


def verify(backend, host, plugin, directory, source, controls):
    scenario = directory / 'scenario.json'
    schedule = dict(tempo=120, start_beats=0, playing=True)
    outputs = {}
    for block in (64, 127):
        scenario.write_text(json.dumps(dict(input=source, rate=RATE, block=block,
                                           transport=dict(schedule, events=UPDATES), controls=controls)))
        output = directory / f'{backend}-{block}.json'
        metadata = render(host, plugin, scenario, output, backend)
        outputs[block] = (directory / metadata['file']).read_bytes()
        assert metadata['transport_updates'] == len(UPDATES)
    assert outputs[64] == outputs[127], backend
    result = dict(renders=2, partitions=[64, 127], partition_bitwise_equal=True,
                  latency_samples=metadata['latency_samples'],
                  output_sha256=hashlib.sha256(outputs[64]).hexdigest())
    if backend == 'vst3':
        actual = [i for i, stereo in enumerate(struct.iter_unpack('<ff', outputs[64])) if any(stereo)]
        expected = [3000, 11500, 22000, 30000]
        assert actual == expected, actual
        result['expected_echo_frames'] = expected
    else:
        scenario.write_text(json.dumps(dict(input=source, rate=RATE, block=64,
                                           transport=schedule, controls=controls)))
        metadata = render(host, plugin, scenario, directory / 'constant.json', backend)
        assert (directory / metadata['file']).read_bytes() != outputs[64]
        result['scripted_transport_changes_audio'] = True
    return result


def run(clap_host, clap_plugin, vst3_host, vst3_example):
    with TemporaryDirectory() as temp:
        directory = Path(temp)
        impulses = {0, 10000, 16000, 24000}
        (directory / 'impulses.f32').write_bytes(b''.join(
            struct.pack('<ff', .25, .25) if i in impulses else bytes(8) for i in range(FRAMES)))
        (directory / 'signal.f32').write_bytes(b''.join(
            struct.pack('<ff', .3 * math.sin(i * .107), .2 * math.cos(i * .041))
            for i in range(FRAMES)))
        vst3_controls = [dict(sample=-1, vst3_id=100, vst3_normalized_value=5 / 17)]
        clap_controls = [dict(sample=-1, clap_id=i, physical_value=v)
                         for i, v in ((7081, 1), (7082, .8), (7095, 1), (7096, 1), (7025, 0))]
        return dict(rate=RATE, frames=FRAMES, transport_updates=UPDATES,
                    vst3=verify('vst3', vst3_host, vst3_example, directory, 'impulses.f32', vst3_controls),
                    clap=verify('clap', clap_host, clap_plugin, directory, 'signal.f32', clap_controls),
                    original_rc20_executed=False)


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    for argument in ('clap_host', 'clap_plugin', 'vst3_host', 'vst3_example'):
        parser.add_argument(argument, type=Path)
    parser.add_argument('--output', type=Path)
    args = parser.parse_args()
    report = run(args.clap_host, args.clap_plugin, args.vst3_host, args.vst3_example)
    encoded = json.dumps(report, indent=2) + '\n'
    if args.output:
        args.output.write_text(encoded)
    print(encoded, end='')
