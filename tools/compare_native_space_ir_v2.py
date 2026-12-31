#!/usr/bin/env python3
"""Compare C IR fade/resampling/normalization to original numeric loader."""
import argparse
import ctypes as C
import hashlib
import json
from pathlib import Path
import random
from native_space_ir_v2_probe import NativeSpaceIrV2
from compare_native_digital_preamp import SHA256
from prepare_space_ir import MODE_ROW, tone_captures
from prepare_tone_ir import read_capture_bytes, read_stereo_pcm24
from unpack_xpak import catalog
class Output(C.Structure):
 _fields_=[('pcm',C.POINTER(C.c_float)),('frames',C.c_size_t)]
def compare(binary,library):
 l=C.CDLL(str(library.resolve()));l.rs_space_ir_v2_prepare.argtypes=[C.POINTER(Output),C.POINTER(C.c_float),C.POINTER(C.c_float),C.c_size_t]+[C.c_float]*4;l.rs_space_ir_v2_clear.argtypes=[C.POINTER(Output)]
 n=NativeSpaceIrV2(binary);rng=random.Random(222);cases=[];worst=0
 # Independent float polynomial interpolation differs in operation ordering.
 tolerance=2e-6
 for frames in (8,64,1024,10003):
  a=(C.c_float*frames)(*[rng.uniform(-1,1) for _ in range(frames)])
  b=(C.c_float*frames)(*[rng.uniform(-.3,.3) for _ in range(frames)])
  for rate in (44100,48000,96000):
   for stretch in (.5,1,2):
    for start,end in ((0,1),(0,.5),(.25,.5),(.5,1)):
     o=Output();assert l.rs_space_ir_v2_prepare(C.byref(o),a,b,frames,rate,stretch,start,end)
     native=n.prepare(list(a),list(b),rate,stretch,start,end)
     assert o.frames==len(native[0])
     error=max(abs(o.pcm[c*o.frames+i]-native[c][i]) for c in range(2) for i in range(o.frames))
     assert error<tolerance,(frames,rate,stretch,start,end,error)
     cases.append(dict(frames=frames,rate=rate,stretch=stretch,start=start,end=end,max_error=error))
     worst=max(worst,error);l.rs_space_ir_v2_clear(C.byref(o))
 for level in (0,1e-20,1e-7):
  a=(C.c_float*64)(*[level]*64);o=Output()
  assert l.rs_space_ir_v2_prepare(C.byref(o),a,a,64,48000,1,0,1)
  native=n.prepare(list(a),list(a));error=max(abs(o.pcm[i]-native[0][i]) for i in range(o.frames))
  assert error<1e-12,(level,error)
  l.rs_space_ir_v2_clear(C.byref(o))
 return dict(binary_sha256=SHA256,cases=cases,max_abs_error=worst,absolute_tolerance=tolerance,passed=True,scope='Decoded source input, native fade/end truncation, five-point resampling and max-channel float energy normalization; C interpolation ordering differs. No WAV decode, capture makeup, FFT, IR swap, async loading or original host.')


def compare_captures(binary, library, archive, tone=False):
    lib = C.CDLL(str(library.resolve()))
    lib.rs_space_ir_v2_prepare.argtypes = [C.POINTER(Output), C.POINTER(C.c_float),
                                         C.POINTER(C.c_float), C.c_size_t] + [C.c_float] * 4
    lib.rs_space_ir_v2_clear.argtypes = [C.POINTER(Output)]
    native = NativeSpaceIrV2(binary)
    data = archive.read_bytes()
    entries = catalog(data)
    modes = Path(__file__).resolve().parents[1] / 'src/dsp/space_modes.inc'
    cases = []
    decoded_channel_samples = 0
    names = ([filename for _, _, filename, _ in tone_captures(data, entries)] if tone else
             [filename for filename, _ in MODE_ROW.findall(modes.read_text())])
    for filename in names:
        header_rate, pcm = read_stereo_pcm24(data, entries, filename)
        decoded = [[sample * (1 / 8388608) for sample in channel] for channel in pcm]
        frames = len(decoded[0])
        left, right = [(C.c_float * frames)(*channel) for channel in decoded]
        original_pcm = native.decode_pcm24(read_capture_bytes(data, entries, filename), header_rate, frames)
        assert bytes((C.c_float * (2 * frames))(*(sample for pair in zip(*decoded) for sample in pair))) \
            == bytes(original_pcm), filename
        decoded_channel_samples += 2 * frames
        contexts = (((44100, 1, 1, 1), (48000, 1, 1, 1), (96000, 1, 1, 1)) if tone else
                    ((48000, 1, 0, 1), (44100, .5, 0, .28), (96000, 2, 0, 1)))
        for rate, stretch, start, end in contexts:
            out = Output()
            assert lib.rs_space_ir_v2_prepare(C.byref(out), left, right, frames, rate, stretch, start, end)
            expected = native.prepare(original_pcm[::2], original_pcm[1::2], rate, stretch, start, end)
            assert out.frames == len(expected[0])
            error = max(abs(out.pcm[c * out.frames + i] - sample)
                        for c, channel in enumerate(expected) for i, sample in enumerate(channel))
            assert error < 2e-6, (filename, header_rate, rate, stretch, error)
            cases.append(dict(capture=filename, header_rate=header_rate, source_frames=frames,
                              rate=rate, stretch=stretch, fade_start=start, fade_end=end,
                              frames=out.frames, max_error=error))
            lib.rs_space_ir_v2_clear(C.byref(out))
    assert len(cases) == (51 if tone else 96)
    return dict(binary_sha256=SHA256, archive_sha256=hashlib.sha256(data).hexdigest(), cases=cases,
                max_abs_error=max(case['max_error'] for case in cases), absolute_tolerance=2e-6,
                decoded_channel_samples=decoded_channel_samples, decoded_pcm_bitwise_equal=True,
                passed=True, scope=f'{"All 17 shipped Tone captures with no fade" if tone else "All 32 shipped Space captures"} use the native RIFF parser and PCM reader with a memory-backed byte stream. Decoder output matches the exporter. IR preparation starts with the resulting decoded frames. Capture makeup, resource publication and full host remain outside this fixture.')


if __name__=='__main__':
 p=argparse.ArgumentParser(description=__doc__);p.add_argument('binary',type=Path);p.add_argument('library',type=Path);p.add_argument('--output',type=Path);p.add_argument('--archive',type=Path);p.add_argument('--tone',action='store_true');a=p.parse_args();r=compare_captures(a.binary,a.library,a.archive,a.tone) if a.archive else compare(a.binary,a.library)
 if a.output:a.output.write_text(json.dumps(r,indent=2)+'\n')
 print(len(r['cases']),'cases, worst error',r['max_abs_error'])
