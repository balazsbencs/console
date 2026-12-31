# Loss v2 recovery

The four Magnetic modulation streams and their settled Lua target equations are
now implemented in `src/dsp/loss_flux_v2.{h,c}`. This is a new isolated helper;
existing Magnetic audio, rack wiring and CMake are unchanged. The v2 Magnetic
kernel and the Codec FFT processor remain separate unfinished work.

## Evidence and executable checks

Reference: `analysis/rc20-v2.0.1.z8GKU5/rc20-v2-x86_64.macho`, SHA256
`6d74a315f4ccb55ce5aafb100586718a4b2283443a635475e7c43909f7a34f02`.
Resource hashes, native addresses and REA evidence IDs are recorded in
`loss-v2-evidence.json`. `loss-v2-validation.json` preserves the comparison result.

`tools/compare_native_loss_flux_v2.py` maps that hash-pinned image on Linux
x86_64, redirects only `expf`/`powf` imports and calls original NoiseGen Drive
at `0x3b39b0`. Four synthetic linked descriptors use the resource's actual
seeds 11/12/13/14, or 111/112/113/114 for the feedback copy. Descriptor type is
`'O'` for bipolar and `'N'` for the unipolar dropout stream. A zero descriptor
type would skip a stream rather than select unipolar output.

Results: 7,168 ticks, 28,672 published generator outputs, all 40 bytes of each
native generator state bitwise equal, seven rates from 32–192 kHz, and 42 soft
resets. A separate 1,004-case original relation-handler comparison verifies
opcode `'g'` really performs `clamp(a+b,0,1)`. Independently evaluated resource
equations match every settings/target case using native generator outputs.

Reproduce without modifying the build:

```sh
cc -std=c11 -O2 -Wall -Wextra -Werror -fPIC -shared -ffp-contract=off \
  -I src/dsp src/dsp/loss_flux_v2.c src/dsp/noisegen.c \
  src/dsp/relations.c -lm -o /tmp/libloss-v2.so
python3 tools/compare_native_loss_flux_v2.py \
  analysis/rc20-v2.0.1.z8GKU5/rc20-v2-x86_64.macho /tmp/libloss-v2.so
cc -std=c11 -O2 -Wall -Wextra -Werror -ffp-contract=off -I src/dsp \
  tests/loss_flux_v2_host.c src/dsp/loss_flux_v2.c \
  src/dsp/noisegen.c src/dsp/relations.c -lm -o /tmp/loss-v2-test
/tmp/loss-v2-test
```

The unit executable also passed AddressSanitizer/UndefinedBehaviorSanitizer.
It checks zero-Flux depth steer, the changed dropout knee, mode gating and
atomic rejection of invalid controls/settings/reset offsets.

These are isolated native primitives with synthetic model callbacks. They do
not validate original observer ordering, startup notifications, v2 Magnetic
audio, rack integration, or a full original-plugin host render.

## Corrected Magnetic equations

Sources: `Resources/RC20v2_FxModules.lua:842–980`,
`LuaSystem/MacroSetupFunctions.lua:98–111,339–370,475–550`, and
`Resources/RC20v2_AudioConfig.lua:132–180`.

Let `M` be Magnitude, `A` normalized Loss amount, `F` Loss Flux, `D` dropout knob,
and `S = M*F*curve(A,.99)`. The triangular balance provides wear/flutter weights.

- Depth and wear depth are their triangular weights times `A*M`.
- Depth stream gain is `fromToKnob(S,0,.17,.5,.9,.5)`, replacing v1's
  `(.14,.17,.5,.5,.5)`. Depth smoothing is `fromTo(S,0,1,.83,.5,.5)`.
- Depth stream modulates the **.5 base** with style .85. Then add
  `fromTo(S,0,.5,-.5,0,.75)` and clamp to `[0,1]`. Thus Flux zero produces
  exactly zero depth steer, including after resetting the stream.
- Dropout amount is `D*(fromTo(A*M,0,.1,0,1,.75)*M)`. MacroSetup first scales
  raw amount by Magnitude; the additional Magnitude multiplication is explicit
  in the module's Mult2 relation. At `M=1,A=.05` the multiplier is .75;
  at `M=.5,A=.05` the final dropout amount is .25 for `D=1`.
- Dropout min/max remain `.1→.68` and `.25→.88`; dropout smoothing is
  `.3→.05` with curvature .15. Wear gain smoothing is `.91→.4` linearly.
- Stream chaos/decay/gain are respectively depth `0/.5/dynamic`, dropout
  `.424324/.656756758/.87837785`, wear `0/.5/.44`, pan `0/.5/.40`.
  Pan smoothing stays .837. Streams tick at sample rate/64 and publish times16.
- All four FreeRunning gains are multiplied by Magnetic DSP enable:
  module enable AND `A*M>0` AND selected Magnetic mode AND feedback/Echo gate.
  The rate and gains use v2 float-power NoiseGen arithmetic.

`configure()` returns the four gated gains and smooth settings; `tick()` advances
the bank; `apply()` evaluates targets from currently published outputs. The
separate calls deliberately expose relation settling rather than inventing
notification order. Manual rate/stereo and new kernel controls remain with the
caller. NoiseGen soft reset preserves coefficients, as original Drive does.

## Magnetic native kernel still to port

RTTI resolves `Block::cFlutterBlock` to typeinfo `0x1804548`, vtable
`0x18044a8`, constructor `0x5148d0`, prepare `0x515ce0`, resetSmoothing
`0x516170`, and process `0x516200`. The phase-reset hook `0x5161d0` writes
both LFO phases (`+0x1110`, `+0x1140`) to .25 and clears `+0x1230`.

The v2 process is not interchangeable with the existing older `magnetic.c`:

- It uses expanded model storage and two shaped LFO states at `+0x10f8` and
  `+0x1128`; original depth/wear smoothers moved to `+0x1088/+0x109c/+0x10b0`.
- Tempo synchronization reaches the timeline helper `0x4bff50` with the host
  sample position from batch `+0x1c`. WaveShape, WaveWarp and WaveShapeMorph
  are real native targets, not just resource-only UI settings.
- FilterXfade adds volume/cutoff routing. Process has actual `exp2f`/`tanf`
  calls, per-channel two-integrator filter history at `+0x11dc/+0x11e0`, and
  extra cutoff/resonance smoothers at `+0x11ec/+0x1200/+0x1214`.
- There are native enable/input-activity exits, restart state and auxiliary
  publications. The early depth-zero exit also reads wear depth (`+0x7d8`),
  so replacing the whole module gate with a depth-only check would be wrong.
- Focus is a surrounding complementary split/sum graph, independent of the
  modulation helper. Feedback copies also need the proper Echo/mode gate.

A feasible next port is an isolated v2 cFlutter state, reusing already recovered
Wobble LFO/timeline primitives, then a native synthetic-state audio comparison
covering volume-only, filter-only, mixed, tempo seek, silence and re-enable.
Do not infer v2 kernel parity from the four-stream result above. REA raw-slice
pseudocode includes overlapping-instruction warnings in cold tails; check those
paths against disassembly before translating them.

## Codec native root and remaining scope

RTTI resolves `Block::cFormantPitchShifterBlock` to typeinfo `0x1804840`,
vtable `0x1804770`, constructor `0x51d080`, prepare `0x51e590`, reset
`0x51f5d0` and process `0x51fd30`. `0x51fb20` is the model observer callback,
**not the FFT processor**: it updates enable bits and packet RNG seeds
(`(seed+1)*0x9e3779b9`).

The outer process copies physical targets into two channel states at `+0x1ba8`
and `+0x1fe0`, then calls the same channel kernel `0x520770` with 64 samples.
It subsequently handles wet gain/mix, a separate dry delay and tail/activity
state. Reset clears channel windows/history and dry-delay buffers. The kernel
is an STFT-style windowed ring-buffer and overlap-add processor, rather than a
sample-domain bitcrusher: it windows queued frames, calls forward FFT
`0x137a30`, applies spectral processing, calls inverse FFT `0x391e50`, and
window-adds into the output ring. The helper at `0x523b30` computes spectral
log-magnitude/envelope information; `0x524000` handles freeze/concealment state.

Remaining resource-visible Codec features require recovering and validating:

1. FFT size/window/hop and startup latency, dry-path alignment and reset/seek.
2. Lossy threshold/mask tilt, quantized magnitude levels, spectral envelope
   and formant shift/stretch; hard-bin cutoff versus soft pre-filter.
3. Blur's phase random/motion history and deterministic RNG order.
4. Packet-repeat Glitch block versus FFT-freeze selection, packet size/variance,
   transient sensitivity, per-channel seeds and the two concealment histories.
5. The two Codec Flux streams (seeds15/16), triangle amount allocation, makeup
   gain curves, wet/dry mix and main/feedback integration.

The code and resource evidence are present; this is recoverable native DSP,
not a claim that those features are implemented. Start with an isolated
channel fixture with all lossy/freeze options neutral, establish exact FFT and
window arithmetic, then add spectral sections with native comparisons. A
portable FFT with merely similar frequency response is insufficient evidence
for exact parity.
