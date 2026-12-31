#!/usr/bin/env python3
"""Run a headless CLAP or VST3 renderer and emit a paired-render manifest."""
import argparse
import hashlib
import json
import math
from pathlib import Path
import plistlib
import platform
import subprocess
import tempfile


def sha256(path):
    with path.open('rb') as stream:
        return hashlib.file_digest(stream, 'sha256').hexdigest()


def render(renderer, plugin, scenario_path, output, backend='clap', expected_sha256=None):
    scenario = json.loads(scenario_path.read_text())
    source = (scenario_path.parent / scenario['input']).resolve(strict=True)
    plugin = plugin.resolve(strict=True)
    executable = plugin
    if executable.is_dir():
        contents = executable / 'Contents'
        if platform.system() == 'Darwin':
            name = plistlib.loads((contents / 'Info.plist').read_bytes())['CFBundleExecutable']
            if Path(name).name != name or name in ('', '.', '..'):
                raise ValueError('Invalid bundle executable name')
            executable = contents / 'MacOS' / name
        elif backend == 'vst3' and platform.system() == 'Linux':
            executable = contents / f'{platform.machine()}-linux' / (plugin.stem + '.so')
        else:
            raise ValueError('Unsupported bundle format on this host')

    controls = scenario['controls']
    events = []
    for event in controls:
        # Both adapters read the same physical scenario. Each format supplies
        # its own ID mapping for that control and preserves event order.
        sample = event['sample']
        param_id = event['clap_id'] if backend == 'clap' else event['vst3_id']
        value = event['physical_value'] if backend == 'clap' else event['vst3_normalized_value']
        if type(sample) is not int or type(param_id) is not int:
            raise ValueError('Expected integer sample and parameter ID')
        events.append(f'{sample}\t{param_id}\t{float(value):.17g}\n')

    transport = scenario['transport']
    lifecycle = ['create', 'pre_activate_controls', 'offline_activate', 'process', 'destroy']
    if scenario.get('lifecycle', lifecycle) != lifecycle:
        raise ValueError('Unsupported candidate lifecycle')
    if set(transport) - {'tempo', 'start_beats', 'playing', 'events'} or type(transport['playing']) is not bool:
        raise ValueError('Invalid transport')
    timeline = []
    previous = 0
    for event in transport.get('events', []):
        if set(event) != {'sample', 'tempo', 'start_beats', 'start_seconds', 'playing'}:
            raise ValueError('Invalid transport event fields')
        sample = event['sample']
        if type(sample) is not int or sample <= previous or type(event['playing']) is not bool:
            raise ValueError('Invalid transport event order or play state')
        tempo, beats, seconds = (float(event[key]) for key in ('tempo', 'start_beats', 'start_seconds'))
        if not all(map(math.isfinite, (tempo, beats, seconds))) or tempo <= 0:
            raise ValueError('Invalid transport tempo or position')
        timeline.append(f"{sample}\t{tempo:.17g}\t{beats:.17g}\t{seconds:.17g}\t{int(event['playing'])}\n")
        previous = sample
    output = output.resolve()
    pcm = output.with_suffix('.f32')
    if output.suffix != '.json' or pcm == source:
        raise ValueError('Output needs a .json name and a distinct PCM destination')
    with tempfile.TemporaryDirectory(dir=output.parent) as tmp:
        tmp = Path(tmp)
        params = tmp / 'controls.tsv'
        params.write_text(''.join(events))
        audio = tmp / 'render.f32'
        digest = sha256(executable)
        command = [str(renderer.resolve(strict=True))]
        if backend == 'vst3' and expected_sha256 and platform.system() == 'Darwin':
            # The pinned reference is the x86-64 slice. Match the bytes of that
            # slice and launch the host under the same architecture.
            architectures = subprocess.check_output(['lipo', '-archs', str(executable)], text=True).split()
            if 'x86_64' not in architectures:
                raise ValueError('The reference bundle has no x86-64 slice')
            if len(architectures) > 1:
                thin = tmp / 'reference.x86_64'
                subprocess.run(['lipo', str(executable), '-thin', 'x86_64', '-output', str(thin)], check=True)
                digest = sha256(thin)
            command = ['/usr/bin/arch', '-x86_64', *command]
        if expected_sha256 and digest.lower() != expected_sha256.lower():
            raise ValueError(f'Unexpected executable SHA256 {digest}')
        command += [str(executable if backend == 'clap' else plugin), str(source), str(audio),
                    str(params), str(scenario['rate']), str(scenario['block']),
                    str(transport['tempo']), str(transport['start_beats']), str(int(transport['playing']))]
        if backend == 'clap':
            command.append(str(plugin))
        if timeline:
            transport_file = tmp / 'transport.tsv'
            transport_file.write_text(''.join(timeline))
            command += ['--transport-events', str(transport_file)]
        result = subprocess.run(command, check=True, capture_output=True, text=True)
        stats = json.loads(result.stdout)
        if stats.get('transport_updates', 0) != len(timeline):
            raise ValueError('Renderer did not apply every transport event')
        manifest = dict(file=pcm.name, input_sha256=sha256(source), binary_sha256=digest, backend=backend,
                        rate=scenario['rate'], channels=2, controls=controls, transport=transport,
                        lifecycle=lifecycle, block=scenario['block'], **stats)
        record = tmp / 'manifest.json'
        record.write_text(json.dumps(manifest, indent=2) + '\n')
        audio.replace(pcm)
        record.replace(output)
    return manifest


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    for arg in ('renderer', 'plugin', 'scenario', 'output'):
        parser.add_argument(arg, type=Path)
    parser.add_argument('--backend', choices=('clap', 'vst3'), default='clap')
    parser.add_argument('--expected-sha256')
    args = parser.parse_args()
    print(json.dumps(render(args.renderer, args.plugin, args.scenario, args.output,
                            args.backend, args.expected_sha256), indent=2))
