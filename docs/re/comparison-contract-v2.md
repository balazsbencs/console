# Native comparison contracts

The contract is selected before running the comparison and retained with its
report. Each comparison states the original image hash, native address or host,
supplied context, controls, input, sample rate, lifecycle, latency and scope.
Synthetic initial histories are stated explicitly; they do not prove startup.

Recovered scalar paths that use the same arithmetic require exact float bits.
FFT/interpolation paths may use an absolute bound justified by arithmetic
differences and separate impulse, energy and frame-count checks. The neutral
Codec bound is 2e-6; observed error is much smaller. That bound does not transfer
automatically to an entire plugin, arbitrary feedback or another algorithm.

Comparisons preserve the complete timeline and all supplied tail frames.
Neither fitted gain nor cross-correlation alignment is an acceptance method.
Reported and measured latency are recorded independently; a latency discrepancy
fails host acceptance even when a shifted waveform would otherwise agree.
RNG state, seeds, initialization and transport are input conditions rather than
parameters to optimize after inspecting a mismatch.

`tools/compare_renders_v2.py` enforces identical scenario metadata for paired
interleaved stereo float32 host renders and a separate JSON contract containing
`mode` (`bitwise` or `absolute`), `scope`, `justification` and, for absolute mode,
`max_absolute_error`. It rejects nonfinite audio and mismatched payload lengths,
reports bit differences, peak/RMS error and latency, and performs no alignment
or gain adjustment. Its manifest schema is documented in its module docstring.
The comparator does not load either plugin and supplies no original-host result.

Whole-plugin contracts remain pending the original-host harness and recovered
startup. The existing per-helper reports retain their original scope; a passing
helper comparison does not imply a passing module, rack or original host.

The candidate adapter is built as `render_clap_v2` and can be launched with
`tools/run_clap_render_v2.py`. The scenario JSON specifies the input path,
sample rate, host block size, initial transport, and an ordered
`controls` list. Each control has a `sample`, `clap_id` and
`physical_value`. Sample -1 applies before activation. Transport fields are
`tempo`, `start_beats` and `playing`. Add an optional `transport.events` list
for tempo changes, seeks and play/stop transitions. Each event supplies
`sample`, `tempo`, `start_beats`, `start_seconds` and `playing`. Both
renderers split the host callback at the event's exact sample and keep
the processing timeline monotonic across project seeks. The launcher handles both a Linux CLAP
file and a macOS CLAP bundle, hashes the candidate and source, and records the
latency reported by the host. The runner covers a single offline activation.
Scripted reset, state loads and reactivation remain to be added.

The headless CLAP host services main-thread callbacks after processing each
host block. Capture replacement cases therefore depend on callback timing.
Use the same block size when comparing those cases.

The separate VST3 renderer uses Steinberg's VST3 hosting SDK. Build it from a
complete SDK checkout at tag `v3.8.1_build_84`:

```sh
cmake -S tools/vst3_host -B build-vst3-host \
  -DVST3_SDK_ROOT=/path/to/vst3sdk -DCMAKE_BUILD_TYPE=Release
cmake --build build-vst3-host --target render_vst3_v2
```

On macOS, set `-DCMAKE_OSX_ARCHITECTURES=x86_64` for the pinned reference
slice. The `--parameters` command prints the original controller's parameter
index, ID, normalized default, flags and title. Record real IDs and normalized
values as `vst3_id` and `vst3_normalized_value` for each corresponding event
in the shared scenario. CLAP IDs and physical values remain in the same file.
Use the same Python launcher with `--backend vst3` and optionally
`--expected-sha256` to enforce the reference slice hash. On macOS that option
also runs the reference host as x86-64. The adapter sends initial controls
through the controller and a zero-frame processor flush before the first
offline audio block. The rendering window retains every frame. It rejects a
latency change during a render so it cannot hide one under a single reported
latency value. Separate render scenarios can cover different activations.

On Linux, Steinberg's SDK ADelay renders a 480-sample impulse echo at host
block sizes 64 and 127. Its Sync Delay example renders echoes at samples
6000, 3000 and 1500 for 60, 120 and 240 BPM, respectively. These smoke
checks exercise parameter delivery and transport in the VST3 adapter.
The [scripted transport check](paired-transport-host-validation.json) covers a
stop, a resume with a seek, a tempo change and a negative-position seek at
non-block-aligned samples. Both the CLAP rack and the SDK Sync Delay example
produce identical audio at block sizes 64 and 127 within their own renders.
The exact RC-20 Mac bundle still needs its first original-host run.
