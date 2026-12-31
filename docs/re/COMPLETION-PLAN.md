# Complete RC-20 v2 reconstruction plan

Baseline: Color Rack Native 0.3.0, audited 2026-12-17. This document supersedes
short remaining-work lists and contradictory historical milestone descriptions.
Target: supplied RC-20 Retro Color v2 2.0.1 x86-64 Mach-O,
SHA256 6d74a315f4ccb55ce5aafb100586718a4b2283443a635475e7c43909f7a34f02.

## Completion contract

Deliver a C DSP implementation and usable CLAP containing the original audio
features and their controls, with original behavior established by reproducible
comparisons. Passing our own host tests establishes internal consistency only.
A numerical slice supplied with synthetic defaults does not establish startup,
whole-module, whole-graph or original-host equivalence.

The existing work is retained: movable main/Echo routing, native PatchBay fade,
64-frame batching, much of Wobble/Distort/Digital DSP, fixed Noise paths, v2
Magnetic core, shared primitives, state migration and CLAP build/test harnesses.
Those parts need the remaining coverage/integration below, not blanket rewrites.

For every task: retain source/native addresses, artifact hashes, actual executed
scope, comparison result, limitations and a reproducible command. A task closes
only with the acceptance evidence specified for its workstream. No progress
percentage or completion date is defensible before the broken reference probes
and full feature inventory are resolved.

## A. Authoritative inventory and reference harness

- A01 Produce a machine-readable inventory of every shipped audio mode, control,
  option, default, range, curve, units, enable/mode gate and main/Echo copy. Use
  FxModules, Config, AutomationConfig, BlockSystemConfig and LatencyConfig,
  including controls omitted from the original host automation list.
- A02 Map that inventory to C APIs, CLAP IDs, persistence, implementation and
  evidence. Mark absent controls, hard-coded defaults, approximations and
  untested contexts individually. Keep legacy-v1 evidence distinct from v2.
- A03 Consolidate stale ledgers: remove claims that Magnetic is still the old
  rack kernel or Noise gain smoothing is unported. Identify historical sections.
- A04 Replace ad hoc native image mapping with a reusable segment-aware fixture:
  virtual sizes/zero-fill, rebasing, imports, alignment, ownership and teardown.
  The current hard-coded 0x1b00000 reservation is a repair, not a complete loader.
- A05 Repair Codec's supplied channel state/ABI until a neutral input produces
  the expected nonzero delayed output. Zero output is currently a failed probe.
- A06 Repair Space loader's supplied WAV/config/worker state until a 1024-frame
  capture produces the correct prepared length. One zero frame is currently wrong.
- A07 Define comparison contracts before acceptance: exact bits for proven exact
  paths; explicitly justified numerical error bounds where FFT/platform arithmetic
  differs. Record alignment and latency separately; prohibit fitted gain/offsets
  from concealing unexplained discrepancies.

Acceptance: complete inventory without unclassified audio items; repaired probes
with impulse, silence and deterministic stereo fixtures; stable repeated runs.

## B. Constructor, model and lifecycle reconstruction

- B01 Recover engine, Store, block/container and model-wrapper constructor defaults
  and side effects, including Store+0x204 seed initialization.
- B02 Establish actual Lua include/boot, parameter creation, block construction,
  metadata registration and observer registration order. Lua pairs does not prove
  a total order; measure the relevant runtime or original iteration implementation.
- B03 Recover relation attachment and first notification/flush ordering, including
  StaticAudioMakros, AmountGatedEnables and the complete dependency graph.
- B04 Determine pre-audio NoiseGen ticks, seed resets and the initial LFO, smoother,
  filter, ring, gain and wet/dry histories for every main/Echo instance.
- B05 Implement a deterministic C initialization/control transaction layer matching
  the observed externally relevant ordering; reproducing Lua itself is optional.
- B06 Validate cold create/activate, warm reset, stop/start, deactivate/reactivate,
  state/preset load before and during activation, rate/channel/offline changes.
- B07 Complete FreeRunningMode reuse behavior and actual loader readiness semantics
  if supported; preserve default normal full preparation and existing wait evidence.
- B08 Validate first rendered samples against unmodified initial histories rather
  than manually aligning native and C states to convenient shared values.

Acceptance: reproducible initial-state snapshots and first-audio comparisons for
all modules/copies and lifecycle transitions; no unexplained priming ticks.

## C. Graph scheduling, activity, bypass and timing

- C01 Connect recovered port/gain wake primitives to actual graph traversal,
  timestamp driver records and per-link activity/cached buffer ownership.
- C02 Complete port merge/channel conversion, repeated timestamp caching,
  reentrancy, silence/tail exhaustion and wake propagation for all relevant nodes.
- C03 Include real root taps/visualization/measurement drivers when they influence
  processing lifetime; resolve all registration and manager ordering effects.
- C04 Reproduce global/module bypass gain ramps, continued processing versus
  suspension and state resumption. Zero final gain alone does not mean freeze.
- C05 Match 64-frame model synchronization and parameter latching at arbitrary
  host event offsets, including pulses and multiple events within one batch.
- C06 Verify transport stop/start, seeks, loops, discontinuities, tempo changes,
  supported tempo ramps and offline processing across the assembled graph.
- C07 Complete dynamic latency propagation for Codec, oversampling and every rack
  order, including Wobble phase correction, post Noise, Echo and global dry bypass.
- C08 Compare rack rewires during tails, repeated/reversed requests and simultaneous
  mode/oversampling changes; preserve already verified PatchBay behavior.

Acceptance: native graph scenarios for bypass/silence/rewire/restart, deterministic
host partitions, correct reported and measured latency, no duplicate/missing ticks.

## D. Noise playback and composition

- D01 The rack uses the recovered Store counter and default random-seek rule.
  Confirm whole-plugin Store allocation order and internal RandomSeekEnable
  transitions on the original.
- D02 The rack uses native-verified stack selection, supplier/refill/resampling
  history and loop seams for the 33 shipped samples. Confirm full playback in
  the original host, including resource readiness.
- D03 Validate type change, unavailable/loading capture, reset, seek, enable and
  silent/stopped transport behavior without invented playback advancement.
- D04 Verify native sample/stack makeup, amplitude ramp application and the exact
  ordering of sample gain, Tone and Follow multiplication.
- D05 Compare complete pre/post Noise, cuts, ducking, amount/Flux gates and post
  latency compensation, with the original graph and independent modulation banks.
- D06 Confirm asset bank installation/discovery, missing/corrupt resource handling,
  immutable audio-thread access and predictable asset readiness.

Acceptance: all 33 textures at equal/unequal rates across seams and transitions;
main/post seed/reset histories and complete noise output agree within A07 rules.

## E. Magnetic completion beyond the integrated core

- E01 Validate native tempo sync, note periods, seeks, latency correction and phase
  offsets across all shapes; extend current active/free-rate audio comparison.
- E02 Validate silence, zero-depth but nonzero wear, disable/re-enable, filter tails
  and smoother restart; remove reliance on supplied always-active context.
- E03 Expose/connect shape, warp, morph, Volume/Filter, filter minimum/resonance,
  sync and note period, in addition to current Amount/Balance/Flux/Rate/Stereo.
- E04 Wire surrounding Focus split/remainder, shared Loss cutoffs and mode gates,
  plus main/Echo copies and their latency/context differences.
- E05 Validate resource conversions, constructor defaults and dynamic combined
  controls with the Flux bank; cover full stereo and wear/dropout extremes.

Acceptance: native complete Magnetic composition and main/Echo integration across
free/sync, Focus, filter-only/mixed, silence, automation and lifecycle cases.
The current 252-case core comparison remains a useful subset.

## F. Codec audio and Loss mode container

- F01 Establish native FFT size rule, window, hop, normalization, queue/overlap-add
  arithmetic and exact startup/tail latency after A05 repairs the fixture.
- F02 Implement and compare neutral analysis/synthesis and reset/drain behavior.
- F03 Port lossy threshold, mask/tilt, magnitude quantization, envelope extraction,
  formant shift and stretch, including all native limits and conversions.
- F04 Port hard-bin cutoff and soft prefilter modes with their histories.
- F05 Port Blur phase/random-motion history and deterministic RNG call order.
- F06 Port packet-repeat Glitch, packet size/variance/transient behavior, FFT freeze
  alternative and concealment/interpolation histories with channel-specific seeds.
- F07 Implement Codec Flux seeds15/16, gating, triangle allocation, makeup, Mix,
  parameter smoothing and main/Echo copies.
- F08 Add Loss Mode switching/default Codec selection, aligned bypass/dry path,
  shared proxy controls, Focus/Cut, tails and latency-preserving transitions.
- F09 Add every Codec control to the public DSP API, CLAP and persisted state.

Acceptance: native neutral and feature-isolated audio, combined effects, packet/
freeze events, then complete Loss mode switching/main/Echo renders. Similar-sounding
STFT processing is not sufficient to close native Codec equivalence.

## G. Native Space and Tone convolution

- G01 WAV decode and numeric normalization match the native reader and worker.
  Verify capture gain publication under whole-plugin loading and swaps.
- G02 Recover stretch and rate conversion, interpolation, sample count/rounding and
  edge samples; repair/validate the loader before adopting provisional formulas.
- G03 Recover FadeStart/FadeEnd/decay, fixed-decay options, truncation and operation
  order relative to resampling and normalization.
- G04 Compare native partitioning, FFT arithmetic and convolution latency; decide
  whether the full-FIR helper meets A07 or requires a native arithmetic port.
- G05 Prepare/load all 32 full captures safely for the rack, replace sparse tables
  in the fidelity build and support supported rates/stretch/decay combinations.
- G06 Reproduce asynchronous readiness, IR swap fade/tails and native controls
  declared unsafe for automation; move allocation/transforms off the audio thread.
- G07 Validate complete Space Classic and convolution paths, Flux, predelay,
  filters, pan/width, ducking and independent Echo return under transitions.
- G08 Both Tone slots support the shipped captures with verified numeric preparation.
  Verify original polarity, crossfades and tail-preserving changes.

Acceptance: every full capture and option, rate/stretch/decay extremes and swaps,
then original Space/Tone complete audio. The standalone direct-FIR oracle proves
our FIR implementation only; it does not prove the native loader or whole effect.

## H. Wobble, Distort and Digital closure

- H01 Integrate native Wobble activity/Focus/silence behavior into the rack; the
  separate Native Batches module currently has coverage the rack does not inherit.
- H02 Close Wobble full model/startup and transport transitions, main/Echo rates,
  simultaneous modulation/shape changes and upstream Codec latency correction.
- H03 Audit all nine Distort characters and their complete v2 controls/gain/Flux/
  filter/oversampling paths. Extend isolated or v1 comparisons to dynamic full-v2
  main/Echo compositions wherever evidence is incomplete.
- H04 Verify Digital rate/bits, drive, smoothing/sputter, Focus/Cut, Mix and Flux
  as a complete v2 module through history/reset/enable/automation transitions.
- H05 Resolve each discrepancy found by A02; retain exact proven primitives and
  avoid treating missing integration coverage as a requirement to rewrite them.

Acceptance: every inventory mode/control has full-module native coverage plus
main/Echo integration, startup and activity cases. No legacy fixture silently
serves as evidence for a changed v2 path.

## I. Echo, master dynamics and remaining global audio

- I01 Compare/port complete native Echo taps/interpolation and changing delay times,
  tempo-sync/link rules, Scrub smoothing, feedback and latency compensation.
- I02 Validate grain scheduler/reader, pitch/reverse/inversion probabilities, voice
  limits, seeds, overlap behavior and simultaneous grain/Flux controls.
- I03 Validate Throw/Clear gates, hold/release ramps, ducking, wet solo, stereo
  width/ping-pong, loop effects/order and independent Space return together.
- I04 Replace or validate study compressor/maximizer against native processes
  0x4ecce0/0x533d20; cover input/output placement and Noise sidechain/mix ordering.
- I05 Recover/validate native loudness/presence meter integration, gating, publish
  cadence, Match hold/reset and output-gain correction.
- I06 Compare complete Varispeed/tape slowdown/resync/mix/transitions and histories;
  expose missing shipping controls identified by A02.
- I07 Verify complete master EQ, cut slopes/Tone modes, gain/width smoothing,
  SoftClip and its bypass/delay, across stereo and supported rate/OS combinations.

Acceptance: feature-isolated and combined native audio/meters, long feedback and
tails, extreme valid controls, transport and bypass transitions without drift.
These are real remaining obligations, not covered by the four recent work areas.

## J. Controls, state, presets and CLAP delivery

- J01 Expose every missing audio mode/control from A02 with correct enum/text,
  units, logarithmic/fit curves, defaults, gates and main/Echo fan-out. Include
  independent Echo sync values, extended Magnetic and all Codec controls.
- J02 Preserve stable existing CLAP IDs; version new state, migrate old study
  sessions deliberately, and document changes in reconstructed DSP behavior.
- J03 Restore all persistent audio-relevant state and define intentional transient
  commands; test malformed/partial loads and load-versus-processing ordering.
- J04 Implement compatible preset semantics and required version migrations,
  snapshot/reset behavior and asset references. Original DAW project identity
  compatibility with a different plugin format/ID is not presumed.
- J05 Finish original functional feature parity for preset/randomization, MIDI or
  modulation bindings only where shipped inventory establishes audio requirements;
  UI-only conveniences are tracked separately below.
- J06 Audit CLAP threading, events, in-place/constant buffers, supported audio
  configurations, tail/activity reporting and render/latency restart behavior.
- J07 Guarantee no audio-thread allocation, file access or locking across enabled
  modes and asynchronous resource changes; bound memory/CPU and feedback behavior.
- J08 Run official CLAP validator and real-host lifecycle/state/automation checks;
  harden build/install resource discovery and error handling.
- J09 Produce and verify supported Linux/macOS architectures and any promised
  Windows target; test C compiler differences, sanitizers and release packaging.
- J10 Refresh the reference-resource build and validation reports after DSP changes;
  identify which captures require locally supplied assets and package accordingly.

Acceptance: complete public feature map, round-trip/migrated state, functional
presets, validator/host checks and reproducible usable release artifacts.

## K. Original-host acceptance and final closeout

- K01 Obtain an execution environment able to load this exact original macOS v2
  target. Current Linux-only environment has no linked macOS host. This blocks
  whole-plugin acceptance, not local implementation or numerical fixtures.
- K02 Build a paired original/C render harness that sets identical physical controls,
  transport, resets/seeds, sample rate and input; capture actual reported latency.
- K03 Render isolated modules/modes, combined rack orders, all main/Echo paths,
  automation, bypass, state/preset reload, rate/offline and transport transitions.
- K04 Cover impulses, noise, tones, sweeps, transients, silence, stereo/antiphase,
  real audio and long feedback/reverb tails with bounded peak/energy checks.
- K05 Investigate every residual using earlier ledgers; add regression cases and
  repeat affected comparisons until all completion criteria pass.
- K06 Publish final per-feature evidence matrix, known numerical/platform limits,
  resource/setup instructions and release artifact hashes. Do not mark the plugin
  complete while required inventory rows or original-host comparisons remain open.

Acceptance: reproducible whole-plugin comparison report and a closed mandatory
backlog. The local release test suite establishes the candidate baseline.

## Dependencies and execution structure

A01–A04 establish the scope and trustworthy harness. B and C establish common
initialization/timing needed for final comparisons. D, E, repaired F and G can
proceed independently; H and I close the previously overlooked audio areas.
J integrates each validated workstream continuously. K01 should be resolved early
because it is an external environment dependency; K02–K06 are the final gate.

Critical dependencies: A05 -> F01–F09 -> full Loss/Codec latency in C07;
A06 -> G01–G08 -> full rack Space/Tone; B01/B04 -> D01 and startup equivalence;
B/C + D–I + J -> K02–K06. No workstream's local success closes another's gate.

Execution deliverables are complete workstreams, not an arbitrary number of tool
calls or another sequence of tiny version bumps. Track tasks by the IDs above,
with evidence links and open/implemented/validated/integrated/accepted status.
Implementation, native validation and rack integration are separate states.

## Current execution order

The [execution ledger](execution-ledger.json) tracks all 79 tasks. The local
baseline includes 33 passing release tests, 522 full-resource renders, and a
Linux callback audit covering allocation, file opens, and mutex acquisition.
Local packages include the Linux rack and cross-built macOS arm64/x86_64
bundles. [Progress and evidence](execution-progress.md)

1. **Finish local graph and DSP work.** Prioritize constructor-observable
   initialization, graph activity and batch timing (B–C). The rack now uses
   the native gain ramp, main Wobble and Magnetic activity handling, the
   preparation guard, and native master dynamics across input, Echo feedback,
   and output. Complete graph and lifecycle validation, Echo and master
   comparisons (I), and the remaining module compositions (D–H). The local
   suite now exercises all nine Distort characters and Digital v2.
2. **Finish delivery work in parallel with DSP integration.** Reconcile the
   control inventory and preset behavior (A02, J01–J05). Complete the realtime
   and host contract audits (J06–J08), refresh release artifacts, and verify
   installed assets and supported platform builds (D06, J09–J10).
3. **Run final original-host verification.** The Mac link attempt was blocked
   by HTTPS reachability. Resume K01 when a reachable Mac endpoint is available,
   then run the paired harness from startup and isolated modules through combined
   rack orders, lifecycle transitions, and long tails (K02–K05). Publish the
   evidence matrix and release hashes after resolving the measured discrepancies
   (K06).

## Optional product work, outside mandatory C DSP + CLAP fidelity

A dedicated native-rack GUI is absent (the old Distort editor is excluded from
the native build). A functional editor, preset browser, meters, resizing and
accessibility may be built if a finished graphical product is required. Reusing
original artwork/branding, reproducing marketing/UI layout, extra formats,
installers/signing for unpromised platforms and additional creative features
are separate scope; they do not substitute for audio acceptance above.
