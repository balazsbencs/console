# RC-20 reconstruction status

[Complete-plan execution progress](execution-progress.md) and
[79-task machine-readable ledger](execution-ledger.json).

Authoritative full backlog: [Complete reconstruction plan](COMPLETION-PLAN.md).

Color Rack Native 0.3.0 now includes selectable Codec and Magnetic Loss
in the main rack and Echo, independent Echo sync values, selectable Tone
captures, and state v20.
All 112 original host automation entries are mapped. Original-host render
acceptance, live IR swaps and the remaining native module and
initialization work are tracked in the execution ledger.

## Historical milestones

The sections below describe their named snapshots. Claims about unported kernels,
probe failures, control counts, state versions and test totals below are historical;
the complete plan and execution ledger above determine current completion.

Color Rack Native 0.2.1 connects the recovered Noise gain ramp and amount/duck
gates. The isolated v2 Magnetic core matches 1,032,192 native samples in
active/free-rate contexts; rack integration and lifecycle cases remain open.
See [native follow-up](native-followup-v2.md).

[Current remaining-work ledger](remaining-v2.md): implementation, native fixture
coverage and original-host gaps are tracked separately.

The [RC-20 2.0.1 global audio map](v2-global-audio.md) covers the original
master routing, sample rate and buffer handling evidence, and Distort CLAP
host regression coverage.

## Color Rack Native 0.2.0: fixed Noise and remaining native evidence

The separate rack now adds fixed pre/post Noise, all 33 local v2 textures,
independent Flux banks and the corrected v2 Follow threshold. Native fixtures
match 5,308,416 Tone samples, 3,244,032 Follow gains and 14,336 Flux outputs.
Revised v2 Loss modulation replaces the earlier macro bridge and matches
28,672 native Drive outputs plus 7,168 settled resource target cases. Its audio
still uses the older Magnetic kernel; native v2 cFlutter and Codec FFT remain
unported. See [Noise](noise-v2.md), [Loss](loss-v2.md) and
[rack controls and exact scope](color-rack-native.md).

Native graph fixtures now recover gain products, downstream wake propagation,
port replay/reentrancy and timestamp manager updates. Stable zero wet gain can
continue pulling active input; it does not establish a frozen wet graph.
The production adapter retains continuous wet rendering. Full observer/driver
configuration and constructor ordering remain open. See [graph evidence](graph-wake-v2.md).

An optional complete-capture Space FIR API now passes all 32 full captures
against direct convolution with zero added buffering latency. It requires
matching rate, stretch 1 and full decay; it is not installed automatically by
the rack. Native convolution arithmetic, normalization confirmation,
resampling, shortened decay and resource/control preparation remain open.
See [full FIR scope](space-full-ir.md).

All 120 five-slot main/Echo orders remain implemented, with Echo Space outside
the loop and native anti-click switching. State v16 imports v15 with Noise off.
The assembled suite now covers 404 renders and 3,309,568 channel samples per
portable/resource run, including all 33 Noise types and pre/post endpoints.
All 25 release CTests pass. No complete original-host render is claimed: the
supplied original v2 target is macOS Mach-O in this Linux workspace, with no
linked execution environment. Original-host render/reload parity is still blocked.

The original admitted prepare-time model-sync segment now runs in a fixture:
70 prepare calls and 1,260 following bank outputs pass. The rack primes its
Wobble banks and fixes a cold/warm Space predelay initialization difference.
Full constructor/Lua observer ordering remains unresolved; see [startup scope](startup-v2.md).

The original prepare guard now matches 4,608 native cases: reuse requires
FreeRunningMode plus unchanged rate/channel/offline values. Registration proves
FreeRunningMode defaults to zero; normal rack activation therefore still fully
prepares. Stop/start preserves pending batches, and offline mode is exposed
through the CLAP render extension. Another 48 native cases recover the optional
file-gated LoadingData observer pump. See [startup follow-up](startup-v2.md#freerunningmode-preparation-guard-011-follow-up).

## Wobble native batching, Focus and activity recovery

The four remaining integration areas now have a
[code/evidence ledger](wobble-remaining-integration-v2.md). Native model dispatch
and engine batching are recovered and executed in fixtures; preparation zeros
its buffers and the shipped resources select sync-before-render every 64 frames.
The original input detector matches 5,760 classifications. Exact native Focus
leaves match 1,835,008 band and the same number of complementary-remainder
samples; the complete Drive/Focus/Wobbler/remainder composition matches another
1,835,008 samples with silence and disable transitions.

A separate `RetroStudyWobbleNative.clap` 0.1.0 now connects full-batch activity,
Focus and the v2 silence path with 64 samples reported latency. Its 32 controls
include Focus Low/High, and state v6 imports v1–v5. Existing Wobble 0.5.1 stays
compatible. See [adapter behavior](wobble-native-batches.md). Full movable
main/Echo rack wiring, original observer/startup graph and global wake/suspend
remain open; the evidence ledger identifies concrete code locations and tests.

## Standalone Wobble 0.5.1 V2 Macro

Control Mode now offers an opt-in V2 Macro using the six-generator main bank,
resource gain/target wiring and v2-control kernel. State v5 preserves the mode;
v1–v4 sessions retain Direct/Legacy Macro behavior. Host tests cover disable,
bypass, reset, stereo and sample-offset automation in free/synced operation.
See [CLAP behavior and limits](wobble-v2-clap.md). Original model/host lifecycle
and Color Rack integration remain pending.

V2 Macro now has reversible ten-tick enable fades for both Mix and gain,
plus the original smoother-reset ordering on processing restart. A further
917,504 native audio samples match exactly across free/synced disable and
re-enable cases. See [disable/restart evidence and limits](wobble-v2-lifecycle.md).

## Wobble v2 supplied silence context

The C kernel now accepts explicit input activity and ports native tail drain,
exhaustion and active-input resume. Two sets of 1,835,008 native audio samples
match exactly: silence alone and silence combined with disable/re-enable,
across free/synced rates and normal/zero-Wow controls. Portable tests include
native anchors and irregular in-place rendering. The original study CLAP retains its
default active context; the separate Native Batches module now connects the
recovered activity detector and Focus propagation.
See [silence behavior and verification](wobble-v2-lifecycle.md#supplied-input-activity-and-silence-tails).

## Wobble v2 Flux bank

The six declared v2 streams (seeds 3/4/5/6/19/20, feedback +100) now have a
C bank using v2 NoiseGen arithmetic. It matches 43,008 native outputs and all
generator state bytes through the original Drive loop, with supplied gated
gains and soft resets. Another 7,168 resource-equation cases now cover gain
gating, modulation targets and v2 depth curves. See [Flux recovery](wobble-v2-flux.md).
The composed native Drive/Wobbler path now matches 458,752 stereo audio
samples exactly using explicit v2 depth metadata and initial histories.
The C v2-control mode corrects post-warp StereoPhase as well as depth clipping
and bias. CLAP V2 Macro selection is now available; original notification scheduling
remains pending. Version 0.5.1 now matches the native kernel enable/disable
envelope and processing restart; see [lifecycle validation](wobble-v2-lifecycle.md).

## Standalone Wobble 0.4.0 synced audio study

The isolated v2 free-rate cache path is ported and matches 114,688 native
Hz/increment values with supplied physical rates. See [rate recovery](wobble-v2-rate.md).
The isolated sync period/rate/fraction calculation also matches 42,400 native
double values. Latency correction now matches 700 native cases and the full
waveform-offset search matches 2,160 native cases. Both are integrated into
the C delay study and CLAP host transport path. See [synced audio scope](wobble-v2-synced-audio.md).
A complete native v2 kernel fixture now matches 1,748,992 synced audio
samples exactly across 84 cases, now including simultaneous Mix/Wow-depth/
Flutter-depth and independent left/right Warp/Morph/shape changes, with
original native coefficient preparation. Changing supplied LFO-noise/noise-scale
inputs and the full depth fade are covered; all frames compare with explicitly
aligned initial histories. The comparison corrected the offset caller
to pass 10/Hz. Startup, Flux and full model/host parity remain pending.

Static v2 recovery now records fourteen smoother histories, Warp inversion,
StereoFlux input selection and reset flags. See [smoothing recovery](wobble-v2-smoothing.md).
The isolated C smoother matches 28,868 native transition ticks at seven rates;
the eight shape histories are now connected to the synced Shapes audio path.
An eight-control C shape layer now adds Warp inversion, StereoFlux selection
and independent histories, with portable reset/transition/validation coverage.
The composed original shape-control instruction region now matches 114,688
control values and every smoother history bit for bit with supplied settled
model inputs. Wow/Flutter depth and LfoNoiseScaler add 43,008 exact native history values.
StereoPhase, actual Mix and activity add another 43,008 exact histories and
14,336 exact compensation dB values. All fourteen smoothers are now ported.
The active kernel loop is confirmed at 64 frames per call; enclosing host
scheduling and full audio parity remain pending.

All twelve v2 waveform shapes, SineSquare morph and phase warp are ported to
C and connected through an optional Wobble engine API. Native comparisons
match 172,704 waveform and 18,504 warp cases exactly. Mixed-buffer and control
transition CTests pass. See [waveform evidence and limits](wobble-wave-v2.md).
Standalone CLAP controls now expose Waveform Mode, both shape selectors and
left/right Warp/Morph plus tempo sync, note periods and latency correction.
States v1/v2 retain Legacy Sine mode; state v4 saves all thirty controls. The rack editor still has no Wobble integration, and full
v2 smoothing/depth/delay composition, native sync lifecycle, Warp/Morph Flux
and Focus remain open.

## Color Rack 0.27.0: Digital Drive and transitions

The rack now exposes Digital Drive in its editor and automation (ID 7079),
with independent preamp histories in main Digital and Echo feedback.
The recovered v2 preamp runs inside the filtered band before quantization.
Its isolated saturation, phase-reversal and slew sequence agrees with
13,500 native samples to within 5.960464477539063e-08. See the
[v2 Digital Drive evidence](v2-global-audio.md#digital-drive) and
[comparison report](digital-preamp-validation.json).

Host regressions cover regular versus 17-frame buffers in both routes at
32, 44.1, 48, 88.2, 96, 176.4 and 192 kHz,
Drive audibility and older-state migration to zero Drive. The v2 preamp
also applies its fixed knee and compensation at zero Drive, so enabled
Digital sounds different from 0.24.0. Drive gain and compensation now
use the recovered shared 10 Hz ramps. Their coefficients and 28,672
transition frames match the isolated native routines exactly at the same
seven rates. Sample-offset Drive automation also renders identically
across mixed host partitions with main and Echo Digital enabled.
The isolated v2 SIMD quantizer and interpolation now match 40,960 input
pairs bit for bit, including signed Sputter offsets and int32 overflow.
See [quantizer validation](digital-quantizer-validation.json). The combined rate-history write, quantization and interpolation also match
36,864 frames, including phase, write position and all 32 history samples after
every frame. See [history validation](digital-history-validation.json).
Focus/Cut recurrences match 32,768 frames and post-quantizer filtering matches
36,864 frames, including all histories, with supplied coefficients. See
[filter validation](digital-filter-validation.json). A synthetic-model comparison now matches eleven control-derived fields exactly
in 896 cases at seven rates, including Focus/Cut coefficients, output-filter
coefficients, rate/bit smoothing, LFO phase, feedback gain and final rate advance. V2 output-filter
multiplication order is corrected in the rack path; standalone legacy
arithmetic is preserved. See [control validation](digital-control-validation.json).
Repeated controls now match another 896 transition ticks, and assembled
stereo DSP output matches 344,064 sample values across changing controls,
unity/driven preamp targets and seven rates. The v2 wet path applies
compensation before output gain, correcting a second operation-order
difference. The native DSP gate and 112 warm resets are covered, along with zero-batch
freezing. Digital now uses the declared v2 Flux seeds 8/9 and Echo 108/109,
and v2 float-power NoiseGen parameters. Another 576 native NoiseGen cases /
36,864 output values match with all state bytes identical. See
[seed and generator validation](digital-seed-validation.json). Full macro
propagation and host-wrapper lifecycle parity remain open. A native v2 Drive
composition additionally matches 7,168 ticks, both generator states and all
14,336 noise outputs/targets with explicitly settled resource inputs. See
[Flux composition validation](digital-flux-v2-validation.json). The standalone
Digital module retains the earlier kernel behavior described below.

## Digital 0.3.0, Wobble 0.2.0 and Magnetic 0.2.0

The C11 Digital engine and Linux CLAP now implement the recovered `cBitColor`
stereo path with both Focus and Cut modes, native decreasing Fit3 curves,
normalized rate smoothing, internal LFO, gain compensation and reset behavior.
The CLAP adds Amount, Rate/Bits Balance, Magnitude and Enable alongside the
physical study controls. Flux now uses two native-verified generators at the
recovered sample_rate/64 update rate, once per 64-frame batch. It has explicit
study seed controls because production relation-table seed indices are unknown.
IDs 1000–1019 remain stable; Flux/seeds use 1020–1022. Version 1/2 states load
into state format 3 with defaults for new controls.

The isolated native Digital kernel comparison passes 90 cases / 368,640 samples
with maximum and RMS error 0 and no unequal samples. Cases cover 44.1/48/96 kHz,
Focus/Cut, physical and normalized control paths, internal modulation,
batch-aligned parameter updates and reset. Inputs include tones, impulse pairs,
silence, transients and signals exceeding nominal full scale.

Independent native comparisons also pass:

| Port | Tested scope | Result |
| --- | --- | --- |
| Fit3 / log curves | 4,004 evaluations | Float bits identical |
| Triangle / curved triple / modulation styles | 21,665 cases | Float bits identical |
| FromTo mapping | 20,007 evaluations | Float bits identical |
| Composite Flux + Digital | 3,072 ticks / 393,216 audio samples | Zero error; noise state bits identical |
| NoiseGen reset / params / values | 2,176 cases, 6,528 updates, 417,792 values | Output bits and 40-byte state identical |

The CLAP validator passes 33 tests; 11 tests skip unsupported optional
extensions. Release and ASan/UBSan CTests pass. Host checks include lifecycle,
repeated activation, separate instances, short state reads/writes, rejected
truncated state, old-state migration, seeded Flux state round-trips, in-place stereo, sample-offset events and
same-time macro events in either order. DSP partition/reset checks cover both
filter modes, normalized controls and LFO across arbitrary buffer sizes. Flux
host checks also compare irregular versus 64-frame buffers and repeatable reset,
including disabled Digital intervals while the model noise generators advance.

## What the comparisons establish

- Reference: supplied RC-20 1.0.5 macOS x86_64 slice, identified in
  [reference-manifest.json](reference-manifest.json).
- Linux runs isolated hash-pinned machine-code functions with synthetic state,
  reconstructed callbacks and system libm. No plugin constructor, macOS runtime,
  original editor, resource scripts or installer executes.
- Original Digital process: `Block::cBitColorBlock::processAudio`, `0x345df0`.
  Original Scale_Fit3/Scale_Log callbacks execute for normalized controls.
  Updates occur at the native kernel's 64-frame boundaries; the synthetic model
  explicitly supplies the resulting parameter/cache values.
- The tests establish kernel and helper behavior. Original Model observer
  invalidation, full dependency propagation and host automation timing are not
  reproduced by these fixtures. The CLAP applies host events at sample offsets;
  that adapter behavior is tested against the C engine.
- Macro wiring and native arithmetic now compose with original Drive and
  Digital in the Flux harness. That harness settles upstream notifications
  explicitly before each tick; it does not reconstruct the complete ModelStore
  scheduler. Full original macro-driven host renders remain pending.
- The shared NoiseGen and relation functions are connected to Flux in the CLAP.
  Native generator seeds are complete relation-record indices. Production
  indices remain unknown; the study explicitly defaults to seeds 0/1. The
  recovered engine calls sync before each 64-frame render at sample_rate/64,
  and also during prepare. Study startup/reset semantics remain distinct from
  the original's unverified model initialization sequence.
- CLAP Bypass freezes both Digital and Flux. Macro Enable freezes the Digital
  kernel while Flux advances. Physical mode freezes Flux. These host adapter
  choices are tested; complete original graph lifecycle behavior is unverified.
- Comparisons use Linux libm for native and ported functions. They do not
  establish macOS libm rounding or Windows/macOS cross-build equivalence.

Wobble is now a second independent C/CLAP module, matching 46 native cases /
3,670,016 audio samples with zero error. It includes wow/flutter oscillators,
variable delay and interpolation, smoothing, stereo phase and enable fades.
Amount/Balance/Magnitude, Stereo and the two Flux paths now compose with that
kernel, matching 54 native scenarios / 9,437,184 samples with zero error, using
explicit seeds and settled notifications. Production seed indices and full
original model timing remain open. See [Wobble implementation](wobble-implementation.md),
[macro integration](wobble-macro-integration.md) and
[wobble-validation.json](wobble-validation.json).

Magnetic has an independent C kernel and CLAP with direct inputs and recovered
Amount/Balance/Magnitude/Flux/Dropouts mappings. Its direct kernel matches 76
native scenarios / 6,619,136 samples; the four-generator macro composition
matches 60 scenarios / 10,223,616 samples, both with zero error under GCC and
Clang. Production seeds and original model timing remain open. See
[Magnetic implementation](magnetic-implementation.md),
[macro integration](magnetic-macro-integration.md) and
[validation](magnetic-validation.json).

Drive Cores 0.5.0 exposes the recovered Tube Pair, Air Pressure and Iron
Transformer numerical cores. Across 187 scenarios / 1,040,384 samples per
compiler, outputs match the isolated native cores with zero error under GCC
and Clang. Processor mode now adds the recovered stereo frequency split,
output filtering, gains and smoothed mix; see
[Magic processor](magic-processor-implementation.md). The inspected path has no
internal oversampling stage. Chain mode now adds the three-character gain stages and settled Flux/Mix
routing with independent engine histories. See [Chain integration](dist-chain-integration.md).
Classic mode now adds the recovered Crunch/Heavy/Zap single-band processors,
including focus filters, output lowpass, band gains, Mix and Reference Level.
Classic Chain mode adds their recovered preset EQ/gain paths and seeded Flux
with settled 64-frame routing. Original complete host graph timing remains
pending. See [Classic implementation](classic-implementation.md) and
[Classic chains](classic-chain-integration.md).
See [Drive Cores implementation](drive-cores-implementation.md) and
[validation](drive-cores-validation.json).

GitHub Actions builds all six Linux modules and universal arm64/x86_64 macOS
bundles. Host tests run on the CI runner architecture; the workflow verifies
both Mach-O slices and preserves bundle structure in uploaded ZIPs. The
complete RC-20 chain remains pending.

## Recovered module graph

`FX_GUIBoot.lua` defines `masterFXSpec` and its connections. Main serial order:
input gain → Wobble → Distortion blend → Digital → Space → optional master
filters/tone → Magnetic → Width → output gain. Noise has switchable pre/post
routing, with a sidechain-driven compressor in each noise container.

| User-facing effect | Actual block(s) | Implementation status |
| --- | --- | --- |
| Noise | cNoiseFX + cSimpleComp, fixed pre/post | Native rack uses 33 v2 textures, two Flux banks, Tone/Follow/cuts/duck. Original stack timing, random seek, level smoother and whole-graph scheduling remain open |
| Wobble | cWobbler | Stereo kernel and seeded macro/Flux graph native-tested; original model timing pending |
| Distortion | cPlugChain + cGain blend | Six character DSP chains with settled Flux; original graph timing pending |
| Digital | cBitColor | Focus/Cut, curves, LFO, dynamic updates/reset and seeded Flux implemented; full model pending |
| Space | cResoX | Stereo C processor with Direct and Macro CLAP modes and seeded Flux. Original model timing pending |
| Magnetic | cFlutter | Stereo kernel and four-generator macro graph native-tested; original model timing pending |
| Global | cPlugChain filters/tone + cStereoWidth + graph gains | Graph recovered; DSP pending |

The binary also contains generic `cSampleDegrader` and `cSimpleReverb` blocks.
They are not the Digital and Space implementations selected by this graph.
Their exploratory decompilation remains in `analysis/re/` for provenance.

`Config.lua` contains 58 literal host automation declarations, indexed in
[automation-declarations.json](automation-declarations.json). These declaration
indices are not yet verified VST parameter IDs; the study uses distinct CLAP
parameter IDs 1000–1019.

## Evidence and reproducibility

REA 6.8.0 with Ghidra 12.1.4 analyzed the thin slice through a project-local MCP
client. Ghidra and JDK 21 were reused from the existing local cache. No global
MCP registration changes were made. The session was exported and closed.

Local retained artifacts:

- `analysis/re/evidence.json` and `reference.rea`: initial 31 Evidence records
  and provider-neutral retained-query snapshot.
- `analysis/re/digital-v3-evidence.json` and `digital-v3.rea`: expanded Evidence
  export and snapshot. Snapshots retain queries, not a complete Ghidra database;
  uncached queries need the engine again.
- `analysis/re/bitcolor-*.json`, `scale-*.json`, `noisegen-*.json`,
  `relation-*.json`, `model-sync-*.json`: static findings and assembly.
- `analysis/re/digital-v3-comparison.json`, `native-curves-comparison.json`,
  `native-relations-comparison.json`, `native-noisegen-comparison.json`: native
  comparison reports against the built Release C library.
- `analysis/re/native-fromto-comparison.json` and `native-flux-comparison.json`:
  FromTo and composite Flux/Digital checks.
- `analysis/re/clap-validator-v3.json`: validator results for Digital 0.3.0.
- `analysis/unpacked/`: CRC-verified extracted resources and manifests.

Implementation notes: [macro resource wiring](digital-macro-findings.md),
[native relation primitives](relations-findings.md),
[native NoiseGen](noisegen-findings.md), [Flux integration](flux-integration.md),
[seed derivation](flux-seed-findings.md). Machine-readable check results and
source/artifact digests: [validation.json](validation.json).

Key REA Evidence IDs:

| Observation | Evidence ID |
| --- | --- |
| Binary overview | ev_f3fc84b2fead91d9561ee798ad3513badd414cd8ea0eeb8d2640f0d888c499a1 |
| Digital process pseudocode | ev_a4512656d87dc79258d3a2590448b67b9169d89394fdd7c4d88524d7273f375a |
| Fit3 scaling | ev_9c3ccc65878e66e1694d13c327c6d05d11aed146b64b4f593f854a3c2f5d7f66 |
| Log scaling | ev_747dbc579cd5a9445f13354081db48fb9bbba62f415dc5cacb30df81698de0d2 |
| Relation arithmetic | ev_2264fcc5e0de6b5be48dd1a2e3722e322008f89988a36f337d31eb583c94db5e |
| Noise generator value | ev_1afa07fad8515c406f89e27218b1ae31878ccb9d1777c1adbdbe1b517ad935f2 |
| Model sync | ev_3aebb6d89864f52e6c31946f2482335d08e842ae93f86f456883134e15c26b93 |
| XPak XOR reader | ev_434fff2bda143c412109a7d0ebfbcdede990355482c8ccd13d404f96d1da14ea |

The script extraction and Linux native-kernel experiments are local tooling
observations, separate from REA's static Evidence. Ghidra reported malformed
instructions and relocation issues in some other functions, including the
root-construction region. Full-plugin execution has not been observed.

## Next work

1. Capture the emitted relation specification to establish original Digital
   seed indices and full dependency order. Match boot/reset sequencing.
2. Capture original macro-driven Digital renders to validate graph notification
   timing and enable/filter-mode transitions beyond settled kernel fixtures.
3. Recover Noise stack scheduling and Flux behavior, then wire
   its pre/post paths in the full chain. Match complete original
   Distortion graph transition timing.
4. Integrate the global graph and original control mappings into a separate
   complete-effect CLAP, then validate full-chain reference renders in a host.
5. Confirm Windows/macOS reference equivalence and add platform builds and a
   real DAW smoke test. macOS CI now supplies universal builds and host tests.
   The supplied Windows DLL is extracted and hashed but
   has not been executed or cross-build matched.


Space 0.1.0 adds the ResoX resonator/all-pass/predelay processor and a direct
CLAP adapter, with physical control metadata recovered from the original
constructor. See [Space implementation](space-implementation.md),
[control findings](space-control-findings.md) and
[validation](space-validation.json). Space 0.2.0 adds Amount, Magnitude and
seeded Flux. Original production seed and full graph scheduling remain open.
See [Space macro integration](space-macro-integration.md).

Noise Ducking 0.1.0 exposes the recovered stereo sidechain compressor
for a host-supplied texture and sidechain. GCC and Clang each match 2,064,384
output sample values and 1,548,288 numerical state bytes against isolated native
compressor calls. See [compressor findings](noise-comp-findings.md).

The C cubic interpolation primitive matches 80,186 values from the
preloaded mono/stereo branch of `cResamplingAudioSupplier::ReadNextStereo`
at `0x39f1b0` on each compiler. REA Evidence
`ev_01018d0594bc0c572e8dda2265d8f4f7f9bc7496059b1bb125039d9abe52e6f0`
and the raw disassembly are retained under `analysis/re/`.
The comparison covers fractional stepping over synthetic PCM. Original source
refill, loop scheduling and exact-rate dispatch remain unverified.

The Noise REA session was saved to `analysis/re/noise.rea` and
`analysis/re/noise-evidence.json`. See [Noise routing and mappings](noise-control-findings.md)
and [NXAC findings](noise-nxac-findings.md) for the 16 texture sources.

The NXAC decoder matches all 5,407 original texture clusters across
22,147,072 float values, including padding. The C player can loop the decoded
PCM at the host rate. It uses whole-clip wrap until the original stack
scheduling is recovered. [Decoder and playback details](noise-nxac-findings.md)

Noise Ducking 0.2.0 adds Samples mode. It preloads local NXAC textures, uses
the main input as the compressor key and sums the ducked texture into the
dry signal. Older states load in External mode. [Asset setup](../BUILD.md#noise-ducking)

Noise Ducking 0.3.0 adds the recovered Tone filter and 64-frame transitions
to Samples mode. Version 1 and 2 states default to neutral Tone. [Tone findings](noise-control-findings.md#tone-dsp)

Noise Ducking 0.4.0 adds the dry-input Follow envelope in Samples mode.
Transport events drive the original zero-Follow gate behavior. Versions 1–3
load with Follow at zero. [Follow findings](noise-control-findings.md#follow-dsp)

## RC-20 Retro Color v2.0.1 Distort

The supplied DMG yielded an x86_64/arm64 VST3 and separate resource packs.
The x86_64 analysis slice has SHA-256
`6d74a315f4ccb55ce5aafb100586718a4b2283443a635475e7c43909f7a34f02`.
The original package and extracted files are local. The installer and Lua
resources were read as data.

- `RC20v2_Config.lua:91–126` identifies six legacy model branches and three
  additions. Selector IDs 0–8 are Crunch, Heavy, Zap, Tube Pair, Air Pressure,
  Iron, Tape, Classic Pre and Porta. The menu presents them in a different
  order, with Tube Pair first and selected by default.
- `RC20v2_BlockSystemConfig.lua:317–542` places the Focus/Cut split before
  Overload, the per-model DynamicBias and the selected distortion. The focused
  band returns through type makeup, a 20 Hz high-pass DC blocker and Overload
  output restoration. Focus adds the original band complement back. Cut drops
  that complement and doubles the one-pole filter stages. Oversampling
  introduces separate alignment paths. Tape also applies phase compensation.
- `RC20v2_FxModules.lua:354–574` defines the Amount-dependent wet input and dry
  mix, per-model makeup gains, and the Overload-to-DynamicBias scaling. The
  Porta scale is 0.01 in the executable Lua declaration.
- `src/dsp/dist_v2.c` implements these settled targets with Flux at zero and the
  shared stereo Focus/Cut split. The filter uses the existing code-derived
  v1 one-pole law, following the v2 resource's description of the shared
  primitive. Cutoff automation, filter state transitions and the coefficient
  law still need confirmation against the v2 native routines.

Retro Study Distort 0.2.0 wires all six legacy kernels into the v2 graph
and applies Flux before Focus and after recombination. The v2 legacy
chain resource specifies two 900 Hz peak stages on either side of Heavy's
nonlinear core. The C engine retains a separate history for each kernel.
The host test compares the adapter with the C engine for every available
character and checks a mid-block control change. Native v2 model parity
and transition behavior still need verification.

Static x86_64 Mach-O inspection identified these primary class tables.
Addresses refer to the SHA-256 slice above.

| Class | Virtual table |
| --- | --- |
| DynamicBias | `0x1803d80` |
| GainMatch | `0x1803ee8` |
| cTapeDist | `0x1809ad8` |
| cTransformerDist | `0x1809ec0` |
| cTascamDistBlock | `0x1809d58` |

Retro Study Distort 0.3.0 adds Overload for the six available characters.
GainMatch at `0x505aa0` runs the envelope follower at `0x4f10e0` on
the mean absolute stereo sample. Its default attack and release are
10 ms and 666 ms with the `exp(-ln(9)/(rate * time))` coefficients
set by `0x505320`. The current gain is
`clamp(1 + 8 * overload * envelope, 1, 63.095699)` before distortion.
After the DC blocker the gain is `1 + 0.7 * (1 / gain - 1)`.
DynamicBias at `0x5041d0` follows the signed mean of the driven channels,
smooths the per-character bias amount with `exp(-2π / rate)`, and adds
the product to both channels. The port retains the previous C engine's
64-frame control schedule. Native parameter ramps, silence shortcuts,
and character-transition behavior still need verification.

The initial REA session identified the artifact. Direct Mach-O inspection
and targeted Ghidra decompilation supplied the processing evidence above.

Retro Study Distort 0.4.0 adds Classic Pre at the host sample rate. The
channel processor at `0x5b6950` applies drive, emphasis, three scaled
`tanhf` stages, inverse emphasis and a 10 Hz high-pass. The batch wrapper
at `0x5b5dd0` sets the stage knee to `0.5 + 3 * saturation` with
reciprocal gain after each stage. The C engine uses the v2 Lua Drive,
Saturation and OutGain mappings with the factory emphasis of 0 dB at
525 Hz and the factory internal bias of zero. The host test exercises it
through the same CLAP and C paths as the legacy characters. Native block
ramps and oversampled processing remain open.

Retro Study Distort 0.5.0 adds Porta at the host sample rate. The
constructor at `0x5b0700` sets the positive and negative knees to
0.55 and 0.50 for stage A and 0.60 and 0.52 for stage B. The processing
routine at `0x5b2d60` rectifies the stereo mean and runs two shared
envelope followers, one on the input and one between saturation stages.
The C port uses the v2 factory controls, the 10 Hz one-pole DC blocker
and reciprocal input gain compensation. The host test also checks block
partition invariance with Porta, Flux and Overload active. Native
parameter smoothing and oversampled processing remain open.

Retro Study Distort 0.6.0 adds Tape as the ninth character at the host sample
rate. The wet path combines the Play hysteresis solver, two-band emphasis,
stereo-linked companding, two head-bump filters and a 10 Hz DC blocker.
The dry and Focus remainder paths have independent phase compensation. The isolated
Play dispatcher and leaf at `0x5ad0c0` and `0x5ae570` matched the C port
bit for bit in output and history across 331,776 samples with changing
Drive, Width and Saturation. The crossover setup at `0x513030`, split at
`0x5a8f20` and phase compensation at `0x5aa570` also matched bit for bit
across 73,728 samples per routine at six sample rates and three cutoffs,
including 9 kHz. The probe compares individual routines and the assembled
Tape wet path through synthetic state. It leaves out the native plugin wrapper
and oversampler.

To reproduce the checks on Linux x86_64, pass the local v2.0.1 x86_64
slice to `tools/compare_native_tape.py --reference PATH`. The probe
verifies the digest recorded above before loading the numerical routines.

The Tape block dispatches to `0x5a55a0` after updating its solver and
companding controls at `0x5a53d0` and `0x5a5220`. The compressor and
expander call the shared gain routine at `0x5aa7b0`. The two compressor bands
use a stereo mean absolute detector and a −15 dB threshold. The two
expander bands use a stereo peak detector and a −10 dB threshold. Both
apply a normalized tanh after the linked gain. The port matches the
gain routine and its envelope history bit for bit over 221,184 samples.
The stereo compressor and expander at `0x5a93a0` and `0x5a9fc0` matched
over 442,368 output samples across both bands and channels.
The two post-solver peaking filters use Q = 1. The second runs at twice
the first's frequency with half its gain in the opposite direction. Their
output and double-precision histories matched over 73,728 samples. The
assembled wet path also matched bit for bit over 73,728 samples, including
drive, saturation and emphasis changes.

Retro Study Distort 0.7.0 adds the v2 polyphase IIR oversampler. The stage
constructor at `0xc539d0` yields transition widths 0.05/0.06 and stopband
targets −90/−75 dB for up/down on the first stage, then 0.10/0.12 and
−80/−65 dB on the second. The coefficients and raw stage delays come
from the isolated constructor. The correction at `0xc1df20` pads the
rate-adjusted delay with a first-order Thiran all-pass for overall
latencies of four samples at 2× and six at 4×. The isolated comparison at
`0xc1e230` and `0xc1e630` matches 98,304 interpolated and 32,768
decimated samples bit for bit over 64-frame processing intervals,
including the fractional correction. Reproduce with
`tools/compare_native_oversampling.py --reference PATH` on Linux x86_64.

The host test covers latency reporting, reactivation after changing
oversampling, delaying host bypass, older saved states and partitioned
processing for all nine characters. The oversampling comparison isolates
the resampler. Full native wrapper parity remains unverified.
