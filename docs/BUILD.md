# Build the CLAP study modules

This milestone implements the **stereo Digital DSP**, including Focus/Cut,
internal modulation, normalized curves, Amount/Balance/Magnitude mapping and
seeded Flux, in a standalone C11 library and a Linux x86_64 CLAP effect. The complete RC-20
signal chain is still in development. See [re/STATUS.md](re/STATUS.md) for the
exact fidelity boundary and remaining work.

Wobble is now a second independent C DSP module and CLAP. Its oscillator,
variable delay, interpolation, smoothing and enable behavior match the isolated
native kernel across 46 cases / 3,670,016 samples with zero error. Wobble 0.2.0
adds Amount/Balance/Magnitude, Stereo and two distinct Flux
paths, verified over another 9,437,184 composite native audio samples. Its
production seed indices and full original notification timing remain open.
See [Wobble fidelity notes](re/wobble-implementation.md) and
[macro controls](re/wobble-macro-integration.md).

The GitHub Actions workflow builds all nine plugins on Linux and macOS. The macOS
job builds universal **arm64 + x86_64** bundles, runs host tests, verifies both
slices and bundle metadata, and uploads ZIPs preserving the `.clap` bundles.
Download them from the `RetroStudy-macOS-universal` artifact on a successful
[workflow run](https://github.com/balazsbencs/console/actions/workflows/build.yml).
Native reference fixtures are local-only and are not required by CI.

Build with GCC or Clang and CMake 3.20 or later:

```sh
cmake -S . -B build-release -DCMAKE_BUILD_TYPE=Release
cmake --build build-release -j2
ctest --test-dir build-release --output-on-failure
```

The modules are `build-release/RetroStudyDigital.clap` and
`build-release/RetroStudyWobble.clap`, plus
`build-release/RetroStudyMagnetic.clap`,
`build-release/RetroStudyDriveCores.clap`,
`build-release/RetroStudySpace.clap` and
`build-release/RetroStudyNoiseDucking.clap`. They are self-contained apart
from the system C/math libraries; none loads the original plugin or its
resource packs. Load it through a CLAP host's scan path and use the host's
generic parameter editor. No custom editor is implemented.

The 23 controls include the original direct DSP controls (Bit Depth, Sample
Rate, Smooth, Mix, Feedback, Filter Low/High, Round Error, Stereo, AA2/AA3,
Bypass), plus Filter Mode, Internal Modulation Rate/Depth, Control Mode,
Amount, Rate / Bits Balance, Magnitude, Enable, Flux, Flux Bit Seed and Flux
Rate Seed.

- Control Mode **0** uses physical Bit Depth and Sample Rate in Hz.
- Control Mode **1** uses Amount, Balance and Magnitude with the recovered
  normalized curves. Amount=0 gives minimum degradation. Balance=0 selects rate
  reduction, 1 selects bit reduction, and 0.5 gives both full weight.
- Filter Mode **0** is Focus, **1** is Cut.
- Enable applies in macro mode. Bypass applies in both modes; either disabled
  path copies dry audio. Enable freezes the Digital kernel while Flux keeps
  ticking; Bypass freezes both.
- Other continuous controls are normalized [0,1], except Filter Low/High in Hz.
  Internal modulation is separate from the Flux noise generators.
- Flux operates in macro mode and ticks once per 64 processed frames, including
  while Enable=0. Its two integer seed controls accept 0–65535 and default to
  **0 and 1**, which are explicit study choices. The original derives seeds from
  relation-table indices that have not been captured. Changing either seed,
  reset, or activation restarts both study generators. Physical mode freezes
  their clock.

Defaults preserve the earlier audible physical study settings. They are not an
RC-20 factory preset. State format 3 retains IDs 1000–1019 and adds Flux/seed
IDs 1020–1022. Version 1 and 2 states load with new controls at defaults. Saved
state stores controls and seeds; reset restarts the modulation trajectory. Audio
is stereo float32.

The C API has no host dependency. Initialize one engine per instance, set its
parameters, then prepare/reset it before processing:

```c
retro_digital dsp = {0};
retro_digital_params params = retro_digital_defaults();
if (!retro_digital_set(&dsp, &params) || !retro_digital_prepare(&dsp, 48000.0f))
    return 1;
retro_digital_process(&dsp, left, right, out_left, out_right, frames);
```

Zero-length calls are allowed. Buffers may be processed in place as matching
left/right input-output pairs. Set/prepare/reset/process calls for one engine
must be serialized by the caller; the CLAP adapter publishes host control
values atomically and applies them on the audio thread.

For ASan/UBSan validation:

```sh
cmake -S . -B build-sanitize -DCMAKE_BUILD_TYPE=Debug -DRETRO_SANITIZE=ON
cmake --build build-sanitize -j2
ctest --test-dir build-sanitize --output-on-failure
```

To reproduce the native DSP comparison on Linux x86_64, keep the supplied VST
in place, then run:

```sh
python3 tools/prepare_reference.py
python3 tests/compare_native.py --library build-release/libretro_dsp.so
```

The probe executes only the hash-pinned `cBitColor` machine-code kernel with
synthetic state and Linux libm bindings. It does not initialize the macOS plugin
or run installers. The expanded comparison covers Focus/Cut, internal LFO,
normalized curves, batch-aligned updates and reset in 90 cases. Full-plugin
execution and original model notification timing remain unverified.

The shared scaling curves, macro arithmetic and Flux noise primitives have
separate comparisons against native functions:

```sh
python3 tools/compare_native_curves.py --library build-release/libretro_dsp.so
python3 tools/compare_native_relations.py --library build-release/libretro_dsp.so
python3 tools/compare_native_noisegen.py --library build-release/libretro_dsp.so
python3 tools/compare_native_fromto.py --library build-release/libretro_dsp.so
python3 tools/compare_native_flux.py --library build-release/libretro_dsp.so
```

The composite Flux comparison uses original native relation arithmetic, Drive
and Digital processing with explicit seeds and manually settled notifications.
It matches 393,216 audio samples with zero error. Production seed indices,
startup/reset sequencing and original host notification timing remain open.
See [Flux integration](re/flux-integration.md) for the C API and fidelity scope.

The `analysis/` directory contains local inputs, extracted resources, original
pseudocode, Evidence, snapshots and reports. It is ignored by Git. The build
does not need those files. The original binaries and extracted content are not
embedded in the generated CLAP.

CLAP headers are pinned to upstream 1.2.7; the upstream MIT license and exact
commit are in [third_party/clap](../third_party/clap/PROVENANCE.md).

For a local macOS universal build:

```sh
cmake -S . -B build-release -DCMAKE_BUILD_TYPE=Release \
  '-DCMAKE_OSX_ARCHITECTURES=arm64;x86_64' -DCMAKE_OSX_DEPLOYMENT_TARGET=11.0
cmake --build build-release --parallel
ctest --test-dir build-release --output-on-failure
```

On macOS each `.clap` is a bundle directory containing `Contents/Info.plist`
and an executable named after the module in `Contents/MacOS/`. Copy the entire
bundle into `~/Library/Audio/Plug-Ins/CLAP/`. CI artifacts are unsigned and
unnotarized. macOS may require local authorization to load a downloaded bundle.

Wobble's original ten controls are Wow Depth, Flutter Depth, Wow Rate, Flutter Rate,
Stereo Phase, Mix, LFO Noise, Noise Scale, Enable and Bypass. Its rate controls
are normalized metadata inputs; physical ranges are .1–4 Hz and 6–20 Hz.
Stereo Phase is [0,.4], LFO Noise is [-1,1], and other continuous controls are
[0,1]. LFO Noise is an externally supplied perturbation value in direct mode. The
defaults make the module audible.

Wobble Control Mode **1** enables Amount, Wow / Flutter Balance, Magnitude,
Flux and Stereo. Amount/Flux/Magnitude and Balance are normalized [0,1].
Balance 0 selects wow, 1 selects flutter, and .5 gives both full weight.
Stereo maps 0/1 to the original 0/.4 phase offset. Two integer seed controls
make Flux repeatable; their defaults 0/1 are study choices because the original
relation-table seed indices are unknown. Enable keeps Flux advancing through
the kernel's disable fade; Bypass freezes both. Direct mode pauses Flux.
Version 1 Wobble states load with new controls at defaults.

To reproduce the settled Wobble macro/native comparison:

```sh
python3 tools/compare_native_wobble_macro.py --library build-release/libretro_dsp.so
```

Magnetic 0.2.0 exposes the recovered periodic gain, wear/pan and dropout kernel
with direct inputs plus Amount/Balance/Magnitude/Flux/Dropouts macro mode and
four free-running generators. It retains IDs 3000–3013 and adds 3014–3023. Rate
maps normalized 0/.5/1 to 6/20/30 Hz. Control Mode defaults to 0 (direct); mode 1
uses the recovered mappings. Four seed controls default to study seeds 0/1/2/3
because original production relation indices are unresolved. Enable keeps the
generators advancing; Bypass freezes them; direct mode pauses their clock.
See [macro controls and lifecycle](re/magnetic-macro-integration.md).
See [Magnetic implementation and controls](re/magnetic-implementation.md) for
ranges, threshold automation safeguards, reset semantics and fidelity limits.

```sh
python3 tools/compare_native_magnetic.py --library build-release/libretro_dsp.so
python3 tools/compare_native_fromto_knob.py --library build-release/libretro_dsp.so
python3 tools/compare_native_magnetic_macro.py --library build-release/libretro_dsp.so
```

Drive Cores 0.5.0 packages the recovered Tube Pair, Air Pressure and Iron
Transformer numerical cores. Character 0/1/2 selects them, Amount is normalized
[0,1], and Mix, Enable and Bypass are study adapter controls (IDs 4000–4004).
Processing Mode 0 preserves the original core-only study. Mode 1 adds the
recovered stereo frequency split, output filter, band gains and smoothed mix
with controls 4005–4010. State formats 1/2/3/4 load with their existing mode; format 5 stores all
fifteen controls. See [Processor mode](re/magic-processor-implementation.md).
Processing Mode 2 adds the three-character Chain, gain staging and settled
Magnitude/Flux routing. Controls 4011–4013 are Magnitude, Flux and Flux Seed.
Seed zero is an explicit study choice. See [Chain mode](re/dist-chain-integration.md)
for its 64-frame control cadence and unresolved original graph timing.
Processing Mode 3 (Classic) selects Crunch/Heavy/Zap with the Character control.
It exposes the recovered single-band processor, reusing frequency limits,
band gains, output lowpass and Mix. Control 4014 is Reference Level in dB,
used only in Classic mode. Magnitude/Flux apply to both Chain modes. Classic
uses native SIMD arithmetic per sample and a fixed 64-frame history-cleanup
cadence, giving zero added latency and stable output across host partitions.
Heavy uses the original SSE reciprocal estimate on x86; other architectures
use division and have no claim of bit identity with the x86 reference.
Defaults are study controls rather than original character presets. Classic
Chain mode 4 now adds the recovered pre/post peak EQ and gains,
resource Amount mappings and seeded Flux for those three characters. Direct
processor band-gain, output-lowpass and reference controls do not override the
chain resource values. Original complete graph timing remains pending. See
[Classic processor](re/classic-implementation.md) and
[Classic chains](re/classic-chain-integration.md).
The inspected Magic path has no internal oversampling stage.

```sh
python3 tools/compare_native_tube_pair.py --library build-release/libretro_dsp.so
python3 tools/compare_native_air_pressure.py --library build-release/libretro_dsp.so
python3 tools/compare_native_iron_transformer.py --library build-release/libretro_dsp.so
python3 tools/compare_native_iron_stereo.py --library build-release/libretro_dsp.so
python3 tools/compare_native_magic.py --library build-release/libretro_dsp.so
python3 tools/compare_native_gain.py --library build-release/libretro_dsp.so
python3 tools/compare_native_knob_gain.py --library build-release/libretro_dsp.so
python3 tools/compare_native_dist_chain.py --library build-release/libretro_dsp.so
python3 tools/compare_native_classic_split.py --library build-release/libretro_dsp.so
python3 tools/compare_native_classic.py --library build-release/libretro_dsp.so
python3 tools/compare_native_peak_eq.py --library build-release/libretro_dsp.so
python3 tools/compare_native_classic_chain.py --library build-release/libretro_dsp.so
```


Retro Study Space 0.2.0 includes the ResoX resonator and all-pass network,
stereo modes, focus filters and predelay. Choose Macro under Control Mode to
use Amount, Magnitude and Flux. Flux Seed makes the modulation repeatable.
The new controls use IDs 5015–5019. RSSP state version 2 loads version 1
sessions in Direct mode. See [Space macro integration](re/space-macro-integration.md).

```sh
python3 tools/compare_native_space_prepare.py --library build-release/libretro_dsp.so
python3 tools/compare_native_space.py --library build-release/libretro_dsp.so
python3 tools/compare_native_space_macro.py --library build-release/libretro_dsp.so
```

## Noise Ducking

Retro Study Noise Ducking 0.4.0 offers two Texture Source settings.

- **Samples** plays the selected local NXAC texture, ducks it with the main
  stereo input, then mixes it into that input. Choose a Noise Type and use
  Amount to set the texture level. Tone shapes the texture before ducking.
  Its normalized midpoint of 0.5 is neutral. Lower values darken the texture,
  and higher values brighten it. Follow uses the dry input envelope to shape
  the texture. White is the default type. Install the
  local files before activation as described below.
- **External** puts the main stereo input through the linked compressor and
  uses its stereo Sidechain input as the key. Route a texture track to Main In
  and the dry signal to Sidechain. A disconnected sidechain supplies silence.

To use Samples, copy your local `*.nxac` files from
`analysis/unpacked/sound/samples.xpak/` to the directory for your platform.
Keep their original names, for example `990101_001_00_v700_Noise [ABC].nxac`
for White.

- macOS uses `~/Library/Application Support/RetroStudy/Noise/`.
- Linux uses `$XDG_DATA_HOME/RetroStudy/Noise/`, falling back to
  `~/.local/share/RetroStudy/Noise/`.
- To override either directory, set `RETRO_STUDY_NOISE_DIR` in the DAW's
  launch environment to the absolute path containing the NXAC files.

The plug-in decodes the files at activation and shares the decoded PCM
between active instances. The last deactivation releases the bank. Restart
the host after changing the files or their directory. A missing or invalid
selected file contributes silence, so the main signal passes through.

Raise Duck from 0 to lower the detector threshold. Bypass passes the main
input through and pauses processing. In Samples mode, Enable off or Amount
zero pauses the texture branch. A newly selected texture starts at frame
zero. The plug-in uses stereo float32 buffers and adds zero latency.

At Follow=0, texture plays freely while transport is playing. With stopped
transport it follows input activity, so it can decay into silence on an idle
track. Free-running hosts that supply no transport information use the
playing behavior. Follow affects the texture only and runs before Duck.

State format `RSND` v4 saves controls 6000–6013. New instances and v1 sessions
start in External. Older states load Follow at 0, and v1/v2 states load Tone
at 0.5. Flux and routing around the other effects remain pending. See
[compressor findings](re/noise-comp-findings.md),
[Noise controls and routing](re/noise-control-findings.md) and
[NXAC format and playback](re/noise-nxac-findings.md) and
[Tone implementation](re/noise-control-findings.md#tone-dsp) and
[Follow implementation](re/noise-control-findings.md#follow-dsp).

```sh
python3 tools/compare_native_noise_comp.py --library build-release/libretro_dsp.so
python3 tools/compare_native_noise_interp.py --library build-release/libretro_dsp.so
python3 tools/compare_native_nxac.py --library build-release/libretro_dsp.so
python3 tools/compare_native_noise_tone.py --library build-release/libretro_dsp.so
python3 tools/compare_native_noise_follow.py --library build-release/libretro_dsp.so
```

## Retro Study Distort

`RetroStudyDistort.clap` 0.27.0 exposes Tube Pair, Iron, Crunch, Heavy, Zap,
Air Pressure, Classic Pre, Porta and Tape. Turn Enable on and raise Amount.
The macOS bundle includes an embedded Color Rack editor. Its Distort
controls cover Overload, Mix, Flux, both cutoff frequencies and Focus/Cut.
Magnitude, Oversampling and Bypass are in the header. The other rack
sections are visible and inactive. Hosts can also use their generic
parameter editor. The plugin uses stereo float32 buffers.

The Master row adds input and output gain and width, Cut, Tone, EQ and Clip.
The native editor and host parameter editor offer separate Soft/Hard cut
slopes, Tilt/Mid mode and the Mid band's frequency and Q. In the native editor,
select Mid to reveal its frequency and Q. Clip defaults on in new instances.
Varispeed offers Off, half, quarter and eighth speed with a mix and a note
division for beat-grid resync. It slows the input before Distort and reads the
DAW transport for resync during playback.
Compress runs before Varispeed, inside Echo and after Master EQ. Echo has
independent left and right timing, tempo sync, link, feedback, wet solo,
loop Distort, width, ping-pong, ducking, smoothing, scrub and filters.
Flux drifts the delay time. Grains crossfades the normal taps with a cloud
inside the feedback loop. Pitch spans ±24 semitones, Reverse plays grains
backwards, and Invert flips the transposition for a random 30% of new grains.
Throw opens the send for a timed hold, then lets the repeats ring out.
It also works with Echo on and Amount at zero. Clear empties
the delay lines. Both controls are momentary and excluded from saved state.
Match uses the held input/output measurement to set Output Gain. The
corresponding CLAP trigger is available in the host parameter editor.

Speaker and Mic are the two convolution Tone modes. The portable build
provides synthesized responses. To build with the original default captures,
pass `-DRETRO_REFERENCE_SOUNDS=/absolute/path/to/Sounds.xpak` during CMake
configuration. The build reads the local archive and generates its FIR
coefficients under the build directory.

Oversampling defaults to Off. When On, it runs at 4× at 44.1/48 kHz and
2× at 88.2/96 kHz. Distort and Clip each contribute six and four host samples
respectively, so the CLAP reports twelve and eight samples. It stays at 1× at
176.4/192 kHz. A change at an active rate that supports oversampling takes
effect when the host reactivates the plugin. Dry mix and Focus remainder
include the Distort delay. Clip bypass includes the Clip delay, and global
Bypass includes both delays. Both bypass switches preserve reported latency.

Space runs the recovered classic resonator after Distort. The editor and
automation expose Enable, Amount, Decay, Predelay, filters, Flux, Pan, Width
and Duck. Pan, Width and Duck affect only the wet return. Echo
Space uses an independent resonator after the delay feedback loop and
shares the main Space settings with its own Amount. Predelay ranges from
0 to 300 ms. Stretch scales the classic resonator and
diffuser delays from 50% to 200% in both paths. Delay lengths latch every
64 frames and changing Stretch resets the resonator and diffuser delay lines.
Space Type offers Classic and all 32 convolution types from the 2.0.1 table.
The portable convolution modes use generated sparse impulse responses.
Building locally with the same `RETRO_REFERENCE_SOUNDS` option used for Tone
selects 768 stereo taps per mode from the corresponding 2.0.1 captures.
The tap selection keeps the strongest stereo sample in each time bin and
normalizes the retained energy. Fractional tap positions use linear
interpolation when sample rate or Stretch shifts them between samples.
Stretch scales tap positions and Decay shapes
the tail. Changing type fades out the wet return over 16 ms, clears the previous
reverb history, then fades the new return in over 16 ms. Full-length
convolution and native audio parity remain open. Types marked with fixed
Decay in the shipped table ignore the Decay control.

State format `RSV2` v12 saves parameter IDs 7000–7046 and 7050–7067.
Versions 1–11 load with Classic Space.
Versions 1–10 load with Stretch at 100%.
Versions 1–9 load with centered Pan, full Width and Duck off.
Versions 1–8 load with both Space amounts at zero.
Versions 1–7 load with Echo Flux and Grains neutral. Versions 1–6 load
with neutral Compress and Echo off. Versions 1–5 load
with Varispeed off. Sessions saved
with 0.1.0 load with Tube Pair and Flux at zero. Sessions from either
earlier release load with Overload at zero. Versions 1–3 load with oversampling
off. Versions 1–4 load with neutral master settings and Clip off. Enabling
oversampling in 0.9.0 includes the Clip delay in host latency. The six legacy kernels come
from the existing code-derived C implementations. Cross-version kernel,
filter coefficient and transition parity still need native v2
verification. Classic Pre uses its recovered three-stage core at the host
sample rate with the factory emphasis and internal bias settings.
Porta uses its two envelope-driven saturation stages at the host sample
rate. Tape uses the Play solver, stereo companding and independent phase
compensation on the dry and Focus remainder paths. Its hysteresis and
head-bump stages run at the higher rate when oversampling is active.


Digital runs the existing recovered BitColor kernel after Distort and before
Space. Enable, Amount, Rate / Bits, Smooth, Sputter, Mix, Flux, cutoffs and
Focus/Cut are available in the rack editor and host automation. Echo Digital
uses an independent BitColor instance inside the feedback path. The adapter
ticks the Flux composition every 64 frames with the shipped v2 seeds
8/9 in the rack and 108/109 in Echo. It uses v2 float-power NoiseGen
coefficients; the standalone legacy Digital keeps its earlier behavior.
Sputter uses the shipped −1/−0.75/0 curve. The Echo copy adds the
feedback-dependent floor from 0.2 at 75% feedback to 1 at 90%. Normalized
BitColor accepts the signed rounding offset. Drive is now applied to the filtered band before quantization, including
the recovered knee, negative-rail phase reversal, slew limiting, compensation
and degradation output gain. The isolated preamp comparison covers 13,500
samples with maximum absolute error below 0.000001. Drive gain and its
compensation use shared 10 Hz smoothers, matching 28,672 isolated native
transition frames and coefficient preparation at seven rates from 32 to
192 kHz exactly. The isolated v2 quantizer and interpolation match 40,960 pairs bit for bit.
The combined rate-history/quantizer path matches 36,864 frames and complete
ring state exactly. Focus/Cut and post-filter recurrences also match 32,768 and 36,864 frames
respectively with supplied coefficients. Eleven control-derived fields match the native process in 896 synthetic-model
cases at seven rates. The rack uses v2 output-filter multiplication order;
standalone legacy arithmetic is preserved. Another 896 transition ticks and 344,064 assembled stereo output samples
match exactly with supplied model values. The wet path now applies compensation
before output gain to preserve v2 ordering. Full macro-propagation and
plugin-lifecycle parity remain open.

State format `RSV2` v13 adds IDs 7068–7078. Versions 1–12 load with Digital
disabled and Echo Digital at zero.


State format `RSV2` v14 adds Digital Drive at ID 7079. Older states load
Drive at zero. Drive is shared by the main Digital and its Echo copy.
The preamp is active at zero Drive, with the original fixed knee and
compensation mapping, so Digital's enabled output can differ from 0.24.0.
See `tools/compare_native_digital_preamp.py` and
`docs/re/digital-preamp-validation.json` for the isolated comparison.

The C Wobble engine also has an optional v2 waveform path through
`retro_wobble_set_waveform`. Shape IDs 0–11 follow the native table;
`retro_wobble_wave_params` supplies per-layer shapes and per-channel/layer Warp
and Morph. Initialize Warp to 0.5 and Morph to zero for neutral SineSquare,
or pass NULL to restore the legacy path. The native-verified waveform core
is exposed in standalone Wobble 0.3.0 through Waveform Mode, Wow/Flutter
Shape and left/right Warp/Morph controls (IDs 2018–2024). Older states retain
Legacy Sine mode. These controls are not yet integrated into the rack editor.
See `docs/re/wobble-wave-v2.md` for evidence and remaining v2 work.


Standalone Wobble 0.4.0 adds host-driven Wow/Flutter Tempo Sync, physical
whole-note periods and Latency Before controls (IDs 2025–2029). State v4 loads
v1–v3 sessions with sync off. See [synced audio behavior and limits](re/wobble-v2-synced-audio.md).


Standalone Wobble 0.5.0 adds **Control Mode → V2 Macro** (ID 2010 value 2).
Use Shapes for the six-stream Warp/Morph modulation. State v5 loads v1–v4
sessions with their previous mode. [Behavior and supported controls](re/wobble-v2-clap.md).


Standalone Wobble 0.5.1 corrects V2 Macro disable/re-enable fades and restart
smoothing. It matches 917,504 native samples across free/synced transitions;
Direct/Legacy Macro and state v5 remain compatible. See
[validation scope](re/wobble-v2-lifecycle.md).


`RetroStudyWobbleNative.clap` 0.1.0 is a separate opt-in Wobble build using
recovered 64-frame engine batching, native input activity, complementary Focus
and silence-tail propagation. It reports 64 samples latency and adds Focus
Low/High at IDs 2030/2031. State v6 imports study states v1–v5. See
[controls and validation limits](re/wobble-native-batches.md) and the
[four-area recovery ledger](re/wobble-remaining-integration-v2.md).


`RetroStudyColorRackNative.clap` 0.1.0 adds an opt-in five-slot movable rack
and independently ordered Echo copies, native anti-click switching, Wobble
with upstream latency correction, and a Magnetic Loss study slot. State v15
imports older Distort states. Existing `RetroStudyDistort.clap` remains 0.27.0.
The portable artifact is in `build-release`; the local Sounds.xpak-derived
payload build is in `build-reference-space`. Both pass the assembled host
suite. See [rack behavior, controls and limits](re/color-rack-native.md).


Color Rack Native 0.1.1 exposes realtime/offline render mode, with normal full
preparation on activation and continuous batch state across stop/start. The
recovered native preparation reuse guard requires nondefault FreeRunningMode;
it is not assumed for ordinary host reactivation. State format remains v15.
See [native preparation/observer evidence](re/startup-v2.md#freerunningmode-preparation-guard-011-follow-up).


Color Rack Native 0.2.0 adds fixed pre/post Noise (IDs 7108–7117) and revised
v2 Magnetic modulation. RSV2 v16 imports v15 with Noise off. Local v2 Noise
assets are optional and loaded on creation; extract with `tools/prepare_noise_v2.py`
and set `RETRO_STUDY_NOISE_V2_DIR` before starting the host. See
[asset setup and remaining Noise gaps](re/noise-v2.md).

The DSP library also exposes optional complete captured Space FIR preparation,
with zero additional latency at matching rate/stretch 1/full decay. The
portable rack uses sparse Space captures when no asset bank is configured.
See [API boundaries](re/space-full-ir.md).
The graph wake, Loss, full FIR and Noise tests are included in CTest.


To use full Space and the selectable Tone captures in Color Rack Native,
run `tools/prepare_space_ir.py` with `--native-dir` using your local
`Sounds.xpak`, then launch the host with `RETRO_STUDY_SPACE_V2_DIR` set to
that directory. You can also install the bank under
`$XDG_DATA_HOME/RetroStudy/SpaceV2` on Linux, using
`~/.local/share/RetroStudy/SpaceV2` when `XDG_DATA_HOME` is unset, or under
`~/Library/Application Support/RetroStudy/SpaceV2` on macOS. An explicit
`RETRO_STUDY_SPACE_V2_DIR` takes precedence. The bank includes source metadata
and hashes. The plugin
loads it off the processing thread at activation and during live swaps. Select Tone Filter 1 IR
and Tone Filter 2 IR to choose the two captures independently. The command and the
scope of the original comparisons are in [Space and Tone capture preparation](re/space-full-ir.md).
