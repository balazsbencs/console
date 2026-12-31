# Native weighted loudness core

`master_loudness_v2.c/.h` reconstructs the native meter numeric core while
leaving the existing study Match adapter unchanged. State follows the original
0x150-byte layout: two biquad coefficient blocks, eight per-channel histories
for each stage, sample rate/channel count, integration frames, feedback,
accumulated energy and peak accumulated energy.

Original numerical preparation0x3b20c0 uses a50Hz high-pass and1500Hz high
shelf, Q0.7071067690849304. Prepare accepts the shelf dB and integration
seconds supplied by the caller. It sets exp(-1/(seconds*rate)) feedback with
at least one integration frame. Reset seeds energy1e-25 and peak0.

Crucially the native accumulation is `feedback*energy + sum(weighted^2)`,
not the normalized double EWMA used by the earlier study implementation.
Readout divides twice accumulated energy by channels*integration_frames,
uses log10f*10-0.6909999847412109, and floors at-300dB. Peak readout uses
maximum accumulated energy, not sample peak. Silent drain processes zero input
through both filter histories and decays the integrator; native tiny-energy
and nonfinite reset behavior is retained. The API supports0–8channels to
match native numeric contexts; normal plugin audio uses two.

Native comparison uses original prepare/accumulate/silent-drain/dB instructions
with supplied numeric objects and Linux math imports. Across28cases (seven
rates, channels0/1/2/8),1,261,568 channel samples plus interspersed73-sample
silent drains, all coefficients used by the filter, every history, energy,
peak and both dB readouts match bitwise. See master-loudness-v2-validation.json.
Zero channels reproduces native readout arithmetic (which can yield positive
infinity); callers should expose normal audio channel counts rather than
present that synthetic edge as a valid loudness reading.

Strict GCC unit tests cover callback partition invariance, readout, reset and
drain. Add master_loudness_v2.c to the DSP library and tests/master_loudness_v2.c
to CTest; link noise_follow_filter.c/noise_tone_coeff.c and libm. No CMake or
rack files were changed by this investigation.

Remaining I05 obligations are model publication cadence, outer block activity,
presence-gating/hold/restart and complete original Match gain correction.
Integration should replace the study meter energy path only after those
caller semantics are established; the supplied-state comparison does not
establish constructor or original-host behavior.

I04 compressor/maximizer remains unresolved. Original compressor4ecce0 calls
oversampling up/down paths and detector4eca10 plus inner processor4edd90;
original maximizer533d20 likewise has oversampling and biquad stages. The
current five-float study envelope/limiter cannot represent these histories.
REA inner-process evidence retained in analysis/toolchain/master-compress-audio-rea.json
contains bad-instruction/control-flow warnings; inspect original disassembly
and repair native state fixtures before translating its large vectorized
cold tails. No approximate replacement is labeled native-equivalent here.

Varispeed already has isolated seven-rate and grid comparisons in the existing
v2-global-audio ledger; I06 original seeks/tempo ramps and I07 complete global
compositions still require additional fixtures and original-host comparisons.

## Meter block and GUI Match follow-up

`rs_master_loudness_v2_block` now reconstructs the numeric outer meter node
0x530440. It consumes exactly64frames, honors the graph activity marker as a
multiplier, and publishes one dB value per block floored at-70. On inactive
input it drains only while the previous reading exceeds-70; it materializes
zero audio and changes the graph marker to1 for that drain. Below the floor
it retains the histories without processing. Integration-seconds changes
recalculate feedback and preserve accumulated energy/histories.
`master-meter-block-v2-validation.json` records3360blocks in21rate/channel
contexts, including1804silent-drain blocks, bitwise matching original code,
state, activity markers, modified buffers and publications. The original model
getter and publication/commit methods are supplied callbacks; this establishes
numeric node cadence, not full model-observer dispatch.

`master_match_v2.c/.h` reconstructs explicit GUI event semantics from shipped
`RC20v2_GUIBoot.lua`450–560 and `LuaSystem/cLoudnessBalance.lua`. Timestamps
are GUI idle seconds. Reopen/close thresholds are-27/-30dB, a gap strictly
longer than1s restarts measurements, gated differences hold, output dB changes
shift held values, and applying Match consumes the measurement and starts a
3s settle lockout. Callers must consume `reset_requested`, reset both meters
and the handler smooth parameters, and invoke these events in original model
notification order. The helper deliberately does not pretend sample counts
are GUI idle timestamps.

`master-match-v2-validation.json` executes the shipped Lua5.1 Match method in
4096cases, including low/zero magnitude and output clipping. C gain calculation
agrees within3.553e-15dB (predeclared1e-12 tolerance). Other GUI event transitions
are source reconstruction, not yet complete differential validation. The
caller supplies the physical output gain limits, and must supply the original
handler's one-second envelope-smoothed differences and separately throttled
readout. Native peak-presence DSP, envelope follower publication/observer order,
and rack integration remain open. No compressor/maximizer equivalence claim
changes from this work.
