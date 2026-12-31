# Wobble v2 six-generator Flux bank

The supplied v2 declarations in
`analysis/rc20-v2.0.1.z8GKU5/Resources/RC20v2_FxModules.lua` identify six
NoiseGen streams, rather than the two exposed by the older standalone macro
study. The feedback copy adds `seedOffset = 100`.

| Stream | Main seed | Chaos | Smooth | Decay |
| --- | --- | --- | --- | --- |
| LFO noise | 3 | 0.43783780 | 0.90 | 0.9054 |
| Left Warp | 4 | 0.51339286565781 | 0.79464286565781 | 0.79464286565781 |
| Left Morph | 5 | 0.11607142537832 | 0.48214286565781 | 0.13839285075665 |
| Flutter depth | 6 | 0.43783 | 0.8324 | 0.986486 |
| Right Warp | 19 | Same as left Warp | Same as left Warp | Same as left Warp |
| Right Morph | 20 | Same as left Morph | Same as left Morph | Same as left Morph |

All are bipolar. The left stream declarations provide Flux weights
0.18918/0.14107142388821/0.12499998509884/0.2 respectively and modulation
styles 0.85/0.75/0.75/0.95. The right streams reuse the corresponding left
settings, gate their gain by StereoFlux, and modulate the same normalized knob
baseline with independent seeds. Their resulting targets are copied to the
Flutter waveform controls. These resource declarations establish wiring intent;
the complete original Model scheduler has not been reconstructed.

## C bank and native comparison

`src/dsp/wobble_flux_v2.c` implements the six generators with the existing
native-tested v2 float-power NoiseGen arithmetic, at sample_rate/64. It accepts
six **settled gated gains** at its low-level tick boundary. Separate gain and
target APIs now implement the resource-declared macro/gate equations. Reset supplies the declared
seed tuple plus an explicit offset; it preserves generator coefficients and
clears published outputs. Invalid inputs are rejected before any state changes.
The bank is compiled into the shared DSP library for composition and testing;
standalone CLAP 0.5.0 now selects it through the opt-in V2 Macro path.

`tools/compare_native_wobble_flux_v2.py` maps the hash-pinned v2 reference and
executes the original six-node `cAudioThreadSyncHandler::Drive` loop at
0x3b39b0. It uses original reset at 0x513100, linked native descriptor records,
supplied settled getters, output stores and explicit coefficient invalidation.
Only expf/powf imports are bound to Linux libm. No original constructor,
resource script or plugin host executes.

At seven sample rates and offsets 0/100, 7,168 ticks produce 43,008 outputs
that match C float bits exactly. All six 40-byte generator states also match
after every tick. Cases include zero gains, changing gains and 42 bank soft
resets. See [comparison report](wobble-v2-flux-validation.json).

Within this admitted Drive list, zero gain still advances generator state
while publishing zero. Whether upstream model gating changes the list or
schedule is not established by that observation. The portable `wobble_flux_v2`
CTest covers deterministic reset, distinct declared seeds, zero-gain state
advance and output, finite bounds and atomic invalid-input rejection.

```sh
python3 tools/compare_native_wobble_flux_v2.py BINARY build-release/libretro_dsp.so --output REPORT
```

## Gain and target composition

`rs_wobble_flux_v2_gains` and `rs_wobble_flux_v2_apply` now implement the settled
resource equations. `LuaSystem/MacroSetupFunctions.lua:421` curves total
Magnitude × Flux × Amount with curve anchors 0.5/0.5/0.99; lines 475–550 multiply
that strength by each stream's weight, apply the module gate and build the
modulation baselines. `RC20v2_AudioConfig.lua:80` onward defines that module gate
as enable × bool(scaled amount), with Echo enable added to feedback copies.
Right Warp/Morph gains receive a further StereoFlux gate.

The controls API takes normalized Magnitude, Flux, Amount, balance, Warp and
Morph plus boolean module/stereo/feedback gates. Main uses feedback_gate=1.
The target API applies the declared modulation styles to the six current
outputs, uses triangle balance and Magnitude-scaled Amount for the depth
baselines, and computes the declared v2 physical depth curves: Wow anchors
0/0.12/0.6 and Flutter 0/0.03/0.15. Warp is returned in physical inverted form,
Morph in normalized form, with effective right controls selected by StereoFlux.
The bank itself does not mutate controls, invoke a scheduler or tick implicitly.

The comparison now derives gains from changing controls and independently
re-evaluates the resource equations in Python with explicit float rounding.
The original Drive uses those gains; all 43,008 outputs and 40-byte generator
states still match. Another 7,168 composed gain/target cases match the independent
equations, including module/amount/Magnitude/feedback/stereo gating. Target
formula checks are distinct from the original native Drive execution: they do
not execute the complete native relation-notification graph. Portable checks
cover curve anchors, stereo and feedback gates and rejected-input atomicity.

## Remaining integration

The settled bank/gain/target APIs are ready for composition; original
notification timing and CLAP macro composition remain pending. A settled
six-generator/kernel composition is now verified as described below. The v2 Lua depths use different response anchors from the older study
curves, so swapping only seed numbers would not reproduce that graph. The physical
depth maximum also affects kernel clipping/bias, so the existing legacy kernel
metadata must not be silently reused as if it represented the v2 curves. The settled
six-generator/kernel comparison below now covers this metadata change; full
host/model lifecycle parity remains pending. Direct/Legacy Macro retain their earlier Flux behavior and seed controls;
CLAP 0.5.0 adds V2 Macro separately.

## Six-generator/audio composition

The C kernel now offers `retro_wobble_set_v2_controls`, default off. It selects
the v2 depth metadata and .6 maximum Wow depth, applies the corresponding
maximum to noise bias/clipping, uses v2 compensation operation order and
advances waveform smoothing in free or synced mode. It also reproduces v2
StereoPhase as a right-Wow offset added **after phase warp**. The old study
phase adjustment remains in the default path. This mode does not itself run
a Flux bank or select an original model scheduler.

`tools/compare_native_wobble_flux_audio_v2.py` composes original native Drive
with the original Wobbler kernel in the same hash-pinned image. The C path
runs its six-generator bank and v2-control kernel. Both receive settled
resource-equation target updates each 64 frames, with matching explicit
initial fade/Mix/gain histories. The native metadata maximum is supplied as
.6; this prevents the earlier legacy .8 maximum from hiding a depth/bias
composition difference.

Across seven rates and seed offsets 0/100, all generator states and outputs
match, followed by 458,752 exact stereo audio samples over 3,584 ticks. Cases
vary Amount and Warp, run both synced layers, and cover mono-selected versus
independent right-channel modulation and StereoPhase. Mix is .65. No original
constructor or host runs. The target equations were independently checked in
the separate composition report; this fixture does not execute the full
relation scheduler. Module-disable/startup lifecycle and CLAP macro selection
remain excluded. See [composed audio report](wobble-v2-flux-audio-validation.json).

```sh
python3 tools/compare_native_wobble_flux_audio_v2.py BINARY build-release/libretro_dsp.so --output REPORT
```

Portable sync tests now cover both control modes, nonzero StereoPhase,
partition/reset/in-place behavior, and invalid mode rejection. CLAP 0.5.0 now offers a host-facing V2 Macro switch with lifecycle/state
tests. See [host behavior](wobble-v2-clap.md); original native lifecycle parity
remains outside the host-adapter comparison.
