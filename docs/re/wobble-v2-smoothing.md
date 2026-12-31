# Wobble v2 control smoothing recovery

The isolated control smoother is now ported to C and native-tested. It is
partly wired into the synced Shapes audio path; see
[synced integration](wobble-v2-synced-audio.md). Target SHA-256:
`6d74a315f4ccb55ce5aafb100586718a4b2283443a635475e7c43909f7a34f02`.
The saved REA/Ghidra process evidence is
`ev_905af02e05fcf8f2050680277c0f489b9c316341bed832924eb8abc2c596d464`
in `analysis/toolchain/v2-wobble-process-rea.json`.
Direct binary disassembly of prepare at `0x5d700a`–`0x5d7326`
is saved as `analysis/toolchain/v2-wobble-smoothing-prepare.asm`.

## Preparation and recurrence

Prepare assigns fourteen 20-byte smoother objects from `0x15b8` through
`0x16bc`. Each contains threshold, current scaled value, feed, maximum step,
and an initial-value flag, in that order. All receive threshold
`0.016383999958634377f` (bits `0x3c8637bd`). With sample rate `fs` in xmm4,
`0x5d70b1`–`0x5d7115` computes, preserving float operation order:

```c
max_step = ((4.999999873689376e-06f * fs) * 0.015625f) * 16384.0f;
feed = 1.0f - expf((-3.1415927410125732f * max_step)
                   / 0.0010000000474974513f);
```

The call at `0x5d70ef` reaches stub `0x14e3f88`, whose RIP-relative slot is
`0x17e79d8`; the saved lazy-bind table identifies `_expf`. This closes the
interrupted import-identification question. The preceding 10 Hz filter uses
the same expf stub, but has separate coefficients and state.

The process initializes a smoother directly to its scaled target on its first
use. Subsequent unequal targets compute `delta = (target - value) * feed`,
extract sign, and compare the positive distance with threshold. A distance
strictly below threshold snaps to target. Otherwise the value advances by
`sign * min(distance, max_step)`. Values are scaled by 16384 on entry and
by `6.103515625e-05f` on exit. This is a bounded exponential step per process
control update; it must not be substituted with a per-sample one-pole filter.
Exact original update cadence remains pending.

## Waveform controls in the process evidence

The eight additional smoothers carry separate Wow/Flutter values per channel.
Offsets below are byte offsets in the original block, not public C API fields.
The input offsets follow the `param_1 + N` expressions in REA (N times eight).

| Control | Left input | Right input | Left smoother value | Right smoother value |
| --- | --- | --- | --- | --- |
| Wow Warp | 0x8c0 | 0xc60 | 0x1634 | 0x1684 |
| Flutter Warp | 0x9a8 | 0xd48 | 0x1648 | 0x1698 |
| Wow Morph | 0xa90 | 0xe30 | 0x165c | 0x16ac |
| Flutter Morph | 0xb78 | 0xf18 | 0x1670 | 0x16c0 |

Warp targets are `(1 - model_value) * 16384`; Morph targets are
`model_value * 16384`. The right channel selects its separate model inputs
only when the value at model object `0x1000` is at least 0.5; otherwise it
uses the left inputs. Constructor strings identify the corresponding control
as StereoFlux. The right smoothers remain independent even when sharing inputs.

Reset helper `0x5d7360` sets all fourteen initial flags only when byte `0x13f4`
is nonzero. Separate reset paths at `0x5d73e0` and `0x5d7590` clear the delay
filter history, set four phase-related fields to 0.75, and reinitialize the
stereo smoother flag. Their full host lifecycle is not yet established.

## Reproduction and next implementation boundary

Run `python3 tools/inspect_wobble_v2_smoothing.py BINARY --output REPORT`.
The helper rejects a different binary hash and extracts the constants and
smoother offsets into [the saved report](wobble-v2-smoothing-layout.json).
It does not execute the plugin or establish runtime equivalence.

Next recover the complete depth/rate/tempo targets and update cadence, then
compose these fourteen histories with the v2 delay loop and compare native
transitions before exposing a full v2 engine switch. The existing optional
waveform API takes physical Warp values and deliberately retains legacy
smoothing. Its behavior should not change merely because v2 inverts its model
input before the waveform callback.

## Isolated C implementation and native transition comparison

`src/dsp/wobble_smooth.c` provides prepare, reset and tick operations. Prepare
updates coefficients while retaining history; reset marks the next tick to
snap to its target. The caller supplies finite positive sample rates and
finite targets. The helper allocates no memory and uses no host facilities.
It is compiled into the shared DSP library for comparison; existing CLAP
rendering retains its earlier behavior.

`tools/compare_native_wobble_smoothing_v2.py` maps the hash-pinned reference
and executes the original coefficient instructions at `0x5d70ac` and first
Warp smoother at `0x5d7793`, including its distant transition branch at
`0x5d8bce`. Synthetic ABI wrappers provide registers and scratch space; two
exit patches terminate the isolated fragments. The expf import points to
Linux libm. No original constructor or macOS plugin host is executed.

Coefficient fields match exactly at 32/44.1/48/88.2/96/176.4/192 kHz.
Another 28,868 ticks match threshold, value, feed, maximum step and initial
flag bytes exactly, covering repeated/random targets, increasing/decreasing
transitions, resets and additional supplied coefficient/step combinations.
See [validation report](wobble-v2-smoothing-validation.json). This establishes
the isolated arithmetic, not full v2 Wobble audio or model lifecycle parity.

Reproduce after building the shared DSP library:

```sh
python3 tools/compare_native_wobble_smoothing_v2.py BINARY build-release/libretro_dsp.so --output REPORT
```

## Eight-control shape layer

`retro_wobble_shape_smooth` now holds separate Wow/Flutter Warp and Morph
histories for both channels. Its tick API receives normalized model values,
inverts Warp, selects right inputs at StereoFlux >= 0.5, and returns the
physical waveform controls while preserving shape IDs. Prepare retains
history; reset reinitializes all eight controls at their next tick. Validation
rejects nonfinite or out-of-range inputs before changing histories or output.
The normalized API admits Warp endpoints; callers using the existing waveform
setter must supply its narrower 0.01–0.99 physical domain.

The `wobble_smooth` CTest checks initial inversion, independent layer values,
StereoFlux threshold switching with retained right-channel history, sample-rate
changes, reset snapping, shape preservation and atomic invalid-input rejection.
The underlying recurrence retains the isolated native comparison above. The
complete eight-control instruction region is now compared with synthetic
settled getters, as described below. An executing native model graph remains
unverified.

The saved process places all eight updates before the audio loop. Further
inspection confirms a loop counter initialized to 0x3f and a do/while that
processes counters 63 through 0, proving 64 sample iterations per active call.
This establishes kernel cadence; it does not prove the enclosing host
scheduler's partitioning, so the API requires the caller to supply control ticks. It is not connected to the legacy
audio engine, which would otherwise silently adopt unverified timing.

## Composed native shape-control comparison

`tools/compare_native_wobble_shape_controls_v2.py` executes the original
`0x5d7782`–`0x5d7c8f` region and its original distant transition branches.
The two model getters at `0x60f750` and `0x60aa30` are replaced by simple
loads from supplied settled values. An ABI wrapper provides preserved
registers and aligned scratch space; an exit patch returns before depth
processing. The original selection branches, Warp subtraction, all eight
smoother recurrences and oscillator/cache output writes remain intact.

At seven sample rates, 14,336 ticks / 114,688 control values match float bits
exactly, as do the first 17 bytes of each smoother after every tick. Cases
include random and repeated targets, normalized endpoints, repeated resets,
and StereoFlux cycling through 0, 0.499, 0.5 and 1 while retaining independent
histories. Shape IDs remain unchanged by the C API.
See [composed report](wobble-v2-shape-controls-validation.json).

This comparison establishes the shape-control composition with supplied
values, not full Model notification propagation, Flux generation or native
host renders. Reproduce with:

```sh
python3 tools/compare_native_wobble_shape_controls_v2.py BINARY build-release/libretro_dsp.so --output REPORT
```

## Depth and LfoNoiseScaler histories

`retro_wobble_level_smooth` adds the settled physical Wow depth, Flutter depth
and LfoNoiseScaler controls. Their inputs are model objects 0x190, 0x278 and 0x7e0;
the corresponding smoother objects are 0x15b8, 0x15cc and 0x15f4. Each target
is multiplied by 16384 before the shared recurrence. These are physical getter
results: this API does not reproduce the upstream normalized model curves.

The native composition probe now continues through `0x5d7d8f`, returning
before enable/lifecycle logic at `0x5d7d90`. Its scratch stack is enlarged for
the depth region's aligned temporary stores. All three added histories match
43,008 values bit for bit alongside the eight shape controls. The portable
CTest also covers in-place outputs, reset snapping and invalid-input atomicity.

All fourteen smoother histories now have C control APIs. The auxiliary API
adds StereoPhase at model 0x770 / smoother 0x15e0, Mix at 0x818 / smoother
0x1608, and positive-depth activity at smoother 0x161c. Activity targets one
when the sum of supplied smoothed depths is positive, otherwise zero.
Compensation uses the native 0x1acc value, scaling the activity to normalized
float first, then multiplying by compensation and the piecewise Mix law.

The constructor's stack-local mapping confirms that model 0x7e0 is
**LfoNoiseScaler**, not Mix. The earlier label was incorrect; the C field,
comparison labels and status report now use `noise_scale`. Its arithmetic and
model offset are unchanged. Mix is implemented separately at 0x818.

`tools/compare_native_wobble_aux_v2.py` runs stereo instructions starting at
0x5d8849 and Mix/activity instructions at 0x5d8a97, preserving their distant
branches. Settled model getters and depth locals are supplied. It captures
gain dB at 0x5d9014 before exp10. Seven rates / 14,336 ticks produce 43,008
exact history values and 14,336 exact dB values, including signed stereo,
Mix endpoints and both sides of 0.5, active/inactive depths and resets.
See [auxiliary validation](wobble-v2-aux-validation.json). This does not test
exp10 rounding, stereo phase-reset composition, rates or audio processing.

Free/synced rate mapping, enable/lifecycle and the v2 delay loop still need
composition. Full-plugin parity is not established by these tests.
