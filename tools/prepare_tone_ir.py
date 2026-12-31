#!/usr/bin/env python3
"""Read the two default Tone captures from a local RC-20 Sounds.xpak."""
import argparse
import math
from pathlib import Path
import wave
from io import BytesIO

from unpack_xpak import catalog, decode_stream


def read_capture_bytes(data, entries, filename):
    entry = next(item for item in entries if Path(item['name']).name == filename)
    offset = entry['offset']
    return decode_stream(data[offset:offset + entry['size']])


def read_stereo_pcm24(data, entries, filename):
    payload = read_capture_bytes(data, entries, filename)
    with wave.open(BytesIO(payload)) as wav:
        rate = wav.getframerate()
        if (wav.getnchannels(), wav.getsampwidth()) != (2, 3):
            raise ValueError(f'Unexpected format for {filename}')
        pcm = wav.readframes(wav.getnframes())
    channels = [[int.from_bytes(pcm[i:i + 3], 'little', signed=True)
                 for i in range(c * 3, len(pcm), 6)] for c in range(2)]
    return rate, channels


def read_stereo_capture(data, entries, filename, makeup):
    rate, channels = read_stereo_pcm24(data, entries, filename)
    energy = sum(x * x for channel in channels for x in channel) / 2
    gain = .125 * 10 ** (makeup / 20) / math.sqrt(energy)
    return rate, [[x * gain for x in channel] for channel in channels]


def capture(data, entries, filename, makeup):
    rate, channels = read_stereo_capture(data, entries, filename, makeup)
    if rate != 48000:
        raise ValueError(f'Unexpected sample rate for {filename}')
    return channels


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('archive', type=Path)
    parser.add_argument('output', type=Path)
    args = parser.parse_args()
    data = args.archive.read_bytes()
    entries = catalog(data)
    impulses = [capture(data, entries, name, makeup) for name, makeup in
                [('Tandberg 1 MinPhase.wav', 11.1), ('Ribbon Mics Far MinPhase.wav', 14.3)]]
    length = len(impulses[0][0])
    if any(len(channel) != length for ir in impulses for channel in ir):
        raise ValueError('Tone captures must have equal channel lengths')
    groups = []
    for ir in impulses:
        groups.append('    {\n' + '\n'.join(
            '        {' + ', '.join(x.hex() + 'f' for x in channel) + '},' for channel in ir
        ) + '\n    },')
    args.output.write_text(f'static const float reference_impulses[2][2][{length}] = {{\n'
                           + '\n'.join(groups) + '\n};\n')


if __name__ == '__main__':
    main()
