#!/usr/bin/env python3
"""Replay the v2 Noise supplier and LoopedSample with locally decoded NXAC PCM."""
import argparse
import ctypes as C
import json
import mmap
from pathlib import Path
import struct

from compare_native_noise_supplier_v2 import SEEK, Supplier
from native_image_v2 import SHA256, map_image


FloatBuffer = C.POINTER(C.c_float)
VIRTUAL_FRAMES = 0x20000000


class NXAC(C.Structure):
    _fields_ = [('data', C.c_void_p), ('size', C.c_size_t), ('frames', C.c_uint32),
                ('clusters', C.c_uint32), ('data_offset', C.c_uint32), ('rate', C.c_float)]


class PCM(C.Structure):
    _fields_ = [('data', FloatBuffer), ('frames', C.c_uint32), ('rate', C.c_float)]


def decode(lib, path):
    encoded = C.create_string_buffer(path.read_bytes())
    sample = NXAC()
    assert lib.rs_nxac_open(C.byref(sample), encoded, len(encoded) - 1), path
    pcm = (C.c_float * (2 * sample.frames))()
    right = C.cast(C.byref(pcm, sample.frames * 4), FloatBuffer)
    assert lib.rs_nxac_decode_pcm(C.byref(sample), pcm, right, sample.frames), path
    return PCM(pcm, sample.frames, sample.rate), sample, encoded


def install_nxac_tables(lib, data, image, base):
    libm = C.CDLL('libm.so.6')
    slot = 0x14e3f7c + 6 + struct.unpack_from('<i', data, 0x14e3f7e)[0]
    struct.pack_into('<Q', image, slot, C.cast(libm.exp2, C.c_void_p).value)
    with mmap.mmap(-1, 4096, prot=mmap.PROT_READ | mmap.PROT_WRITE | mmap.PROT_EXEC) as shim:
        address = C.addressof(C.c_char.from_buffer(shim))
        prologue = bytes.fromhex('554889e54157415641554154534881ece8010000')
        epilogue = bytes.fromhex('4881c4e80100005b415c415d415e415f5dc3')

        def jump(target):
            return b'\x48\xb8' + struct.pack('<Q', target) + b'\xff\xe0'

        entry = prologue + jump(base + 0x3dbf71)
        shim[:len(entry)] = entry
        shim[128:128 + len(epilogue)] = epilogue
        original = image[0x3dc28a:0x3dc296]
        image[0x3dc28a:0x3dc296] = jump(address + 128)
        try:
            C.CFUNCTYPE(None)(address)()
        finally:
            image[0x3dc28a:0x3dc296] = original
    for symbol, offset in [('rs_nxac_gain', 0x19be740), ('rs_nxac_delta', 0x19beb40)]:
        getter = getattr(lib, symbol)
        getter.argtypes = [C.c_uint8]
        getter.restype = C.c_float
        native_values = struct.unpack_from('<256f', image, offset)
        candidate_values = tuple(map(getter, range(256)))
        differences = [(index, actual, expected) for index, (actual, expected)
                       in enumerate(zip(candidate_values, native_values)) if actual != expected]
        assert not differences, (symbol, differences[:16])


def run(binary, library, asset_dir):
    lib = C.CDLL(str(library.resolve()))
    lib.rs_nxac_open.argtypes = [C.POINTER(NXAC), C.c_void_p, C.c_size_t]
    lib.rs_nxac_open.restype = C.c_bool
    lib.rs_nxac_decode_pcm.argtypes = [C.POINTER(NXAC), FloatBuffer, FloatBuffer, C.c_size_t]
    lib.rs_nxac_decode_pcm.restype = C.c_bool
    lib.rs_noise_supplier_v2_prepare_looped.argtypes = [C.POINTER(Supplier), C.c_double, C.POINTER(PCM)]
    lib.rs_noise_supplier_v2_process.argtypes = [C.POINTER(Supplier), C.c_uint, FloatBuffer, FloatBuffer]
    lib.rs_noise_supplier_v2_seek.argtypes = [C.POINTER(Supplier), C.c_uint32, SEEK]

    data, image, _ = map_image(binary)
    base = C.addressof(C.c_char.from_buffer(image))
    libc = C.CDLL(None)
    slot = 0x14e3d24 + 6 + struct.unpack_from('<i', data, 0x14e3d26)[0]
    struct.pack_into('<Q', image, slot, C.cast(libc.bzero, C.c_void_p).value)
    guard = C.c_uint64(1)
    struct.pack_into('<Q', image, 0x17e46e0, C.addressof(guard))
    install_nxac_tables(lib, data, image, base)
    process = C.CFUNCTYPE(C.c_uint, C.c_void_p, C.c_uint, FloatBuffer, FloatBuffer)(base + 0x569410)
    seek = C.CFUNCTYPE(C.c_int, C.c_void_p, C.c_uint32)(base + 0x569b00)
    seek_pcm = SEEK(lambda _, frame: frame & ~63)

    loop_table = (C.c_void_p * 9)()
    for index, address in [(2, 0x57f4e0), (3, 0x57f4f0), (4, 0x57f500), (8, 0x57f5a0)]:
        loop_table[index] = base + address
    manifest = json.loads((asset_dir / '_manifest.json').read_text())
    assert len(manifest['textures']) == 33
    native_read = C.CFUNCTYPE(C.c_uint, C.c_void_p, C.c_uint32, C.c_uint,
                             FloatBuffer, FloatBuffer)(base + 0x57af10)
    cases = calls = seeks = samples = seams = decoded_samples = 0
    for entry in manifest['textures']:
        pcm, sample, encoded = decode(lib, asset_dir / entry['file'])
        assert entry['stack']['head_frames'] == pcm.frames
        assert entry['stack']['jump_to'] == entry['stack']['at'] == 0
        assert entry['stack']['pitch'] == 1
        assert pcm.frames % 64 == 0

        source_table = (C.c_void_p * 9)()
        source_table[3] = base + 0x57ad50
        source_table[4] = base + 0x57ad70
        source_table[8] = base + 0x57af10
        source = C.create_string_buffer(0x98)
        header = C.create_string_buffer(0x68)
        struct.pack_into('<Q', source, 0, C.addressof(source_table))
        struct.pack_into('<Q', source, 0x90, C.addressof(header))
        records = C.create_string_buffer(sample.clusters * 24)
        for index in range(sample.clusters):
            rate, rms, offset, formats = struct.unpack_from('<ffII', encoded, 0x128 + index * 16)
            struct.pack_into('<IffIII', records, index * 24, 0, rate, rms, offset,
                             formats & 255, (formats >> 8) & 255)
        struct.pack_into('<fI', header, 0x24, pcm.rate, pcm.frames)
        struct.pack_into('<Q', header, 0x30, C.addressof(records))
        struct.pack_into('<Q', header, 0x50, C.addressof(encoded) + sample.data_offset)
        decoded = [(C.c_float * 2048)(), (C.c_float * 2048)()]
        address = C.addressof(pcm.data.contents)
        for start in range(0, pcm.frames, 2048):
            count = min(2048, pcm.frames - start)
            assert native_read(source, start, count, *decoded) == count
            for channel in range(2):
                want = C.string_at(address + 4 * (start + channel * pcm.frames), 4 * count)
                assert C.string_at(decoded[channel], 4 * count) == want, (entry['name'], start, channel)
            decoded_samples += 2 * count
        loop = C.create_string_buffer(0x38)
        struct.pack_into('<QQIII', loop, 0, C.addressof(loop_table), C.addressof(source),
                         0, pcm.frames, pcm.frames)
        for rate in sorted({22050, pcm.rate, 48000, 96000, 192000, 384000}):
            native = C.create_string_buffer(0x458)
            struct.pack_into('<Qd', native, 0x10, C.addressof(loop), rate)
            struct.pack_into('<d', native, 0x28, 1)
            native[0x3a] = b'\1'
            candidate = Supplier()
            assert lib.rs_noise_supplier_v2_prepare_looped(C.byref(candidate), rate, C.byref(pcm))
            expected = [(C.c_float * 64)(), (C.c_float * 64)()]
            actual = [(C.c_float * 64)(), (C.c_float * 64)()]
            positions = [None]
            if candidate.scaled <= 0x7fffffff:
                positions += [int((lap * pcm.frames - 100 * candidate.step)
                                  * candidate.scaled / VIRTUAL_FRAMES)
                              for lap in (1, 2, 97)]
            for position in positions:
                if position is not None:
                    assert seek(native, position) == lib.rs_noise_supplier_v2_seek(
                        C.byref(candidate), position, seek_pcm) == 1
                    seeks += 1
                initial_lap = int(candidate.phase) // pcm.frames
                for block in range(10):
                    count = (64, 64, 3, 56, 64)[block % 5]
                    got = process(native, count, *expected)
                    assert lib.rs_noise_supplier_v2_process(C.byref(candidate), count, *actual) == got == count
                    for channel in range(2):
                        context = (entry['name'], rate, position, block, channel)
                        assert bytes(actual[channel]) == bytes(expected[channel]), context
                        offset = 0x4c + channel * 512
                        assert native.raw[offset:offset + 512] == bytes(candidate.ring[channel]), context
                    assert candidate.phase == struct.unpack_from('<d', native, 0x450)[0]
                    assert (candidate.scaled, candidate.position, candidate.available) == \
                        struct.unpack_from('<3I', native, 0x40)
                    calls += 1
                    samples += 2 * count
                if position is not None:
                    assert initial_lap < int(candidate.phase) // pcm.frames, (
                        entry['name'], rate, position, initial_lap, candidate.phase, pcm.frames)
                    seams += 1
            cases += 1
    image.close()
    return dict(binary_sha256=SHA256, textures=len(manifest['textures']), contexts=cases,
                read_calls=calls, seeks=seeks, seams=seams, channel_samples=samples,
                decoded_channel_samples=decoded_samples, decoded_table_coefficients=512, bitwise_equal=True,
                scope='Native supplier, LoopedSample vtable and NXAC stereo decoder with preloaded '
                      'cluster records. Includes aligned seeks, stereo history, and physical seams '
                      'within the 0x20000000-frame virtual source.')


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('binary', type=Path)
    parser.add_argument('library', type=Path)
    parser.add_argument('asset_dir', type=Path)
    parser.add_argument('--output', type=Path)
    args = parser.parse_args()
    report = run(args.binary, args.library, args.asset_dir)
    rendered = json.dumps(report, indent=2) + '\n'
    if args.output:
        args.output.write_text(rendered)
    print(rendered, end='')
