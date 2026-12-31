# Historical native follow-up: Noise playback, Magnetic audio and startup order

This page retains earlier investigation snapshots. Current implementation and
repaired Codec/Space evidence are in [execution progress](execution-progress.md).
Statements below about probe failures and missing Magnetic controls describe
their historical stage and do not determine the current backlog.

## Implemented and checked

Color Rack Native 0.2.1 applies the original once-per-64-frame Noise amplitude
ramp. `noise_playback_v2.c` matches original instructions 0x558d85..0x558eef
across 36,864 ticks at nine rates, including retargeting, minimum steps and
rate-dependent slew limits. Original numerical preparation supplies the native
comparison coefficients. The rack now also gates Noise on enabled AND scaled
amount greater than zero, and gates ducking on a positive Duck threshold, as
specified by Config.amountGatedEnables and syncAmountGatedEnables.

The same helper reproduces the original seeded seek calculation at
0x558c14..0x558d84: 1,233 cases match with supplied constructor seeds and source
lengths. Positions are quantized to 64 source frames. The helper is deliberately
not wired to an invented constructor seed. The existing rack still begins its
texture playback at frame zero. Source refill and loop seams remain open.
See [native playback comparison](noise-playback-v2-validation.json).

The isolated `magnetic_v2.c` core now passes 252 original cFlutter audio cases:
seven rates, all 12 shapes, filter crossfades 0/.5/1, changing Warp/Morph and
wear/filter targets, and irregular callback partitions. All 1,032,192 channel
samples match bitwise. This fixture uses active input, free rate, supplied
physical targets and aligned initial histories. It does not cover sync, seeks,
silence/re-enable, surrounding Focus, constructor defaults or complete rack
integration. The rack continues using the older Magnetic audio path until
those adapter and lifecycle obligations are resolved. See
[Magnetic report](magnetic-v2-audio-validation.json).

## Constructor ordering: established boundary

The retained AudioBoot resource executes AlwaysPushAutomationToHost creation,
Config/AudioConfig/LatencyConfig includes, DoSyncEveryBatch creation, then
initConfigParams and initAudioParams. initConfigParams creates macro parameters,
Flux parameters, macro-controlled parameters, remaining Flux-controlled
parameters, remaining config parameters and preset/snapshot membership in that
sequence. initAudioParams constructs amount gates, macro/Flux synchronization,
macro-controlled and Flux-controlled synchronization, and remaining parameter
relations; it commits StaticAudioMakros, commits AmountGatedEnables, then calls
flushModelSync. Several internal enumerations use Lua pairs, so source order
alone does not establish a total parameter or notification order.

Native Noise constructor 0x556bf0 initializes its wrappers before registering
Noise parameters and obtains the random-seek seed through Store virtual slot
+0x88, storing it at Noise+0x334. The concrete cStore vtable at 0x180bed0 maps
that slot to 0x615240, which reads Store+0x204 and returns it. This is a getter,
not an incrementing seed allocation. The actual Store seed initialization and
complete engine/Lua/observer execution order remain unresolved. Flux seeds
1/2 versus 101/102 therefore do not establish distinct playback-seek seeds.
REA constructor evidence is retained in analysis/toolchain/noise-v2-ctor-rea.json.

## Codec and native Space: provisional work

Saved probes and REA extracts remain available for Codec channel preparation /
processing and the Space IR loader. A rerun of the saved combined probe command
terminated with signal 11 after Codec preparation. Neither probe currently
supplies a retained passing comparison, and neither is added to the build or
claimed as validated native behavior. The interrupted investigations' proposed
FFT/window/latency and IR normalization/fade findings need repaired fixtures
before implementation or changes to exported captures.

The optional full captured Space FIR API remains at its documented matching-rate,
unit-stretch/full-decay boundary. Constructor ordering, full Codec audio, native
Space preparation and whole original-plugin host comparison remain unfinished.

## Color Rack Native 0.3.0 integration follow-up

Both main and Echo Loss now call the new rs_magnetic_v2 core. LOSS_RATE maps
through the resource's fit-three metadata (6/20/30 Hz); existing Loss controls
supply the recovered v2 Flux targets, stereo phase and wear stereo. The adapter
uses active input, free rate, default shape1/warp.5/morph0 and Volume routing.
The current UI does not expose Magnetic tempo sync, FilterXfade or Focus controls.
Those features and original graph silence behavior still need adapter work.
State parameter IDs and format remain v16. The standalone older Magnetic study
module retains its existing kernel.

The assembled host suite passes after the replacement, covering main/Echo
routing, all120 permutations, reset and callback partition independence.

The Codec and Space probes now reserve a zero-filled image region through
0x1b00000. Previously they mapped only the on-disk bytes, while native code
accesses Mach-O zero-fill storage: a captured Space fault was at 0x4f7135,
reading image+0x1a22fc1. This was a fixture memory-mapping error. With the larger
mapping, both smoke commands terminate successfully. Their outputs are still
incorrect (neutral Codec produces no impulse output; the Space probe returns
one zero frame for a1024-frame supplied capture). These are incomplete probes,
not passing DSP comparisons. Reconstruct their remaining state/ABI inputs
before deriving window, gain, decay or resampling equivalence claims.
