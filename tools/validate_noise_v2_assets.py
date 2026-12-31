#!/usr/bin/env python3
"""Validate every locally decoded v2 texture through the rack asset-bank API."""
import argparse
from array import array
import ctypes as C
import json
import math
import os
from pathlib import Path
import struct

class Player(C.Structure):
    _fields_ = [('left',C.c_void_p),('right',C.c_void_p),('frames',C.c_uint32),
                ('phase',C.c_double),('step',C.c_double)]


def validate(library, directory):
    os.environ['RETRO_STUDY_NOISE_V2_DIR'] = str(directory.resolve())
    manifest = json.loads((directory / '_manifest.json').read_text())
    lib = C.CDLL(str(library.resolve()))
    lib.rs_noise_assets_v2_acquire.restype = C.c_void_p
    lib.rs_noise_assets_v2_release.argtypes = [C.c_void_p]
    lib.rs_noise_assets_v2_prepare.argtypes = [C.c_void_p,C.c_uint,C.c_double,C.POINTER(Player)]
    lib.rs_noise_assets_v2_prepare.restype = C.c_bool
    lib.rs_noise_v2_type_name.argtypes = [C.c_uint]
    lib.rs_noise_v2_type_name.restype = C.c_char_p
    bank = lib.rs_noise_assets_v2_acquire()
    records = []
    try:
        for i, texture in enumerate(manifest['textures']):
            header = (directory / texture['file']).read_bytes()[:0x128]
            frames = struct.unpack_from('<I',header,0x108)[0]
            rate = struct.unpack_from('<f',header,0x114)[0]
            assert lib.rs_noise_v2_type_name(i).decode() == texture['name']
            p = Player()
            assert lib.rs_noise_assets_v2_prepare(bank,i,rate,C.byref(p)) and p.frames == frames
            assert p.phase == 0 and p.step == 1
            energy = 0
            for pointer in (p.left,p.right):
                values = array('f',C.string_at(pointer,frames*4))
                assert all(math.isfinite(x) for x in values)
                energy += sum(x*x for x in values)
            assert energy > 0
            records.append(dict(type=i,name=texture['name'],frames=frames,source_rate=rate,
                                rms=math.sqrt(energy/(2*frames))))
        assert len(records) == 33
        assert not lib.rs_noise_assets_v2_prepare(bank,33,48000,C.byref(Player()))
    finally:
        lib.rs_noise_assets_v2_release(bank)
    return dict(textures=records,decoded_channel_samples=sum(x['frames']*2 for x in records),
                all_finite_and_nonempty=True,original_plugin_host_executed=False)


if __name__ == '__main__':
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument('library',type=Path);p.add_argument('directory',type=Path)
    p.add_argument('--output',type=Path)
    a = p.parse_args();report = validate(a.library,a.directory)
    if a.output:a.output.write_text(json.dumps(report,indent=2)+'\n')
    print(f"Validated {len(report['textures'])} textures / {report['decoded_channel_samples']:,} decoded channel samples")
