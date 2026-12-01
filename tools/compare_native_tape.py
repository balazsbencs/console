#!/usr/bin/env python3
"""Verify isolated RC-20 v2 Tape routines against the C port."""

import argparse
import ctypes
import hashlib
import math
import mmap
import platform
import random
import struct
from pathlib import Path


REFERENCE_SHA256 = "6d74a315f4ccb55ce5aafb100586718a4b2283443a635475e7c43909f7a34f02"


class Controls(ctypes.Structure):
    _fields_ = [(name, ctypes.c_double) for name in ("drive", "width", "saturation")]


class Play(ctypes.Structure):
    _fields_ = [("current", Controls), ("target", Controls)] + [
        (name, ctypes.c_double)
        for name in (
            "output_gain", "saturation_level", "field_scale", "pinning", "reversible",
            "derivative_alpha", "field", "derivative", "magnetization", "anhysteretic",
        )
    ]


class Crossover(ctypes.Structure):
    _fields_ = [(name, ctypes.c_float * 2) for name in ("low", "high", "feedback")]


class History(ctypes.Structure):
    _fields_ = [(name, ctypes.c_float * 2) for name in ("input", "low", "high")]


class PhaseHistory(ctypes.Structure):
    _fields_ = [("split", History * 2), ("merge", History * 2)]


class CompandGain(ctypes.Structure):
    _fields_ = [(name, ctypes.c_float) for name in (
        "threshold_db", "floor_db", "slope", "attack", "release", "envelope",
    )]


class Compand(ctypes.Structure):
    _fields_ = [("compressor", CompandGain * 2), ("expander", CompandGain * 2)]


class TapeHead(ctypes.Structure):
    _fields_ = [("peak", (ctypes.c_float * 5) * 2), ("history", ctypes.c_double * 16)]


class WetControls(ctypes.Structure):
    _fields_ = [(name, ctypes.c_float) for name in (
        "drive", "width", "saturation", "compand_amount", "comp_exp_mix",
        "tilt", "bump_frequency", "bump_db",
    )]


class Wet(ctypes.Structure):
    _fields_ = [
        ("play", Play * 2), ("head", TapeHead), ("compand", Compand),
        ("crossover", Crossover), ("bands", PhaseHistory),
        ("rate", ctypes.c_float), ("drive", ctypes.c_float),
        ("low_gain", ctypes.c_float), ("high_gain", ctypes.c_float),
        ("dc_feedback", ctypes.c_float), ("dc_feed", ctypes.c_float),
        ("dc_input", ctypes.c_float * 2), ("dc_output", ctypes.c_float * 2),
        ("head_rate", ctypes.c_float),
    ]


FloatPointer = ctypes.POINTER(ctypes.c_float)


class Buffer(ctypes.Structure):
    _fields_ = [("unused", ctypes.c_void_p), ("channels", ctypes.POINTER(FloatPointer))]


class AudioBlock(ctypes.Structure):
    _fields_ = [("channels", ctypes.POINTER(FloatPointer)), ("count", ctypes.c_size_t),
                ("start", ctypes.c_size_t), ("frames", ctypes.c_size_t)]


class TapeBlock(ctypes.Structure):
    _fields_ = [
        ("unused", ctypes.c_void_p), ("channels", ctypes.POINTER(FloatPointer)),
        ("count", ctypes.c_int), ("capacity", ctypes.c_int),
        ("gain", ctypes.c_float), ("flags", ctypes.c_uint64),
    ]


def compare_wet(lib, base, rng):
    lib.rs_tape_wet_reset.argtypes = [ctypes.POINTER(Wet), ctypes.c_float, ctypes.c_float,
                                     ctypes.POINTER(WetControls)]
    lib.rs_tape_wet_reset.restype = ctypes.c_bool
    lib.rs_tape_wet_set.argtypes = [ctypes.POINTER(Wet), ctypes.POINTER(WetControls)]
    lib.rs_tape_wet_set.restype = ctypes.c_bool
    lib.rs_tape_wet_process.argtypes = [ctypes.POINTER(Wet), FloatPointer, FloatPointer, ctypes.c_size_t]
    lib.rs_tape_wet_process.restype = None

    init = ctypes.CFUNCTYPE(None, ctypes.c_void_p)(base + 0x5A6A20)
    prepare = ctypes.CFUNCTYPE(None, ctypes.c_void_p, ctypes.c_float)(base + 0x4F06E0)
    compand = ctypes.CFUNCTYPE(None, ctypes.c_void_p, ctypes.c_float, ctypes.c_float)(base + 0x5A5220)
    select_play = ctypes.CFUNCTYPE(None, ctypes.c_void_p, ctypes.c_int)(base + 0x5A53D0)
    process = ctypes.CFUNCTYPE(None, ctypes.c_void_p, ctypes.POINTER(TapeBlock))(base + 0x5A55A0)
    total = 0
    for rate in (1000, 44100, 48000, 96000, 192000, 1536000):
        state = Wet()
        controls = WetControls(1.0, 0.7, 0.5, 0.2, 0.2, 0.2, 62, 1.5)
        assert lib.rs_tape_wet_reset(ctypes.byref(state), rate, 9000, ctypes.byref(controls))
        native = ctypes.create_string_buffer(0x1098)
        init(native)
        buffers = [(ctypes.c_float * 64)() for _ in range(4)]
        native_bands = []
        for offset, channels in ((0x1010, buffers[:2]), (0x1038, buffers[2:])):
            block = TapeBlock(None, (FloatPointer * 2)(*channels), 2, 2, 1, 0)
            ctypes.memmove(ctypes.byref(native, offset), ctypes.byref(block), ctypes.sizeof(block))
            # Retain the pointer array after copying the block by value.
            native_bands.append(block)
        for offset in (0, 0x320, 0x640, 0x960):
            prepare(ctypes.byref(native, offset + 0x240), rate)
        for offset in (0xE50, 0xE68):
            struct.pack_into("<24s", native, offset, bytes(state.crossover))
        struct.pack_into("<2f", native, 0xFA4, state.dc_feed, state.dc_feedback)
        struct.pack_into("<f", native, 0xFBC, rate)
        for offset in (0xCE0, 0xD98):
            struct.pack_into("<3d", native, offset, controls.drive, controls.width, controls.saturation)
            struct.pack_into("<d", native, offset + 0x40, 0.001)
            struct.pack_into("<d", native, offset + 0x70, 0.75)
        select_play(native, 5)

        for drive, saturation, tilt in ((1.0, 0.5, 0.2), (6.309573445, 1.0, 0.6), (0.158489319, 0.2, 0)):
            controls.drive, controls.saturation, controls.tilt = drive, saturation, tilt
            assert lib.rs_tape_wet_set(ctypes.byref(state), ctypes.byref(controls))
            compand(native, controls.compand_amount, controls.comp_exp_mix)
            struct.pack_into("<2f", native, 0xFD4, state.low_gain, state.high_gain)
            struct.pack_into("<f", native, 0xFEC, controls.drive)
            for stage in range(2):
                struct.pack_into("<20s", native, 0xEE0 + stage * 0x1C, bytes(state.head.peak[stage]))
            for offset in (0xCE0, 0xD98):
                struct.pack_into("<3d", native, offset + 0x20, controls.drive, controls.width, controls.saturation)
            for block in range(32):
                samples = [(ctypes.c_float * 64)(*(rng.uniform(-1, 1) for _ in range(64)))
                           for _ in range(2)]
                port = [(ctypes.c_float * 64)(*channel) for channel in samples]
                native_block = TapeBlock(None, (FloatPointer * 2)(*samples), 2, 2, 1, 0)
                process(native, ctypes.byref(native_block))
                lib.rs_tape_wet_process(ctypes.byref(state), *port, 64)
                assert [bytes(c) for c in port] == [bytes(c) for c in samples], (
                    rate, drive, tilt, block, max(abs(a - b) for c, d in zip(port, samples) for a, b in zip(c, d))
                )
                total += 128
    print(f"Tape wet path matched native output across {total:,} samples.")


def compare_head(lib, image, base, rng):
    lib.rs_tape_head_set.argtypes = [ctypes.POINTER(TapeHead), *([ctypes.c_float] * 3)]
    lib.rs_tape_head_set.restype = ctypes.c_bool
    lib.rs_tape_head_process.argtypes = [ctypes.POINTER(TapeHead), FloatPointer, FloatPointer, ctypes.c_size_t]
    lib.rs_tape_head_process.restype = None

    libm = ctypes.CDLL("libm.so.6")
    for function in (libm.sinf, libm.cosf):
        function.argtypes = [ctypes.c_float]
        function.restype = ctypes.c_float

    @ctypes.CFUNCTYPE(ctypes.c_double, ctypes.c_float)
    def sincos_pair(angle):
        # Darwin returns the two packed float values in XMM0.
        return struct.unpack("<d", struct.pack("<2f", libm.sinf(angle), libm.cosf(angle)))[0]

    struct.pack_into("<Q", image, 0x17E7758, ctypes.cast(sincos_pair, ctypes.c_void_p).value)
    prepare = ctypes.CFUNCTYPE(None, ctypes.c_void_p, *([ctypes.c_float] * 3), ctypes.c_int)(base + 0x5128F0)
    post_solver = ctypes.CFUNCTYPE(None, ctypes.c_void_p, ctypes.POINTER(AudioBlock))(base + 0x5A98A0)
    total = 0
    for rate in (1000, 44100, 48000, 96000, 192000, 1536000):
        native = ctypes.create_string_buffer(0x1098)
        struct.pack_into("<f", native, 0xFBC, rate)
        head = TapeHead()
        for frequency, gain in ((62, 1), (80, 6), (400, -6), (62, 0)):
            assert lib.rs_tape_head_set(ctypes.byref(head), rate, frequency, gain)
            for stage, frequency_scale, gain_scale in ((0, 1, 1), (1, 2, -0.5)):
                offset = 0xEE0 + stage * 0x1C
                prepare(ctypes.byref(native, offset), frequency * frequency_scale / rate,
                        1.0, gain * gain_scale, 4)
                assert bytes(head.peak[stage]) == native.raw[offset:offset + 20], (
                    rate, frequency, gain, stage
                )
            for block in range(24):
                samples = [(ctypes.c_float * 64)(*(rng.uniform(-1, 1) for _ in range(64)))
                           for _ in range(2)]
                port = [(ctypes.c_float * 64)(*channel) for channel in samples]
                native_block = AudioBlock((FloatPointer * 2)(*samples), 2, 0, 64)
                post_solver(native, ctypes.byref(native_block))
                lib.rs_tape_head_process(ctypes.byref(head), *port, 64)
                assert [bytes(c) for c in port] == [bytes(c) for c in samples], (rate, frequency, gain, block)
                assert bytes(head.history) == native.raw[0xF18:0xF98], (rate, frequency, gain, block, "history")
                total += 128
    print(f"Tape head-bump stages matched native output and history across {total:,} samples.")


def compare_compand(lib, image, base, rng):
    lib.rs_tape_compand_reset.argtypes = [ctypes.POINTER(Compand), *([ctypes.c_float] * 3)]
    lib.rs_tape_compand_reset.restype = ctypes.c_bool
    lib.rs_tape_compand_set.argtypes = [ctypes.POINTER(Compand), ctypes.c_float, ctypes.c_float]
    lib.rs_tape_compand_set.restype = ctypes.c_bool
    lib.rs_tape_compand_process.argtypes = [ctypes.POINTER(CompandGain), ctypes.c_float]
    lib.rs_tape_compand_process.restype = ctypes.c_float
    for band_processor in (lib.rs_tape_compress, lib.rs_tape_expand):
        band_processor.argtypes = [
            ctypes.POINTER(Compand), ctypes.c_float, ctypes.POINTER(FloatPointer),
            ctypes.POINTER(FloatPointer), ctypes.c_size_t,
        ]
        band_processor.restype = None

    libm = ctypes.CDLL("libm.so.6")
    libc = ctypes.CDLL(None)
    pattern_type = ctypes.CFUNCTYPE(None, ctypes.c_void_p, ctypes.c_void_p, ctypes.c_size_t)

    @pattern_type
    def memset_pattern16(destination, pattern, size):
        ctypes.memmove(destination, ctypes.string_at(pattern, 16) * (size // 16), size)

    for offset, function in (
        (0x17E79D8, libm.expf), (0x17E8110, libm.powf), (0x17E8510, libm.tanhf),
        (0x17E7EE8, libm.log10f), (0x17E7FB8, libc.memcpy), (0x17E7FD0, memset_pattern16),
    ):
        struct.pack_into("<Q", image, offset, ctypes.cast(function, ctypes.c_void_p).value)
    init = ctypes.CFUNCTYPE(None, ctypes.c_void_p)(base + 0x5A6A20)
    prepare = ctypes.CFUNCTYPE(None, ctypes.c_void_p, ctypes.c_float)(base + 0x4F06E0)
    update = ctypes.CFUNCTYPE(None, ctypes.c_void_p, ctypes.c_float, ctypes.c_float)(base + 0x5A5220)
    process = ctypes.CFUNCTYPE(None, ctypes.c_void_p, FloatPointer)(base + 0x5AA7B0)
    stereo_type = ctypes.CFUNCTYPE(None, ctypes.c_void_p, ctypes.c_float,
                                  ctypes.POINTER(Buffer), ctypes.POINTER(Buffer))
    compress = stereo_type(base + 0x5A93A0)
    expand = stereo_type(base + 0x5A9FC0)
    offsets = (0, 0x320, 0x640, 0x960)
    total = 0
    stereo_total = 0
    for rate in (1000, 44100, 48000, 96000, 192000, 1536000):
        native = ctypes.create_string_buffer(0x1098)
        init(native)
        for offset in offsets:
            prepare(ctypes.byref(native, offset + 0x240), rate)
        port = Compand()
        assert lib.rs_tape_compand_reset(ctypes.byref(port), rate, 0.2, 0.2)
        for amount, tilt in ((0.2, 0.2), (0.4, 0.5), (0.05, 0.8), (0.4, 0), (0.4, 1), (0, 0.5)):
            update(native, amount, tilt)
            assert lib.rs_tape_compand_set(ctypes.byref(port), amount, tilt)
            for offset, gain in zip(offsets, (*port.compressor, *port.expander), strict=True):
                for field, position in (
                    ("threshold_db", 0x2B8), ("floor_db", 0x2D0), ("slope", 0x2C8),
                    ("attack", 0x264), ("release", 0x27C),
                ):
                    assert struct.pack("<f", getattr(gain, field)) == struct.pack(
                        "<f", struct.unpack_from("<f", native, offset + position)[0]
                    ), field
                for block in range(24):
                    detector = (ctypes.c_float * 64)(*(
                        rng.choice((-1, 1)) * rng.random() * 10 ** (-(block % 6))
                        for _ in range(64)
                    ))
                    actual = (ctypes.c_float * 64)(*(
                        lib.rs_tape_compand_process(ctypes.byref(gain), sample) for sample in detector
                    ))
                    process(ctypes.byref(native, offset), detector)
                    assert bytes(actual) == bytes(detector), (rate, amount, tilt, offset, block)
                    assert struct.pack("<f", gain.envelope) == native.raw[offset + 0x244:offset + 0x248], (
                        rate, amount, tilt, offset, block, "envelope"
                    )
                    total += 64
            for native_stereo, port_stereo in ((compress, lib.rs_tape_compress), (expand, lib.rs_tape_expand)):
                for block in range(24):
                    drive = (0.158489319, 1.0, 6.309573445)[block % 3]
                    channels = [(ctypes.c_float * 64)(*(
                        rng.uniform(-1, 1) * 10 ** (-(block % 6)) for _ in range(64)
                    )) for _ in range(4)]
                    port_channels = [(ctypes.c_float * 64)(*channel) for channel in channels]
                    low = Buffer(None, (FloatPointer * 2)(*channels[:2]))
                    high = Buffer(None, (FloatPointer * 2)(*channels[2:]))
                    native_stereo(native, drive, ctypes.byref(high), ctypes.byref(low))
                    port_stereo(ctypes.byref(port), drive,
                                (FloatPointer * 2)(*port_channels[:2]),
                                (FloatPointer * 2)(*port_channels[2:]), 64)
                    assert [bytes(c) for c in port_channels] == [bytes(c) for c in channels], (
                        rate, amount, tilt, block, port_stereo.__name__
                    )
                    stereo_total += 256
    print(f"Tape compander matched native gain across {total:,} samples.")
    print(f"Tape compression and expansion matched native stereo output across {stereo_total:,} samples.")
    return memset_pattern16


def compare_crossover(lib, image, base, rng):
    lib.rs_tape_crossover_prepare.argtypes = [ctypes.POINTER(Crossover), ctypes.c_float, ctypes.c_float]
    lib.rs_tape_crossover_prepare.restype = ctypes.c_bool
    lib.rs_tape_crossover_split.argtypes = [
        ctypes.POINTER(Crossover), ctypes.POINTER(History), ctypes.c_float, FloatPointer, FloatPointer,
    ]
    lib.rs_tape_crossover_split.restype = None
    lib.rs_tape_phase_process.argtypes = [
        ctypes.POINTER(Crossover), ctypes.POINTER(PhaseHistory), FloatPointer, FloatPointer, ctypes.c_size_t,
    ]
    lib.rs_tape_phase_process.restype = None

    libm = ctypes.CDLL("libm.so.6")
    struct.pack_into("<Q", image, 0x17E84F8, ctypes.cast(libm.tan, ctypes.c_void_p).value)
    setup = ctypes.CFUNCTYPE(None, ctypes.c_void_p, ctypes.c_float, ctypes.c_float)(base + 0x513030)
    split = ctypes.CFUNCTYPE(None, ctypes.c_void_p, *([ctypes.POINTER(Buffer)] * 3))(base + 0x5A8F20)
    phase = ctypes.CFUNCTYPE(None, ctypes.c_void_p, ctypes.POINTER(Buffer))(base + 0x5AA570)
    total = 0
    for rate in (1000, 44100, 48000, 96000, 192000, 1536000):
        for cutoff in (20, 9000, 20000):
            c, history = Crossover(), PhaseHistory()
            assert lib.rs_tape_crossover_prepare(ctypes.byref(c), rate, cutoff)
            reference = ctypes.create_string_buffer(0x1080)
            bounded_cutoff = min(cutoff, ctypes.c_float(rate / ctypes.c_float(2.01).value).value)
            for offset in (0xE50, 0xE68):
                setup(ctypes.byref(reference, offset), bounded_cutoff, rate)
                assert bytes(c) == reference.raw[offset:offset + 24], (rate, cutoff, "coefficients")
            reference[0x1008] = b"\x01"
            reference_split = ctypes.create_string_buffer(reference.raw, len(reference))
            split_history = (History * 2)()
            for block in range(32):
                original = [(ctypes.c_float * 64)(*(rng.uniform(-1, 1) for _ in range(64)))
                            for _ in range(2)]
                low = [(ctypes.c_float * 64)() for _ in range(2)]
                high = [(ctypes.c_float * 64)() for _ in range(2)]
                native_input = Buffer(None, (FloatPointer * 2)(*original))
                native_low = Buffer(None, (FloatPointer * 2)(*low))
                native_high = Buffer(None, (FloatPointer * 2)(*high))
                split(reference_split, ctypes.byref(native_input), ctypes.byref(native_low), ctypes.byref(native_high))
                for channel in range(2):
                    for i, sample in enumerate(original[channel]):
                        actual_low, actual_high = ctypes.c_float(), ctypes.c_float()
                        lib.rs_tape_crossover_split(ctypes.byref(c), ctypes.byref(split_history[channel]), sample,
                                                    ctypes.byref(actual_low), ctypes.byref(actual_high))
                        assert struct.pack("<2f", actual_low.value, actual_high.value) == (
                            struct.pack("<2f", low[channel][i], high[channel][i])
                        ), (rate, cutoff, block, channel, i, "split")
                port = [(ctypes.c_float * 64)(*channel) for channel in original]
                phase(reference, ctypes.byref(native_input))
                lib.rs_tape_phase_process(ctypes.byref(c), ctypes.byref(history), *port, 64)
                assert [bytes(c) for c in port] == [bytes(c) for c in original], (rate, cutoff, block, "phase")
                total += 128
    print(f"Tape crossover and phase compensation matched native output across {total:,} samples each.")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--reference", type=Path, required=True, help="Local v2.0.1 x86_64 Mach-O slice")
    parser.add_argument("--library", type=Path, default=Path("build-release/libretro_dsp.so"))
    args = parser.parse_args()
    if platform.system() != "Linux" or platform.machine() != "x86_64":
        parser.error("this isolated comparison requires Linux x86_64")
    data = args.reference.read_bytes()
    if hashlib.sha256(data).hexdigest() != REFERENCE_SHA256:
        parser.error("reference digest differs from the inspected v2.0.1 slice")

    lib = ctypes.CDLL(str(args.library.resolve()))
    lib.rs_tape_play_reset.argtypes = [ctypes.POINTER(Play), ctypes.POINTER(Controls), ctypes.c_double]
    lib.rs_tape_play_reset.restype = ctypes.c_bool
    lib.rs_tape_play_set.argtypes = [ctypes.POINTER(Play), ctypes.POINTER(Controls)]
    lib.rs_tape_play_set.restype = ctypes.c_bool
    lib.rs_tape_play_process.argtypes = [ctypes.POINTER(Play), ctypes.c_double]
    lib.rs_tape_play_process.restype = ctypes.c_double

    # These three routines and their read-only constants are in the __TEXT
    # segment, whose file offsets match its virtual addresses in the pinned slice.
    # Only the solver setup, dispatcher and Play leaf execute. No plugin loads.
    image = mmap.mmap(-1, len(data), prot=mmap.PROT_READ | mmap.PROT_WRITE | mmap.PROT_EXEC)
    image.write(data)
    base = ctypes.addressof(ctypes.c_ubyte.from_buffer(image))
    select_play = ctypes.CFUNCTYPE(None, ctypes.c_void_p, ctypes.c_int)(base + 0x5A53D0)
    native_process = ctypes.CFUNCTYPE(ctypes.c_double, ctypes.c_void_p, ctypes.c_double, ctypes.c_double)(
        base + 0x5AD0C0
    )
    rng = random.Random(20261201)
    total = 0
    for drive in (0.158489319, 1.0, 6.309573445):
        for width in (0.0, 0.7, 1.0):
            for saturation in (0.0, 0.5, 1.0):
                for alpha in (0.5, 0.75, 1.0):
                    controls = Controls(drive, width, saturation)
                    port = Play()
                    assert lib.rs_tape_play_reset(ctypes.byref(port), ctypes.byref(controls), alpha)
                    block = ctypes.create_string_buffer(0x1080)
                    # The stock dispatcher uses identical channel layouts.
                    # Initialize both control sets so selector setup can run.
                    for offset in (0xCE0, 0xD98):
                        struct.pack_into("<3d", block, offset, drive, width, saturation)
                        struct.pack_into("<3d", block, offset + 0x20, drive, width, saturation)
                        struct.pack_into("<d", block, offset + 0x40, 0.001)
                        struct.pack_into("<d", block, offset + 0x58, ctypes.c_float(0.0016).value)
                        struct.pack_into("<d", block, offset + 0x70, alpha)
                    select_play(block, 5)
                    native = ctypes.byref(block, 0xCE0)
                    for i in range(4096):
                        if i in (512, 2048):
                            updated = Controls(1 / drive, 1 - width, 1 - saturation) if i == 512 else controls
                            assert lib.rs_tape_play_set(ctypes.byref(port), ctypes.byref(updated))
                            struct.pack_into("<3d", block, 0xD00, updated.drive, updated.width, updated.saturation)
                        sample = 0
                        if i < 3072:
                            sample = rng.uniform(-4, 4) if i % 3 == 0 else math.sin(i * 0.023)
                        expected = native_process(native, sample, 1 / 48000)
                        actual = lib.rs_tape_play_process(ctypes.byref(port), sample)
                        assert struct.pack("<d", actual) == struct.pack("<d", expected), (
                            drive, width, saturation, alpha, i, expected, actual,
                        )
                        assert struct.pack("<4d", port.field, port.derivative, port.magnetization, port.anhysteretic) == (
                            block.raw[0xD70:0xD78] + block.raw[0xD80:0xD88] +
                            block.raw[0xD68:0xD70] + block.raw[0xD88:0xD90]
                        )
                        total += 1
    print(f"Play solver matched native output and history bit for bit across {total:,} samples.")
    compare_crossover(lib, image, base, rng)
    pattern_callback = compare_compand(lib, image, base, rng)
    compare_head(lib, image, base, rng)
    compare_wet(lib, base, rng)
    image.close()
    del pattern_callback


if __name__ == "__main__":
    main()
