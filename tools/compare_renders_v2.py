#!/usr/bin/env python3
"""Compare paired host renders against an explicit, predeclared contract.

Each JSON manifest has: file (relative interleaved little-endian float32), rate,
channels, frames, latency_samples, binary_sha256, controls, transport, lifecycle,
and input_sha256. Both hosts must record the same scenario. No alignment search,
gain fit, tail trimming or rescaling is performed.
"""
import argparse
import hashlib
import json
import math
from array import array
from pathlib import Path
import sys

SCENARIO = ('rate', 'channels', 'frames', 'controls', 'transport', 'lifecycle',
            'input_sha256')


def load(path):
    manifest = json.loads(path.read_text())
    for field in (*SCENARIO, 'latency_samples', 'binary_sha256', 'file'):
        if field not in manifest:
            raise ValueError(f'{path}: missing {field}')
    if manifest['channels'] != 2 or not isinstance(manifest['frames'], int) or manifest['frames'] < 1:
        raise ValueError(f'{path}: expected positive stereo frame count')
    payload = (path.parent / manifest['file']).read_bytes()
    if len(payload) != 4 * manifest['channels'] * manifest['frames']:
        raise ValueError(f'{path}: payload length does not match manifest')
    samples = array('f')
    samples.frombytes(payload)
    if sys.byteorder != 'little':
        samples.byteswap()
    if not all(math.isfinite(x) for x in samples):
        raise ValueError(f'{path}: nonfinite audio')
    return manifest, payload, samples


def compare(reference, candidate, contract):
    rule = json.loads(contract.read_text())
    if rule.get('mode') not in ('bitwise', 'absolute'):
        raise ValueError('contract mode must be bitwise or absolute')
    if not rule.get('justification') or not rule.get('scope'):
        raise ValueError('contract requires scope and numerical justification')
    bound = rule.get('max_absolute_error', 0)
    if not isinstance(bound, (int, float)) or not math.isfinite(bound) or bound < 0:
        raise ValueError('invalid absolute bound')
    a, ab, av = load(reference)
    b, bb, bv = load(candidate)
    mismatch = [key for key in SCENARIO if a[key] != b[key]]
    if mismatch:
        raise ValueError('scenario differs: ' + ', '.join(mismatch))
    worst, index, sumsq = 0., 0, 0.
    different = 0
    for i, (x, y) in enumerate(zip(av, bv)):
        error = abs(x - y)
        if error > worst:
            worst, index = error, i
        sumsq += error * error
        different += ab[4*i:4*i+4] != bb[4*i:4*i+4]
    latency_equal = a['latency_samples'] == b['latency_samples']
    passed = latency_equal and (different == 0 if rule['mode'] == 'bitwise' else worst <= bound)
    return dict(passed=passed, contract=rule, contract_sha256=hashlib.sha256(contract.read_bytes()).hexdigest(),
                reference_binary_sha256=a['binary_sha256'], candidate_binary_sha256=b['binary_sha256'],
                frames=a['frames'], compared_channel_samples=len(av), bit_differences=different,
                max_absolute_error=worst, worst_frame=index//2, worst_channel=index%2,
                rms_error=math.sqrt(sumsq/len(av)),
                reported_latency_samples=[a['latency_samples'], b['latency_samples']],
                latency_equal=latency_equal, alignment_samples=0, fitted_gain=False,
                reference_audio_sha256=hashlib.sha256(ab).hexdigest(),
                candidate_audio_sha256=hashlib.sha256(bb).hexdigest())


if __name__ == '__main__':
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument('reference', type=Path)
    p.add_argument('candidate', type=Path)
    p.add_argument('contract', type=Path)
    p.add_argument('--output', type=Path)
    args = p.parse_args()
    result = compare(args.reference, args.candidate, args.contract)
    encoded = json.dumps(result, indent=2) + '\n'
    if args.output:
        args.output.write_text(encoded)
    print(encoded, end='')
    raise SystemExit(0 if result['passed'] else 1)
