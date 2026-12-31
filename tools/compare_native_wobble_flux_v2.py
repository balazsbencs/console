#!/usr/bin/env python3
"""Compare six declared v2 Wobble NoiseGen streams with the original Drive."""
import argparse
import ctypes as C
import hashlib
import json
import mmap
from pathlib import Path
import platform
import random
import struct
from compare_native_digital_preamp import SHA256


class Bank(C.Structure):
    _fields_ = [('generator', (C.c_ubyte * 40) * 6), ('output', C.c_float * 6)]


class Controls(C.Structure):
    _fields_ = [(name, C.c_float) for name in ('magnitude', 'flux', 'amount', 'balance', 'warp', 'morph')] + [(name, C.c_int) for name in ('module_enabled', 'stereo', 'feedback_gate')]


class Targets(C.Structure):
    _fields_ = [('depth_normalized', C.c_float * 2), ('depth_physical', C.c_float * 2),
                ('lfo_noise', C.c_float), ('noise_scale', C.c_float), ('warp', C.c_float * 2),
                ('morph', C.c_float * 2), ('stereo_phase', C.c_float), ('dsp_enabled', C.c_int)]


f = lambda x: C.c_float(x).value

def fit3(x, low, high, middle):
    width = f(high - low); k = f(f(middle - low) / width)
    denominator = f(f(f(f(k + k) - 1) * x) + 1)
    denominator = f(denominator - k)
    return f(f(f(f(x * k) / denominator) * width) + low)


def compare(binary, library):
    if platform.system() != 'Linux' or platform.machine() != 'x86_64':
        raise RuntimeError('Probe requires Linux x86_64')
    data = binary.read_bytes()
    if hashlib.sha256(data).hexdigest() != SHA256:
        raise ValueError('Reference hash mismatch')
    image = mmap.mmap(-1, len(data), prot=7)
    image.write(data); base = C.addressof(C.c_char.from_buffer(image))
    libm = C.CDLL('libm.so.6')
    for stub, name in ((0x14e3f88, 'expf'), (0x14e44f2, 'powf')):
        slot = stub + 6 + struct.unpack_from('<i', data, stub + 2)[0]
        struct.pack_into('<Q', image, slot, C.cast(getattr(libm, name), C.c_void_p).value)
    reset = C.CFUNCTYPE(None, C.c_void_p, C.c_int32)(base + 0x513100)
    drive = C.CFUNCTYPE(None, C.c_void_p, C.c_float)(base + 0x3b39b0)
    lib = C.CDLL(str(library.resolve()))
    lib.rs_wobble_flux_v2_reset.argtypes = [C.POINTER(Bank), C.c_int32]
    lib.rs_wobble_flux_v2_tick.argtypes = [C.POINTER(Bank), C.c_float, C.POINTER(C.c_float)]
    lib.rs_wobble_flux_v2_gains.argtypes = [C.POINTER(Controls), C.POINTER(C.c_float)]
    lib.rs_wobble_flux_v2_apply.argtypes = [C.POINTER(Bank), C.POINTER(Controls), C.POINTER(Targets)]
    seeds = (3, 4, 5, 6, 19, 20)
    chaos = (.43783780, .51339286565781, .11607142537832, .43783, .51339286565781, .11607142537832)
    smooth = (.90, .79464286565781, .48214286565781, .8324, .79464286565781, .48214286565781)
    decay = (.9054, .79464286565781, .13839285075665, .986486, .79464286565781, .13839285075665)
    ticks = resets = 0
    rates = (32000, 44100, 48000, 88200, 96000, 176400, 192000)
    for fs in rates:
        for seed_offset in (0, 100):
            handler = C.create_string_buffer(0x15030)
            store, table = C.create_string_buffer(8), C.create_string_buffer(0x40)
            struct.pack_into('<Q', store, 0, C.addressof(table))
            struct.pack_into('<Q', handler, 0x10, C.addressof(store))
            values = {}
            getter = C.CFUNCTYPE(C.c_float, C.c_void_p, C.c_int)(lambda _, key: values[key])
            def write(_, key, value): values[key] = value
            setter = C.CFUNCTYPE(None, C.c_void_p, C.c_int, C.c_float)(write)
            struct.pack_into('<Q', table, 0x38, C.cast(getter, C.c_void_p).value)
            struct.pack_into('<Q', table, 0x30, C.cast(setter, C.c_void_p).value)
            for i, seed in enumerate(seeds):
                off, key = 0x20 + i * 0x70, 10 + i * 10
                struct.pack_into('<6i', handler, off, key, key + 1, key + 4, key + 3, key + 2, -1)
                struct.pack_into('<i', handler, off + 0x20, seed + seed_offset)
                struct.pack_into('<i', handler, off + 0x60, ord('O'))
                struct.pack_into('<Q', handler, off + 0x68, C.addressof(handler) + off + 0x70 if i < 5 else 0)
                reset(C.addressof(handler) + off + 0x28, seed + seed_offset)
            struct.pack_into('<Q', handler, 0x15020, C.addressof(handler) + 0x20)
            bank = Bank(); assert lib.rs_wobble_flux_v2_reset(C.byref(bank), seed_offset)
            rng = random.Random(fs + seed_offset)
            for tick in range(512):
                controls = Controls(*(rng.random() for _ in range(6)), int(tick % 11 != 0), int(tick % 3 != 0), int(tick % 13 != 0))
                if tick % 17 == 0: controls.amount = 0
                if tick % 19 == 0: controls.magnitude = 0
                gains = (C.c_float * 6)()
                assert lib.rs_wobble_flux_v2_gains(C.byref(controls), gains)
                k = f(.99)
                denominator = f(f(f(f(k + k) - 1) * controls.amount) + 1)
                denominator = f(denominator - k)
                curved = f(f(controls.amount * k) / denominator)
                scaled = f(f(controls.magnitude * controls.flux) * curved)
                gate = int(controls.module_enabled and f(controls.amount * controls.magnitude) > 0 and controls.feedback_gate)
                expected_gains = [f(f(scaled * f(w)) * gate) for w in (.18918, .14107142388821, .12499998509884, .2)]
                expected_gains += [f(expected_gains[1] * controls.stereo), f(expected_gains[2] * controls.stereo)]
                assert bytes(gains) == struct.pack('<6f', *expected_gains)
                for i in range(6):
                    key, off = 10 + i * 10, 0x20 + i * 0x70
                    values.update({key: gains[i], key + 1: C.c_float(chaos[i]).value,
                                   key + 2: C.c_float(smooth[i]).value, key + 3: C.c_float(decay[i]).value})
                    struct.pack_into('<f', handler, off + 0x24, -1)
                if tick in (61, 173, 399):
                    assert lib.rs_wobble_flux_v2_reset(C.byref(bank), seed_offset)
                    for i in range(6): handler[0x20 + i * 0x70 + 0x1c] = b'\x01'
                    resets += 1
                drive(handler, fs / 64)
                assert lib.rs_wobble_flux_v2_tick(C.byref(bank), fs, gains)
                for i in range(6):
                    off = 0x20 + i * 0x70 + 0x28
                    assert bytes(bank.generator[i]) == handler.raw[off:off + 40], (fs, seed_offset, tick, i, 'state')
                    assert struct.pack('<f', bank.output[i]) == struct.pack('<f', values[14 + i * 10]), (fs, seed_offset, tick, i, 'output')
                target = Targets()
                assert lib.rs_wobble_flux_v2_apply(C.byref(bank), C.byref(controls), C.byref(target))
                # Independent resource-equation evaluation using native Drive outputs.
                noise = [values[14 + i * 10] for i in range(6)]
                wow = 1 if controls.balance < .5 else f(f(1 - controls.balance) * 2)
                flutter = 1 if controls.balance > .5 else f(controls.balance * 2)
                amount = f(controls.amount * controls.magnitude)
                dn = [f(wow * amount), f(min(1, max(0, f(noise[3] + 1))) * f(flutter * amount))]
                physical = [fit3(dn[0], 0, f(.6), f(.12)), fit3(dn[1], 0, f(.15), f(.03))]
                warps, morphs = [], []
                for c in range(2):
                    wi, mi = (4, 5) if c and controls.stereo else (1, 2)
                    normalized = min(1, max(0, f(controls.warp + noise[wi])))
                    warps.append(f(1 - f(f(f(.98) * normalized) + f(.01))))
                    morphs.append(min(1, max(0, f(controls.morph + noise[mi]))))
                expected = dn + physical + [min(1, max(-1, f(0.0 + noise[0]))), f(scaled * wow)] + warps + morphs + [f(controls.stereo * f(.4))]
                assert bytes(target)[:44] == struct.pack('<11f', *expected), (fs, seed_offset, tick, 'targets', struct.unpack('<11f', bytes(target)[:44]), expected)
                assert target.dsp_enabled == gate
                ticks += 1
    image.close()
    return dict(binary_sha256=SHA256, sample_rates=list(rates), seeds=list(seeds),
                seed_offsets=[0, 100], ticks=ticks, generator_values=ticks * 6, soft_resets=resets,
                bitwise_state_and_output_equal=True,
                resource_gain_and_target_cases=ticks, limits='Original six-node Drive loop with declared constants/seeds. Gated gains and targets checked against independent resource equations using native outputs. ModelStore notifications and audio/CLAP composition remain excluded.')


if __name__ == '__main__':
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument('binary', type=Path); p.add_argument('library', type=Path)
    p.add_argument('--output', type=Path); args = p.parse_args()
    report = json.dumps(compare(args.binary, args.library), indent=2) + '\n'
    if args.output: args.output.write_text(report)
    print(report, end='')
