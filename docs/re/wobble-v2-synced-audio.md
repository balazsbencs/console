# Wobble 0.4.0 synced audio study

The existing Wobble C delay engine and standalone CLAP now have an optional
synced oscillator path, composing the recovered latency arithmetic, note-period
math and waveform-dependent phase offset. This is a working synced audio path
on the study engine. It does not establish complete RC-20 v2 audio parity:
the existing depth, smoothing, delay and macro lifecycle remain the study
implementation, rather than a fully reconstructed v2 graph.

## Native evidence and numerical ports

REA/Ghidra decompiled the offset routine at 0x5d9fb0 as evidence
`ev_b1c996148ea8552ba8300d2f98312187d09b45fab9523018d2c6792e925304e5`.
The extracted function has SHA-256
`79183e587348cd62faac3293e35d89cb70030826d4c2339380afb3db88690841`.
It samples 257 waveform points, computes the periodic steady state of an
exponential filter, finds the peak filtered-minus-raw displacement, warms a
finer filter, and refines the search three times. Warp, Morph, waveform and Hz
all affect its result. The native call sites at 0x5d82e5 and 0x5d86c8 pass
`10.0f / oscillator_hz` as the filter ratio, not oscillator Hz directly. `src/dsp/wobble_sync.c` preserves the recovered float
operation order and uses the separately native-tested waveform/warp helpers.

The full original offset function, with its original waveform callbacks and
Linux expf, matches 2,160 cases bit for bit over all twelve shapes, Warp/Morph
settings and supplied filter ratios. The latency calculation
at 0x5d8062–0x5d807f and 0x5d8159–0x5d8178 matches another 700 native cases:

```c
seconds = (double)sample_duration * (double)latency_samples;
corrected = position - numerator * seconds;
```

The supplied numerator/position are in the BarSync domain. The study host
adapter maps whole-note position to CLAP beats/4 and numerator to BPM/240.
The existing sync helper then clamps the note period and computes rate and
fractional position. The oscillator phase is the wrapped sum of the waveform
offset and the float fractional position. The native process uses the left
waveform controls to compute the layer offset and writes the same phase to
both channels; each channel's own Warp/Morph still applies when sampling.

Reproduce the numeric comparisons with:

```sh
python3 tools/compare_native_wobble_offset_v2.py BINARY build-release/libretro_dsp.so --output REPORT
```

See [the saved comparison](wobble-v2-offset-validation.json). These fixtures
establish isolated numeric behavior, not original transport notifications or
full native host renders.

## C engine integration

`retro_wobble_set_transport` anchors a whole-note position at the next sample.
The engine advances an integer sample counter, evaluates transport at its
64-frame control boundaries, applies latency correction, and sets synced
layer phases and increments. Unselected layers keep free-rate behavior.
Offsets are cached per layer by shape, physical Warp/Morph and rate, and
recomputed only when those inputs change. The offset search uses bounded
stack storage and no allocation. Reset returns the counter to its anchor.
Passing NULL restores free rates. Failed setters leave the prior state intact.

Continuous transport snapshots within 1e-7 whole notes retain the current
anchor and control cadence. This avoids restarting smoothing on every host
buffer due to fixed-point timeline rounding. Seeks, rate/period/latency changes
and sync switches establish a new anchor. The tolerance and CLAP lifecycle
behavior are study adapter choices, not recovered native scheduler semantics.

## CLAP controls and state

Standalone Wobble 0.4.0 appends these automation IDs:

| ID | Control | Default |
| --- | --- | --- |
| 2025 | Wow Tempo Sync | Off |
| 2026 | Flutter Tempo Sync | Off |
| 2027 | Wow Note Period, whole notes | 1 |
| 2028 | Flutter Note Period, whole notes | 1/32 |
| 2029 | Latency Before, samples | 0 |

Note periods are continuous physical whole-note values, without note-grid
snapping. The adapter accepts constant tempo from 24 to 3840 BPM with a valid
beat timeline while playing. Missing/invalid transport, stopped transport and
tempo ramps fall back to the free-rate controls. Both process-start transport
and sample-offset CLAP transport events are handled. Bypass retains its
existing audio freeze; resumption reanchors against current host transport.
The latency control corrects oscillator alignment; it does not change or
report the delay engine's latency to the host.

State `RSWB` v4 stores 30 parameters. Versions 1/2/3 (10/18/25 controls) load
with both sync switches off and the appended defaults. Existing IDs and
legacy waveform mode are preserved. The Color Rack editor has no Wobble
integration and is unaffected.

## Verification and remaining fidelity work

Portable C renders compare regular/irregular partitions, in-place audio,
seeks, tempo/period/waveform changes, reset, invalid transport, restoring free
mode and latency audibility at five sample rates. CLAP rendering matches the
C path exactly with regular and irregular host blocks, including a sample-177
seek/tempo event and stopped-transport fallback. State tests cover v1–v4,
short reads/writes and rejected malformed states. The complete release suite
has twelve tests.

Full native v2 audio comparison, host transport lifecycle, tempo ramps,
note-grid UI, original control notification timing, the fourteen-smoother
composition into the v2 delay path, Warp/Morph Flux and Focus remain open.

## Composed native audio validation

The complete original v2 Wobbler process at 0x5d7620 now runs in
`tools/native_wobble_v2_probe.py` with hash-pinned image bytes, relocated shape
function pointers, Linux libm/memcpy imports and synthetic state. Settled
physical getters, metadata and BarSync position replace the model APIs;
feedback notification writes are disabled. Original oscillator, offset,
control, delay, interpolation and stereo audio instructions execute. No
constructor, allocator, installer or original host is run.

This comparison found and corrected a composition error: although the offset
function itself was already native-exact, its C audio caller supplied Hz
rather than the native call site's 10/Hz filter ratio. The API parameter is
now named `filter_ratio`, and the audio call performs the native division.
Portable native-derived audio anchors guard against regression at that seam.

`tools/compare_native_wobble_audio_v2.py` now matches 1,748,992 stereo audio
samples bit for bit in 84 cases: all twelve shapes, seven sample rates,
different Wow/Flutter shapes, Warp/Morph values, negative transport origin,
three tempo numerators and latency settings. It now covers five initial Mix
values and three simultaneous waveform/Mix/Wow-depth/Flutter-depth transitions per
case. Warp/Morph values change independently per channel, with native
StereoFlux input selection enabled. Supplied LFO-noise/noise-scale inputs
also change. Flux generators themselves remain absent. The fixture explicitly
aligns the initial depth fade and previous Mix/gain histories, allowing all
frames, including the first 64-frame ramp, to be compared.
It does not establish startup, disable/reset, automation, Flux, complete
model graph or original host equivalence. See [audio report](wobble-v2-audio-validation.json).

```sh
python3 tools/compare_native_wobble_audio_v2.py BINARY build-release/libretro_dsp.so --output REPORT
```

The fixture executes original coefficient preparation at 0x5d700a–0x5d7296,
with synthetic registers/stack and an exit patch before allocations/lifecycle.
It therefore uses native float constants and operation order for all fourteen
smoothers and the delay filter. This replaces a Python reconstruction that
rounded the smoother step constant prematurely in double precision; that
fixture error was only exposed by changing controls at 44.1 kHz. No DSP change
was required for the Mix/depth transition comparison.

Physical depth getter values for the transition cases are supplied from the
separately tested Fit3 helper. The comparison does not reconstruct the v2
metadata observer graph or claim end-to-end normalized automation parity.

## Synced waveform automation smoothing

The synced Shapes path now connects the eight recovered Warp/Morph smoother
histories to audio. Physical Warp and Morph targets are advanced once per
control tick. Shape selectors remain immediate, as in the original function
selection table. Both waveform sampling and the offset-search cache use the
same smoothed values. This matters when an automated Warp/Morph target changes:
using the new raw target for the offset while rendering the smoothed waveform
would misalign the oscillator.

The existing public waveform API accepts physical Warp values, so it supplies
those directly to the smoother; Model's `1 - value` conversion belongs upstream
of this API. Each channel/layer retains independent history. Full reset and
smoothing reset invalidate all eight histories; prepare updates coefficients.
A changed synced waveform or waveform mode schedules a control update at its
sample offset. Repeated identical setter calls retain the current cadence.

This behavior is selected when a transport with at least one synced layer is
active and Shapes mode is enabled. Free waveform-study mode retains its
previous immediate controls. The normalized shape-control bank API still
exists separately for reconstructing the original model-input composition.

The native audio report now covers changing shape IDs and independent
left/right Warp/Morph targets alongside Mix/depth transitions. It matches
333,312 samples exactly across 84 cases. The native model getter inputs are
supplied explicitly, with StereoFlux selecting the right-side inputs; no Flux
noise generators or full model observer graph run. CLAP tests add simultaneous
sample-901 Warp/Morph automation after the sample-177 seek/tempo change and
compare regular/irregular partitions with the C engine. All twelve release
tests and targeted ASan/UBSan sync/host tests pass.

## Supplied modulation inputs and initial-history coverage

The complete-kernel fixture now receives changing LFO-noise and noise-scale
values on every tick. It explicitly aligns the study's initial depth fade and
zero previous Mix/gain caches, then compares every rendered sample, including
the first control batch. One 1,600-batch render per sample rate crosses the full
half-second depth fade and its end; the other waveform cases render 32 batches.
The resulting 84 cases / 1,748,992 stereo samples match native float bits with
zero error while waveform, Mix and depth targets also change.

This expands kernel input/state coverage without introducing a new generator
or modifying the production DSP. The LFO-noise input is a deterministic supplied
sequence, not a reconstruction of native Flux production. Initial-history
alignment is an explicit fixture condition; original constructor/reset/model
startup behavior remains unverified. Generator seeds, parameters, notification
propagation and complete original host lifecycle still need composition.
