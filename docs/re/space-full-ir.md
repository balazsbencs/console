# Complete captured Space FIR path

The native rack can use every frame of the shipped Space captures with a
local decoded asset bank. The portable rack uses sparse Space when no bank
is configured. The original convolution kernel and the C full FIR now agree
within the documented numerical bound on 12 impulse and dense-noise cases,
including native partition thresholds and full tails. Complete Space and
Tone paths still require original-host comparisons.

```sh
python3 tools/prepare_space_ir.py /path/to/Sounds.xpak /tmp/space-sparse.h \
  src/dsp/space_modes.inc --native-dir /path/to/SpaceV2
RETRO_STUDY_SPACE_V2_DIR=/path/to/SpaceV2 your-clap-host
```

The optional bank includes all 32 Space and all 17 Tone captures. Space
prepares the selected capture for main and Echo on activation. During processing,
Type, Stretch and Decay changes request a main-thread callback to prepare the
replacement. The two Tone selectors
(CLAP IDs 7137 and 7138) use the original capture IDs, including None.
Changing either Tone capture prepares only that capture and preserves the other
slot's history. Changing the active Tone mode uses the currently loaded slots.
The rack's Speaker and Mic mode labels
select Filter 1 and Filter 2 respectively. The selectors are hidden in the portable
build when the bank is absent. Older banks can still supply the original
default captures through their `tone-01` and `tone-02` files.

## Resource evidence and supported boundary

The original v2 resources provide the capture filenames, per-option dB levels
and fixed-decay flags mirrored by `src/dsp/space_modes.inc`.
`analysis/rc20-v2.0.1.z8GKU5/Resources/RC20v2_FxModules.lua` maps `Space_Decay`
to `ConvReverb_FadeEnd` at 4–100 percent, and `Space_Stretch` to
`ConvReverb_Size` at 0.5–2. The original
`LuaSystem/ConvolutionBlockContext.lua` declares Size, FadeStart, FadeEnd and
SampleName **not automation-safe**, and sets ReverbGain before SampleName.
Those declarations establish control ranges and update ordering, not the native
resampling, fade-envelope or FFT arithmetic.

`prepare_space_ir.py --full-dir DIRECTORY` decodes all 32 original 24-bit stereo
WAV captures in the local Sounds.xpak. It uses the existing
`prepare_tone_ir.read_stereo_capture` study normalization:

```
gain = 0.125 * 10^(makeup_db/20) / sqrt(sum(raw_signed24_pcm^2)/2)
```

The full export preserves every frame, converts once to float32, and applies no
sparse-selection energy boost, sample-rate conversion, stretch or decay fade.
Its manifest records source archive SHA256, capture SHA256, rate, length and
makeup. The actual captures have 27,982–175,657 frames, at 44,100 or 48,000 Hz.
This work does not add a native loader fixture proving the normalization;
it deliberately shares the established study export convention. Local capture
bytes are generated artifacts and are not checked into the source tree.

## API and processing

Prepare the Space instance and its existing convolution storage first. Then call
`retro_space_prepare_full_ir(s, type, left, right, frames, capture_rate)` outside
the audio thread. It copies coefficients and builds the FFT spectra. The API
accepts only matching capture/host rates, stretch exactly 1 and decay exactly 1;
fixed-decay modes ignore the decay control. It returns zero without replacing
the existing plan for unsupported settings or invalid coefficients.

One type can be installed at a time. `retro_space_full_ir_length` reports the
installed length for that type; `retro_space_clear_full_ir` explicitly returns
to the existing study path. `retro_space_prepare` also clears the installation.
Setters reject changes that invalidate an installed selected or still-active
FIR. A caller must clear/reprepare outside processing before applying those
changes. Other types continue using the existing path. Full-IR processing feeds
the existing Space predelay, filters, gain and type-transition routing; these
surrounding stages do not gain additional fidelity claims from the FIR tests.

The helper in `full_convolution.c` has a direct 64-frame head and three FFT
partition tiers: 64-frame blocks at offset 64, 512-frame blocks at offset 1024,
and 4096-frame blocks at offset 8192. Tail contributions are ready before the
corresponding output sample is due. There is **zero additional buffering
latency**. No processing allocation occurs; create/destroy own all buffers.
Reset reuses allocations. Arbitrary host partitions and corresponding stereo
in-place buffers produce identical output bits with a fixed compiler build.
This scheduling and float FFT arithmetic are our implementation, not recovered
native partition sizes or a claim about original host latency.

## Validation and remaining work

`tests/full_convolution.c` compares impulses and deterministic random signals
against an independent double-precision direct convolution oracle across all
direct/tier boundaries, including a dense 200,003-frame impulse response.
It checks reset, in-place processing, invalid input and irregular host partitions.
`tests/space_full_ir.c` checks installation, rejected controls, fixed-decay
handling, prepare invalidation, a real tail beyond frame 8192, reset and exact
partition invariance through the complete C Space processing path.

`tools/validate_full_space_ir.py` additionally compares all 32 full exported
captures against direct convolution: every impulse-response output sample and
selected outputs from a deterministic random 512-frame input. The retained
`space-full-ir-validation.json` reports a worst impulse absolute error of
2.98e-8 and worst selected random absolute error of 5.13e-8. These comparisons
exercise the complete captured FIR, including its late tail, without pruning.
Strict GCC builds (including the existing reference-table configuration) and
AddressSanitizer/UndefinedBehaviorSanitizer tests pass. A GNU linker wrapping
run of `tests/full_convolution.c` with `RS_TEST_NO_AUDIO_ALLOCATION` asserts
that malloc/calloc/realloc/free are never called during processing. The existing
sparse generated header is byte-identical after the export-tool change.

The original WAV parser at 0x673970 and PCM reader at 0x673420 match the exporter
bitwise, including original frame counts and header rates. IR preparation matches
within 1.49e-8 across [96 Space scenarios](space-raw-captures-v2-validation.json)
and [51 Tone scenarios](tone-raw-captures-v2-validation.json). The original
loader at 0x4f792e divides the host rate by a fixed 48 kHz reference regardless
of the WAV header rate and multiplies by Size.

The Lua handler sets the capture's `ReverbGain` before `SampleName`. The
convolution node copies that gain into the worker request at 0x4f5469.
The worker publishes it alongside the prepared IR at 0x4f6e3e and 0x4f4fa2.
The audio node scales its output planes at 0x4f6697–0x4f68b7. The rack
applies the shipped gain after convolution. The original asynchronous IR replacement and its crossfade
still need runtime comparisons.

The original swap callback at 0x4f51eb computes each ramp's duration as
`ceil(IrSwapFadeLengthMs * sample_rate / 128000)` batches of 64 frames.
The audio node begins fading the current
IR when a worker result is ready. It waits for the fade-out counter to reach
zero before adopting the worker result through 0x4f4ee0. The adoption clears
the per-channel filter histories and starts a second ramp from zero. The
fade-out loop at 0x4f6339 and fade-in loop at 0x4f5b66 interpolate linearly
within each batch. The CLAP adapter uses the shipped 100 ms fade length and
adopts the replacement between 64-frame batches. The current capture keeps
playing while preparation is pending and if loading fails. With CLAP host
logging available, activation failures emit an error and failed live loads
emit a warning. If a staged Space
or Tone selection changes during fade-out, the CLAP reverses the fade from
its current gain and keeps the installed capture. A host reset clears the
ramps with the convolution histories. The next batch checks any staged
capture against the current selection. A cancelled capture can be selected
again immediately. Deactivation discards queued and prepared replacements,
and the next activation prepares the current settings. Retired IRs are
released by the host's main-thread callback. Preparation runs on the host's
main thread, so a long preparation can delay that thread. The original host's
worker scheduling and complete swap audio still need a paired comparison.


The original worker's partition descriptors depend on the prepared frame
count. Below 22,050 frames it configures blocks of 64 and 256 samples. Starting
at 22,050 it configures 64, 512 and 2048, and at 264,000 it raises the last
block to 4096. The 64-sample block uses a 256-point FFT and the others use
twice their block length. A 12-case fixture executes the original worker
selection, descriptor setup and coefficient memory layout. Saved REA evidence
for the build and publication boundaries is
`analysis/toolchain/v2-space-partitions-build-rea.json` and
`analysis/toolchain/v2-space-partitions-publish-rea.json`.
A separate fixture executes original FFT coefficient preparation, plan publication,
and processing at 0x12ea3b0. It compares with the C full FIR across boundaries
from 32 to 264,000 coefficients, with no time or gain fit. Worst error is
3.35e-8, and a coefficient impulse appears without additional buffering delay.
The original asynchronous loader, swap behavior and complete Space audio
remain separate acceptance tasks.
