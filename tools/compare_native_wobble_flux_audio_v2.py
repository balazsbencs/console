#!/usr/bin/env python3
"""Compose native v2 NoiseGen Drive and Wobbler audio with settled targets."""
import argparse
import ctypes as C
import json
import math
from itertools import product
from pathlib import Path
import struct
from compare_native_digital_preamp import SHA256
from compare_native_wobble_flux_v2 import Bank, Controls, Targets
from compare_native_wobble_audio_v2 import Params, Transport, Wave
from native_wobble_v2_probe import NativeWobbleV2
from compare_native_wobble_focus import Focus, NativeFocus


class Drive:
    def __init__(self, native, seed_offset):
        self.native = native
        self.handler = C.create_string_buffer(0x15030)
        self.store, self.table = C.create_string_buffer(8), C.create_string_buffer(0x40)
        struct.pack_into('<Q', self.store, 0, C.addressof(self.table))
        struct.pack_into('<Q', self.handler, 0x10, C.addressof(self.store))
        self.values = {}
        self.getter = C.CFUNCTYPE(C.c_float, C.c_void_p, C.c_int)(lambda _, key: self.values[key])
        def write(_, key, value): self.values[key] = value
        self.setter = C.CFUNCTYPE(None, C.c_void_p, C.c_int, C.c_float)(write)
        struct.pack_into('<Q', self.table, 0x38, C.cast(self.getter, C.c_void_p).value)
        struct.pack_into('<Q', self.table, 0x30, C.cast(self.setter, C.c_void_p).value)
        libm = C.CDLL('libm.so.6')
        stub = 0x14e44f2
        slot = stub + 6 + struct.unpack_from('<i', native.image, stub + 2)[0]
        struct.pack_into('<Q', native.image, slot, C.cast(libm.powf, C.c_void_p).value)
        self.reset = C.CFUNCTYPE(None, C.c_void_p, C.c_int32)(native.base + 0x513100)
        self.drive = C.CFUNCTYPE(None, C.c_void_p, C.c_float)(native.base + 0x3b39b0)
        for i, seed in enumerate((3, 4, 5, 6, 19, 20)):
            off, key = 0x20 + i * 0x70, 10 + i * 10
            struct.pack_into('<6i', self.handler, off, key, key + 1, key + 4, key + 3, key + 2, -1)
            struct.pack_into('<i', self.handler, off + 0x20, seed + seed_offset)
            struct.pack_into('<i', self.handler, off + 0x60, ord('O'))
            struct.pack_into('<Q', self.handler, off + 0x68, C.addressof(self.handler) + off + 0x70 if i < 5 else 0)
            self.reset(C.addressof(self.handler) + off + 0x28, seed + seed_offset)
        struct.pack_into('<Q', self.handler, 0x15020, C.addressof(self.handler) + 0x20)

    def tick(self, gains, fs):
        settings = ((.43783780, .90, .9054), (.51339286565781, .79464286565781, .79464286565781),
                    (.11607142537832, .48214286565781, .13839285075665), (.43783, .8324, .986486),
                    (.51339286565781, .79464286565781, .79464286565781),
                    (.11607142537832, .48214286565781, .13839285075665))
        for i, (chaos, smooth, decay) in enumerate(settings):
            key = 10 + i * 10
            self.values.update({key: gains[i], key + 1: C.c_float(chaos).value,
                                key + 2: C.c_float(smooth).value, key + 3: C.c_float(decay).value})
            struct.pack_into('<f', self.handler, 0x20 + i * 0x70 + 0x24, -1)
        self.drive(self.handler, fs / 64)


def compare(binary, library, transitions=False, silence=False, focus=False):
    lib = C.CDLL(str(library.resolve()))
    lib.retro_wobble_create.restype = C.c_void_p
    lib.retro_scale_fit3.argtypes = [C.c_float] * 4
    lib.retro_scale_fit3.restype = C.c_float
    for name in ('retro_wobble_prepare',): getattr(lib, name).argtypes = [C.c_void_p, C.c_float]
    lib.retro_wobble_set_input_activity.argtypes = [C.c_void_p, C.c_int]
    lib.retro_wobble_set_v2_controls.argtypes = [C.c_void_p, C.c_int]
    lib.retro_wobble_set.argtypes = [C.c_void_p, C.POINTER(Params)]
    lib.retro_wobble_set_waveform.argtypes = [C.c_void_p, C.POINTER(Wave)]
    lib.retro_wobble_set_transport.argtypes = [C.c_void_p, C.POINTER(Transport)]
    lib.retro_wobble_process.argtypes = [C.c_void_p] + [C.POINTER(C.c_float)] * 4 + [C.c_size_t]
    lib.retro_wobble_destroy.argtypes = [C.c_void_p]
    lib.rs_wobble_flux_v2_reset.argtypes = [C.POINTER(Bank), C.c_int32]
    lib.rs_wobble_flux_v2_gains.argtypes = [C.POINTER(Controls), C.POINTER(C.c_float)]
    lib.rs_wobble_flux_v2_tick.argtypes = [C.POINTER(Bank), C.c_float, C.POINTER(C.c_float)]
    lib.rs_wobble_flux_v2_apply.argtypes = [C.POINTER(Bank), C.POINTER(Controls), C.POINTER(Targets)]
    if focus:
        lib.retro_wobble_focus_prepare.argtypes = [C.POINTER(Focus), C.c_float]
        lib.retro_wobble_focus_set.argtypes = [C.POINTER(Focus), C.c_float, C.c_float]
        lib.retro_wobble_focus_process.argtypes = [C.POINTER(Focus)] + [C.POINTER(C.c_float)] * 4 + [C.c_int]
    samples = ticks = cases = held_blocks = 0
    for fs in (32000, 44100, 48000, 88200, 96000, 176400, 192000):
        for seed_offset, synced, zero_wow in product((0, 100),
                (True, False) if transitions or silence or focus else (True,),
                (False, True) if silence else (False,)):
            native = NativeWobbleV2(binary, fs); native.align_initial_state(); native.f32(0x1bc, .6)
            native.state[0x13f4] = b'\x00'  # exercise original processing restart
            if focus:
                native_focus = NativeFocus(native.base, fs)
                port_focus = Focus(); assert lib.retro_wobble_focus_prepare(C.byref(port_focus), fs)
            drive = Drive(native, seed_offset)
            bank = Bank(); assert lib.rs_wobble_flux_v2_reset(C.byref(bank), seed_offset)
            core = lib.retro_wobble_create(); assert lib.retro_wobble_set_v2_controls(core, 1)
            assert lib.retro_wobble_prepare(core, fs)
            transport = Transport(3, (C.c_float * 2)(.5, .03125), 127, 0, .5)
            if synced:
                assert lib.retro_wobble_set_transport(core, C.byref(transport))
            else:
                native.f32(0x530, 0); native.f32(0x650, 0)
                native.f32(0x360, lib.retro_scale_fit3(C.c_float(.2), .1, 4, 1))
                native.f32(0x448, lib.retro_scale_fit3(C.c_float(.294), 6, 20, 10))
            native.f32(0x568, .5); native.f32(0x12f0, 127)
            for tick in range(256):
                enabled = not transitions or not (32 <= tick < 36 or 64 <= tick < 88 or 96 <= tick < 103 or 108 <= tick < 112 or 144 <= tick < 176)
                active = not silence or not (32 <= tick < 36 or 64 <= tick < 208)
                assert lib.retro_wobble_set_input_activity(core, int(active))
                controls = Controls(.8, .75, .6 + .3 * math.sin(tick * .1), 1 if zero_wow else .5,
                                    .5 + .2 * math.sin(tick * .03), .5, int(enabled), int(seed_offset == 100), 1)
                gains = (C.c_float * 6)()
                assert lib.rs_wobble_flux_v2_gains(C.byref(controls), gains)
                drive.tick(gains, fs)
                assert lib.rs_wobble_flux_v2_tick(C.byref(bank), fs, gains)
                for i in range(6):
                    offset = 0x20 + i * 0x70 + 0x28
                    assert bytes(bank.generator[i]) == drive.handler.raw[offset:offset + 40]
                    assert struct.pack('<f', bank.output[i]) == struct.pack('<f', drive.values[14 + i * 10])
                target = Targets(); assert lib.rs_wobble_flux_v2_apply(C.byref(bank), C.byref(controls), C.byref(target))
                params = Params(target.depth_normalized[0], target.depth_normalized[1], .2, .294,
                                target.stereo_phase, .65, target.lfo_noise, target.noise_scale, target.dsp_enabled)
                assert lib.retro_wobble_set(core, C.byref(params))
                wave = Wave(); wave.shape[:] = (1, 2)
                for c in range(2):
                    wave.warp[c][:] = (target.warp[c], target.warp[c]); wave.morph[c][:] = (target.morph[c], target.morph[c])
                assert lib.retro_wobble_set_waveform(core, C.byref(wave))
                for offset, value in ((0x158, target.dsp_enabled), (0x190, target.depth_physical[0]), (0x278, target.depth_physical[1]),
                                      (0x770, target.stereo_phase), (0x818, .65), (0x7a8, target.lfo_noise),
                                      (0x7e0, target.noise_scale), (0x850, 1), (0x888, 2), (0x1000, controls.stereo)):
                    native.f32(offset, value)
                # Native model stores physical (uninverted) Warp after its
                # normalized metadata mapping. Recover it from the supplied model target.
                for c, woffs, moffs in ((0, (0x8c0, 0x9a8), (0xa90, 0xb78)), (1, (0xc60, 0xd48), (0xe30, 0xf18))):
                    for offset in woffs: native.f32(offset, 1 - target.warp[c])
                    for offset in moffs: native.f32(offset, target.morph[c])
                left = [math.sin((tick * 64 + i) * .071) * .5 for i in range(64)]
                right = [math.cos((tick * 64 + i) * .053) * .4 for i in range(64)]
                if not active: left = right = [0] * 64
                inputs = [(C.c_float * 64)(*x) for x in (left, right)]
                band_active = active
                if focus:
                    frequencies = {0: (20, 20000), 8: (150, 8000), 16: (8000, 250), 24: (20, 20000),
                                   48: (500, 3000), 216: (20, 20000), 240: (1000, 1000)}
                    if tick in frequencies:
                        low, high = frequencies[tick]; native_focus.set(low, high)
                        assert lib.retro_wobble_focus_set(C.byref(port_focus), low, high)
                    native_band, native_remainder, band_active = native_focus.process(left, right, active)
                    port_remainder = [(C.c_float * 64)() for _ in range(2)]
                    assert lib.retro_wobble_focus_process(C.byref(port_focus), *inputs, *port_remainder, active) == band_active
                    for c in range(2):
                        assert bytes(inputs[c]) == bytes(native_band[c])
                    left, right = native_band
                    assert lib.retro_wobble_set_input_activity(core, int(band_active))
                hold = not band_active and native.state.raw[0x13f4] != 0 and struct.unpack_from('<i', native.state, 0x1408)[0] == 0
                def retained():
                    return tuple(native.state.raw[o:o + size] for o, size in (
                        (0x1424, 4), (0x1434, 4), (0x14b8, 4), (0x14e8, 4),
                        (0x1518, 4), (0x1548, 4), (0x1560, 16)))
                before = retained() if hold else None
                expected = native.process(left, right, tick * 64 * (.5 * C.c_float(1 / fs).value), activity=int(band_active))
                if hold:
                    assert retained() == before
                    held_blocks += 1
                output = [(C.c_float * 64)() for _ in range(2)]
                lib.retro_wobble_process(core, *inputs, *output, 64)
                for c in range(2):
                    for i in range(64):
                        if focus:
                            expected[c][i] = C.c_float(expected[c][i] + native_remainder[c][i]).value
                            output[c][i] += port_remainder[c][i]
                        assert struct.pack('<f', output[c][i]) == struct.pack('<f', expected[c][i]), (fs, seed_offset, synced, tick, c, i, output[c][i], expected[c][i])
                        samples += 1
                ticks += 1
            lib.retro_wobble_destroy(core); native.image.close(); cases += 1
    return dict(binary_sha256=SHA256, cases=cases, ticks=ticks, held_blocks=held_blocks, compared_audio_samples=samples,
                bitwise_equal=True, disable_reenable_transitions=transitions, silence_transitions=silence, focus_composition=focus, limits='Native Drive and Wobbler with supplied resource-equation targets and explicit initial history; original virtual smoother reset runs on processing restart. Transition mode covers short and complete disable intervals, reversals during re-enable, zero-gain generator advancement and restart after skipped blocks. Silence mode supplies context activity, covers interrupted and exhausted tails plus zero-Wow/nonzero-Flutter gating, and verifies native ring positions, oscillator phases and delay-filter histories freeze after exhaustion. Focus mode executes original HP6/LP6 leaves and Wobbler then adds the complement using the resource-declared routing; input activity is supplied explicitly. Original cContainer pull graph, relation scheduler, constructor, activity detector, outer host lifecycle and CLAP macro integration excluded.')


if __name__ == '__main__':
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument('--focus', action='store_true'); p.add_argument('--silence', action='store_true'); p.add_argument('--transitions', action='store_true'); p.add_argument('binary', type=Path); p.add_argument('library', type=Path); p.add_argument('--output', type=Path)
    args = p.parse_args(); report = json.dumps(compare(args.binary, args.library, args.transitions, args.silence, args.focus), indent=2) + '\n'
    if args.output: args.output.write_text(report)
    print(report, end='')
