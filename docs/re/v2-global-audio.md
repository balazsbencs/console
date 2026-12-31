# RC-20 2.0.1 global audio behavior

The original has a master signal path before and after the movable FX rack.
The map comes from the shipped Lua routing and parameter declarations and the
macOS x86-64 binary. Distort, Digital and Space are wired into Color Rack.
The CLAP also implements master input and output gain and width, Cut,
Tilt, Mid, convolution Tone, Clip, Varispeed, Compress, Match Loudness and
the Echo routing for the implemented rack sections.

## Master signal path

```mermaid
flowchart LR
    I[Input and stereo conversion] --> W[Input gain and width]
    W --> PRE[Pre noise and pre compressor / limiter]
    PRE --> V[Varispeed]
    V --> R[Movable FX rack]
    R --> E[Echo dry and wet sum]
    E --> Q[Master Cut and Tone]
    Q --> POST[Post compressor / limiter]
    POST --> O[Post noise and output width]
    O --> C[Soft Clip or matched delay]
    C --> G[Output gain and loudness meter]
    G --> OUT[Output]
    I --> D[Global bypass delay]
    D --> OUT
```

| Stage or control | Recovered behavior |
| --- | --- |
| Input and Output | Gain ranges from −18 to +18 dB at either end. Width ranges from 0 to 200% and defaults to 100%. Both width controls use the same mid/side kernel with separate smoothing state. The input meter taps the signal after stereo conversion but before Input gain. The output meter taps the result after Output gain. |
| Compress | A single control drives compressor and brickwall limiter pairs before Varispeed, after Master EQ, and inside Echo's feedback path. The parameter table sets each stage to 1:1–2:1, feed-forward detection, manual makeup, 5 ms attack and 100 ms release. Its limiter uses a 2 ms release. The declared thresholds and makeup curves take precedence over the earlier control comment. Pre-routed noise goes into the first compressor. Post-routed noise joins after the last compressor. |
| Varispeed | Processes the main signal upstream of the effect rack. The published rate choices are Off, ½×, ¼× and ⅛×. The config has a wet mix and a note-based resync interval. Magnitude is sent to the block separately from the target rate so the block can snap to octaves. |
| Rack order and Echo | The saved PatchBay order controls Wobble, Distort, Digital, Space and Loss. Echo runs after the main rack, with copies of rack effects in its own routing. Space is processed after the feedback loop. Echo's dry and wet signals recombine before the master EQ. |
| Master EQ and Cut | The EQ toggle bypasses both Cut and Tone. Cut has separate low and high frequencies spanning 20 Hz–20 kHz and separate Soft and Hard modes per side. Soft uses one 6 dB/octave filter per side. Hard uses one 12 dB/octave high-pass for low cut and two cascaded 12 dB/octave low-pass stages for high cut. |
| Tone | Tilt uses an 800 Hz shelf. Mid is a parametric peak with adjustable frequency and Q. These modes are serial with gain compensation. Filter 1 and Filter 2 use separate loaded convolution slots. Left of center, Tone subtracts the filtered band. Right of center, it crossfades toward the band alone. When switching between slots the old IR can ring out. |
| Clip | A master `cLimiter` configured as the DS-10 soft clip follows Output Width and precedes Output Gain. Clip defaults on. Disabled Clip uses an equal-latency dry delay that is continuously fed. Magnitude fades in the Clip amount over its first 10%. The Lua routing declares a normalized threshold of 0.495, or −0.1 dB in the block. The core applies a clamped bipolar cubic with amount-dependent drive and compensation. |
| Magnitude | Scales rack amounts and selected master controls, including Input and Output gain and width, Cut, Tone and Compress. Each control's mapping determines its neutral point. Magnitude also drives Varispeed amount and the clip ramp. |
| Global oversampling | One switch controls oversampling in the main Distort path, the Distort copy in Echo, and master Soft Clip. |
| Global bypass and Match Loudness | Bypass taps the pre-Input-gain stereo signal and delays it by total plugin latency. Match Loudness is an explicit action that uses a held difference between input and output loudness. A separate input presence meter gates the measurement. The input monitor connection to the output is muted by default. |

## Host sample rate and callback sizes

The native JUCE wrapper receives sample rate and the expected host block size
in `prepareToPlay` at `0x462e00`. It caches both, passes the expected size to
the engine during preparation, and passes the actual frame count from each
buffer through the virtual engine call at `0x463a1e`. The transport fallback
also uses the actual frame count divided by the cached sample rate at
`0x463bc2`. Distort's recovered kernels use 64-frame internal work units. The
wrapper trace establishes that the host callback can have a different size.
The master stereo-width kernel also processes 64 frames per call, as shown
by the loop bound at `0x59e507`. Engine-wide handling of partial internal work
units and the wet graph's state during global bypass still need independent
verification.

The original latency script adds the Distort latency when Distort is enabled,
the Codec latency when Loss uses Codec, and the Soft Clip block latency even
when Clip is off. It converts the sum from samples to seconds using the
current sample rate, with 44.1 kHz as the pre-prepare fallback. It also
compensates Distort dry mix, Clip bypass, global bypass, and latency-sensitive
paths in the rack and Echo. The feedback delay subtracts the latency of
effects inside the loop from its read length. Wobble and Magnetic use the
upstream latency in the current rack order to align their tempo-synced
modulation. Clip and global bypass can be automated without changing the
reported latency.

The current Distort CLAP prepares at the host rate on activation, accepts
varying callback frame counts up to the announced maximum, and carries its
internal partial batch across callbacks. CLAP reports latency in samples and
changes it during activation. See the [CLAP lifecycle](https://github.com/free-audio/clap/blob/main/include/clap/plugin.h)
and [latency contract](https://github.com/free-audio/clap/blob/main/include/clap/ext/latency.h).

| Host rate | Distort factor with oversampling enabled | Distort latency |
| --- | --- | --- |
| 32 kHz | 1× | 0 samples |
| 44.1 / 48 kHz | 4× | 6 samples |
| 88.2 / 96 kHz | 2× | 4 samples |
| 176.4 / 192 kHz | 1× | 0 samples |

The host regression test renders all nine characters at those seven rates
with oversampling off and on. A 2,053-frame stereo render with a Magnitude
event at frame 193 gives identical float bits after repeated reset and with
callbacks of 2,048, 1,024, 512, 127, 65, 64, 63, 17 and 1 frame, plus a mixed
schedule. The test exposed inherited Classic-family peak-EQ bypass transition
state in Crunch. The Distort adapter now settles each character's initial EQ
state on first use after reset and retains smoothing for later changes.
The 0.9.0 version repeats this test with non-neutral gain and width, a hard
low cut, a soft high cut, Mid and Clip enabled. Its latency is the sum of
the Distort and Clip stages. The CLAP maintains the Distort delay while
active to keep existing Enable automation compatible with constant CLAP
latency.

## Stereo width kernel

The Stereo Width RTTI resolves to the vtable at `0x1809568`. Its sample-rate
preparation routine starts at `0x59e190` and its processing routine at
`0x59e200`. The latter computes the sum and difference, scales them separately,
and reconstructs left and right. For normalized width `w = percent / 200`,
the static gains below 100% are `0.5` on the sum and `w` on the difference.
Above 100%, the shaping uses `d = 12 * (w - 0.5)` dB, with
`10^((-6 - d)/20)` on the sum and `10^((-6 + d)/20)` on the difference.
At 100% a steady control takes a transparent shortcut. The native code slews
the width parameter at batch boundaries and interpolates the two gains
within the 64-frame batch. REA evidence for the process routine is
`ev_23cf29d9feb9e3aaee0f2090135bc7023a258b2782088b56e46551d44c62de5f`.
The isolated comparison with the original numerical routine passed at seven
rates, with changing controls and irregular C buffer splits. All 716,800
samples were bit-identical.

## Master Clip and EQ port

The Clip block preparation starts at `0x52dfe0` and its processing routine at
`0x52e230`. The polynomial uses `1.54x - 0.54x³` with `x` limited to ±1.
The C transfer, compensation and four-sample interpolation are bit-identical
to the native non-oversampled routine over 716,800 samples. The full isolated
Clip block also matched bit for bit over 409,600 samples with native 2× and 4×
oversampling. The host tests cover the combined Distort and Clip paths.

Cut implements the shipped soft and hard filter topology. Tilt and Mid
reuse the recovered shelf and peak coefficient paths. Native EQ cutoff
scaling, coefficient transitions and enable changes still need comparison.
The CLAP keeps the wet signal path processing through global bypass and
selects the latency-matched raw input at output. The original wet graph's
state during bypass remains open.

## Evidence and remaining work

- Original macOS x86-64 2.0.1 slice SHA-256
  `6d74a315f4ccb55ce5aafb100586718a4b2283443a635475e7c43909f7a34f02`.
- REA host preparation evidence
  `ev_cc0f39bab684fc025e8c323b1d46bf05ea8c8c5db0f885b29a516be00a8b9296`.
  REA oversampling preparation evidence
  `ev_d37409e8bec1aea2a402a55329d4f44d3e7b7293e2f4ad9cd4f44e573c58de2a`.
- Shipped resources `RC20v2_BlockSystemConfig.lua` define signal routing,
  `RC20v2_Config.lua` defines control mappings, `RC20v2_LatencyConfig.lua`
  defines latency accounting, and `RC20v2_GUIBoot.lua` defines loudness match.
- Varispeed runs immediately upstream of the movable PatchBay. The shipped
  control list maps Speed, Resync Rate and Mix to CLAP IDs 7026–7028.
  Magnitude feeds the internal Amount control, and CurrentRate is feedback.
  The block configuration provides internal lab controls for slowdown, speedup
  and crossfade with defaults of 0.4 s, 0.4 s and 2 ms. The CLAP uses those
  defaults.
- Preparation at `0x5af130` sizes an eight-second stereo history. The kernel at
  `0x5af6d0` snaps the target to whole octaves under Magnitude, slews the tape
  speed, and interpolates the delay linearly below one sample and cubically
  farther back. Its clock at `0x4bff50` feeds the resync grid. REA evidence is
  `ev_d980a6384a0a955f4ead7987760186c79db5fd231792f60f3eff26d8bc34d7f2`.
- The stereo C path matches 8,564,480 output samples bitwise across 78 native
  fixture cases. These cover the three active speeds, Magnitude thresholds,
  Mix and Off transitions, all six resync intervals, fractional timing at
  seven rates, discrete clock reanchors and return from the eight-second delay
  limit. The fade keeps its fractional grid distance, and the standalone
  Distort CLAP preserves continuous timestamps across callback partitions.
  The fixture supplies model values and initial state. Original-host tempo
  ramps, startup and whole-graph clock delivery remain open.
  [Native comparison report](varispeed-v2-validation.json)

  ```sh
  python3 tools/compare_native_varispeed_v2.py /path/to/rc20-v2-x86_64.macho \
    build-release/libretro_dsp.so --output docs/re/varispeed-v2-validation.json
  ```

- Compress follows the shipped three-stage routing and parameter curves.
  The native compressor and maximizer process entries are `0x4ecce0` and
  `0x533d20`. The C envelope and limiter remain a study implementation
  pending numerical comparison to those kernels.
- Loudness preparation at `0x3b20c0` sets a 50 Hz high-pass and a 1.5 kHz
  high shelf with 4 dB gain. REA evidence is
  `ev_9936d8e08804ab97580aa4e038dae4eccd391eadeaf0ba77aff60bbe1ca45e94`.
  The CLAP uses those filters, a three-second power integrator, the Lua
  presence hysteresis and a held difference. It applies the Lua correction
  to Output Gain. The original meter's envelope and publish cadence remain
  open for native comparison.
- The default reference IRs are entries 16 and 7 in
  `RC20v2_ToneFilterIrs.lua`, found in `Sounds.xpak`. The optional local
  reference build uses their archived PCM and published makeup gains.
  The portable build uses synthesized responses. Mode changes gate
  each IR input so existing tails can decay, and the bipolar Tone control
  adds or subtracts the convolved signal according to the graph.
- Echo follows the main Distort output and returns before Master EQ. Its
  independent loop Distort shares the character controls and compensates
  its latency in the delay read. The recovered feedback block is identified
  by RTTI at `0x1803d00`. Exact native delay interpolation and dynamics still
  need parity tests. The Space copy is integrated after the feedback loop.

## Echo Throw and Clear

- The native Throw state helper starts at `0x501df0`. It reads the caller's
  gate and latch state, retains a return during the post-gate phase, and
  computes separate send and return ramps. The caller at `0x4ff208` clears
  the delay on entry to a throw-only send. REA evidence is
  `ev_9afc3948bea5c65f91f812ad20bd16c54b0d4b825ac67bfd5cbbe623be7c9631`.
- The CLAP uses momentary controls and latches quick presses between
  callbacks. At zero Amount, Throw clears the hidden delay and opens a
  separate −6 dB return. With Amount above zero, Throw raises the send and
  feedback and ducks the existing repeats. Clear empties the delay and
  suppresses writes while held. Older states retain their parameter IDs
  and require no migration. The host regression covers isolation of a
  throw-only send and clearing its tail.
- The Throw port uses the recovered ramp constants and default controls.
  An isolated call to the original helper at 48 kHz kept the send target
  open for the six-second hold after a short press. It then closed the
  send and kept the return alive through the release phase. The CLAP
  regression checks the held send. Native comparison of the surrounding
  delay and full audio transitions remains open.

## Echo Grains and Flux

- The delay constructor registers the grain controls at `0x4fc384`–`0x4fc597`.
  The Echo loop calls the stereo grain scheduler at `0x4ff7b3`, targeting
  `0x5020c0`. It sums active grains via `0x503130`, whose reads interpolate
  adjacent delay samples and fade over up to 128 samples at the boundaries.
  Pitch and reverse change how the voices traverse the delay history.
- The shipped parameter code defines a 1–10 voice range, a 10–30 ms rate
  parameter, a delay-dependent spread that plateaus at 129 ms, ±24 semitones,
  and a 30% inverse-pitch probability when enabled. The C port uses these
  controls and mixes the cloud with the straight taps before feedback.
- REA decompiled the scheduler as
  `ev_dc1a5b73d1c24818b9f9fe28bbeca79b2fa75449dd44a5de4fb208902803c69b`
  and the reader as
  `ev_f796f8b6ffb6e73df2890f2119f2f2493a063916045db798c7b06b6fcade738e`.
  The port uses the seeded MT19937 recurrence, offset jitter over half the
  configured spread, the timer's first-free voice rule, the native sine
  polynomial and stereo pan, and sums voices without overlap normalization.
  An isolated call into the original at 48 kHz with a 250 ms delay and 11 ms
  grain interval spawned its first voice at sample 527 (zero-based), with
  offset −6643.4883 samples, duration 0.55159467 s and pan +0.593086.
  The C regression checks those values and the two channel peaks with a
  constant signal in the delay ring. The cloud is blended with the
  straight tap using GrainVolume's 0.7 curvature.
- The shipped Echo setup modulates the two Scrub targets independently in
  the ±250 ms range. Both use local gain 0.081964284, chaos 0.2857143,
  smooth 0.875, decay 0.8973214 and additive bipolar style 0.85.
  The port uses the declared seeds 17 and 18 and the shared 64-frame
  NoiseGen update and group scaling. The Scrub targets are smoothed through
  two 10 Hz one-pole stages as seen at `0x4ff45d`–`0x4ff53b`.
- Impulse and gate regressions check repeat timing, feedback, throw isolation,
  and Clear. A stereo automation render compares fixed and mixed host
  partitions at 44.1, 48, 96 and 192 kHz. Full original-plugin audio comparison
  remains open, including tap interpolation during transitions, feedback
  gain compensation, and model initialization.

## Digital Drive

- The v2 Digital process at `0x4d5f80` places its preamp after the focus
  filters and before rate reduction and quantization. REA evidence is
  `ev_02c5ddb2994998b13b22862c95a87f452e93be8c748579690ba727dd62f43fd5`.
  The numeric sequence at `0x4d7235`–`0x4d7366` applies negative-rail phase
  reversal, a quadratic soft knee and a per-channel slew limit.
- The shipped `RC20v2_FxModules.lua` maps Drive through Amount into preamp
  gain and compensation. Knee stays at 0.35. Slew is scaled by sample rate,
  phase reversal starts in the last quarter of Drive, and Amount also
  controls the degradation output gain. Both main Digital and Echo Digital
  use this mapping. The Focus remainder stays outside the driven band.
- `tools/compare_native_digital_preamp.py` compares the C sample function
  with that isolated native instruction sequence. It checks the binary
  hash before mapping the numeric slice, supplies local state and constants,
  and replaces the slice's exit with a return. It does not launch the
  original plugin. The checked-in `digital-preamp-validation.json` records
  13,500 samples across three knee, phase-reversal and slew settings each;
  maximum absolute error is 5.960464477539063e-08.
- Drive gain and its compensation use shared 10 Hz one-pole smoothers,
  updated once per stereo frame. Preparation at `0x4d5c90` establishes
  their feed/pole values at `+0x116c` and `+0x1174`. The sequence at
  `0x4d7050`–`0x4d70c8` applies those values, including the native
  `+0.0001/-0.0001` rounding. Reset at `0x4d8906`–`0x4d8941` snaps
  both histories to the current physical targets. The probe additionally
  calls the isolated preparation routine with a bound system `expf` import
  and compares the smoothing sequence over four target changes at seven
  rates from 32 to 192 kHz. Coefficients and 28,672 transition frames are
  identical. Neither routine calls plugin entry points.
- The saturation comparison starts with an already amplified band sample.
  These checks do not establish native parity for full macro propagation,
  quantization, or the complete plugin. Host regressions separately check
  Drive's effect, state migration and identical rendering across regular
  and 17-frame callbacks at seven rates. A separate automation render
  applies Drive events at sample offsets with main and Echo Digital
  enabled, comparing fixed callbacks with mixed sizes from 1 to 1024
  frames at 44.1, 48, 96 and 192 kHz.

## Digital quantizer and interpolation

The same REA process evidence cited above identifies the SIMD sequence at
`0x4d76a2`–`0x4d76ef`. It centers the two rate-history values around −1,
applies sign-dependent rounding, truncates to int32, rescales and interpolates
the pair. The v2 Sputter coefficient at `0x1513d44` is −0.499, matching the
existing C arithmetic; this investigation found no numerical correction
necessary in that sequence.

`tools/compare_native_digital_quantizer.py` maps the hash-pinned binary and
replaces the numeric slice's exit with a return. A local register shim supplies
the two values, levels, step, gain, rounding and interpolation weight. Its C
wrapper includes the actual `bitcolor.c` quantizer helper used by processing,
compiled without floating-point contraction. Across five bit depths, four
rounding offsets and four interpolation weights, 40,960 pairs match bit for
bit. Cases include sign and quantization-grid boundaries and out-of-range
int32 conversion. The report is `digital-quantizer-validation.json`.

This establishes the isolated quantizer/interpolation arithmetic, including
Sputter's signed rounding range. It does not validate the surrounding rate
history, filter state, parameter propagation or complete plugin lifecycle.
The refactor into a shared private helper preserves the standalone kernel's
arithmetic and parameter contract.

## Digital rate history

`tools/compare_native_digital_history.py` extends the isolated v2 comparison
from the rate-history update at `0x4d7366` through quantization/interpolation
at `0x4d76ef`, using the same hash-pinned binary and REA process evidence.
The local shim supplies input, rate advance, feedback and quantizer controls;
the native slice retains its own phase, position and 32-sample history.
The C wrapper includes the actual private `rate_history` and `quantize_pair`
helpers used by `bitcolor.c` processing. Neither helper changes the kernel's
arithmetic or public parameter contract.

Across three feedback settings and three starting phases, 36,864 frames
match bit for bit in output and every history value, position and phase after
each frame. Advance changes between zero, sub-sample values and the kernel's
maximum of eight writes per sample; cases exercise both native scalar and
SIMD loops and ring wraparound. Bit depth, Sputter rounding and interpolation
scale also change during each trajectory. The checked-in report is
`digital-history-validation.json`.

The comparison supplies advance directly. It does not establish parity for
its upstream target calculation, the focus or output filters, preamp coupling,
model notifications or complete-plugin lifecycle behavior.

## Digital Focus/Cut and output filter recurrences

`tools/compare_native_digital_filters.py` uses the same hash-pinned v2 binary
and REA process evidence to compare the Focus/Cut sequence at
`0x4d70d0`–`0x4d7209` and post-quantizer sequence at
`0x4d76ec`–`0x4d77a2`. Private shims supply input and coefficients, and
local return patches isolate the numeric slices. The output-filter slice
skips the interleaved dry-path arithmetic while retaining its slew/history
writes and low-pass recurrence. It executes no plugin entry points.

The C wrappers include the actual private `focus_band` and `smooth_output`
helpers used by processing. Across both modes, four coefficient combinations,
changing input gain, random input and silence, all six Focus/Cut histories and
output match bit for bit over 32,768 frames. Across three slew limits and three
output-filter coefficients, another 36,864 frames match in output and both
histories, including near-zero thresholds. No arithmetic correction was needed.
The report is `digital-filter-validation.json`.

Coefficients are supplied to both implementations. These checks do not prove
coefficient mapping/preparation, rate-target calculation, full graph composition
or plugin lifecycle parity. The C helper extraction preserves operation order
and the existing public DSP parameter contract.

## Digital control-derived coefficients

`tools/compare_native_digital_controls.py` calls v2 preparation at `0x4d5c90`
and the complete process routine at `0x4d5f80` with zero audio channels, so
its control calculations run without the sample loop. The probe replaces
four model getter helpers with synthetic raw/physical/metadata access and
binds the process's exp2f, expf and powf imports to system libm. Fit3 and log
metadata conversion callbacks are supplied by the already recovered C helpers;
this fixture does not independently establish those native conversions or
observer notification behavior. No plugin constructor or installer runs.

Across 896 normalized-mode cases (seven rates, Focus and Cut, randomized
controls, explicit endpoints, modulation extremes and crossed cutoffs), all eleven observed fields match exactly:
Focus/Cut feed/pole values, output slew limit and filter feed, smoothed bit
and rate state, LFO phase, feedback gain and final rate advance. The preparation routine also
supplies the native 320 Hz and 10 Hz smoother coefficients. Each case starts
from settled targets; ongoing model propagation and reset sequencing remain
outside the comparison. The report is `digital-control-validation.json`.

The comparison exposed one operation-order difference. At `0x4d6692`–
`0x4d66c4`, v2 multiplies the two bit ramps together, multiplies that result
by Smooth's scale, then by AA3 before subtracting from unity. The older C
kernel multiplied AA3 first. Before correction, output-feed differences
reached 1.7881393432617188e-07 in this fixture; other compared fields agreed.
The rack/Echo path now selects v2 grouping when processing with its preamp.
The standalone legacy path keeps its earlier ordering. A portable DSP fixture
checks the distinguishing control setting through both processing APIs.

The probe captures the final rate-advance register at `0x4d6e90` by redirecting
its stack store into unused synthetic-state space. This patch is used only
with zero channels; the replaced stack value is not read by an audio loop.
The comparison does not validate dynamic transitions, macro dependency
propagation or full plugin lifecycle. Matching the supplied metadata conversions is not a claim
of executing the original complete model.

## Digital transition and assembled-audio comparison

The control probe now retains native and C histories over eight-block
trajectories. Another 896 control ticks match in all eleven fields while
bit depth, rate, Smooth, cutoffs, modulation, mix and feedback change.
The original 896 settled cases remain included.

Two additional audio modes call the complete native stereo processing loop,
restoring its original rate-advance stack store before any audio runs. Each
compares 896 blocks against `retro_digital_process_preamp`, covering 229,376
channel sample values in total at the same seven rates and both Focus/Cut
modes. Inputs include control endpoints, crossed cutoffs, feedback up to 95%,
modulation extremes, unity preamp settings and changing physical drive gain,
compensation, output gain, slew and phase reversal. All outputs match bit for
bit. Each trajectory starts with matching synthetic histories; full model
notifications and production startup sequencing are still excluded.

The assembled driven case found a second operation-order difference. Native
`0x4d77a2`–`0x4d77a6` multiplies the filtered sample by compensation, then by
output gain. The port previously multiplied the gains together first. The
v2 rack path now follows the native order. A portable sample fixture preserves
the distinguishing result through the DSP processing API.

The getters and metadata conversions remain supplied model substitutes.
Physical preamp targets in the audio fixture are supplied independently of the
Lua macro graph; matching their DSP processing does not prove complete macro
propagation, the original scheduler or host-wrapper lifecycle parity.

## Digital kernel gates and warm reset

The assembled probe now calls native reset at `0x4d8820` after warming the
same instance, supplying its pattern-fill import. It checks 112 warm resets,
112 disabled blocks and 112 zero-batch blocks. The entry at `0x4d5f80`
returns before control/audio processing when Enable is below 0.5 or batch
multiplier is zero; the probe verifies every byte of native synthetic state
stays unchanged in those blocks. C buffers match the native dry return and
subsequent resumed output. Total assembled coverage is now 344,064 channel
samples. This checks DSP gates/reset, not global host bypass or model startup.
The CLAP partition regression additionally exercises module Enable, zero
Amount and global Bypass at sample offsets; host bypass continues processing
the hidden wet graph, an adapter behavior still lacking native wrapper parity.

## v2 Digital Flux seeds and NoiseGen

The shipped `RC20v2_FxModules.lua` declares BitDepth seed `8 + seedOffset`
and DegradeSR seed `9 + seedOffset` (lines 671 and 688). Main parameters use
offset zero; loop copies use `Config.FB_LOOP_SEED_OFFSET`, set to 100 in
`RC20v2_Config.lua:82`. `LuaSystem/ModelSync.lua:81` forwards the seed into
the noise relation, and `syncCommit` serializes numeric values times 65536.

Direct static inspection of the v2 parser shows the final hexadecimal token
accumulated into R12D at `0x3ce113`–`0x3ce14c`, shifted right 16 at
`0x3ce176`, stored as the relation seed at `0x3ce240`, and passed to native
NoiseGen reset at `0x3ce24d`–`0x3ce250`. These observations are separate from
the earlier retained REA process evidence. This explicit v2 seed path replaces
the v1 relation-index inference for Digital. The rack now uses 8/9 and Echo
108/109 at activation, reset and Echo clear. Existing Flux-enabled sessions
therefore follow a different trajectory than 0.26.5; parameter IDs/state format
are unchanged. Standalone legacy Digital still retains its study seed controls.

`tools/compare_native_digital_seeds.py` compares native reset at `0x513100`,
parameter setup at `0x513130` and value generation at `0x513370` with C.
All 40 state bytes match after reset, parameter updates and every generated
value in 576 cases / 36,864 values. The native v2 setup calls `powf` at its
shaping/compensation conversion points, while the v1 port used double `pow`
there. `rs_noisegen_set_params_v2` and `rs_digital_flux_tick_v2` preserve the
v2 float conversions for the rack without altering legacy callers. These
primitive comparisons do not reconstruct the original full model scheduler.

## v2 Digital Flux Drive composition

`tools/compare_native_digital_flux_v2.py` compares the complete native noise
Drive loop at `0x3b39b0` with `rs_digital_flux_tick_v2`. Two synthetic relation
records use the shipped main and Echo seed pairs and the native callback-based
store interface. Upstream values are independently evaluated in Python from
the shipped resource formulas, with explicit float rounding. Coefficient
invalidation is supplied explicitly before each tick; it is not generated by
an original ModelStore notification graph.

Across 14 scenarios at seven rates, 7,168 ticks agree exactly in both 40-byte
generator states, 14,336 noise outputs and 14,336 derived rate/bit targets.
Cases include zero Flux, Amount and Magnitude, balance endpoints, varying
controls and 42 generator soft resets via the native pending-reset flag.
The report is `digital-flux-v2-validation.json`.

`MacroSetupFunctions.lua:547` connects the soft-reset counter only when the
audio-test tools are enabled; production setup supplies -1 there. These probe
resets therefore exercise an available native mechanism, not evidence for
resetting production Flux on transport changes. The test does not execute
the original full model scheduler or prove host-startup timing.
