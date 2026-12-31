# Recovery of the remaining Wobble integration areas

The remaining work spans four different layers. This pass recovers concrete
native code and resource routing for each layer, and implements a separate
Wobble Native Batches CLAP to exercise the recovered local path. It does not
establish full RC-20 host equivalence or complete Color Rack integration.
The follow-up [Color Rack Native implementation](color-rack-native.md) now
adds movable main/Echo routing and admitted startup priming, with host tests
and separately recorded original-host environment limitations.
All native comparisons verify the v2 x86-64 slice SHA-256
`6d74a315f4ccb55ce5aafb100586718a4b2283443a635475e7c43909f7a34f02`.

| Area | Recovered and verified | Implementation boundary |
| --- | --- | --- |
| Host/model scheduling and activity | Original model dispatcher, observer flush order/cap, engine prepare/process/batch cadence and input detector | New adapter uses recovered batching and detector; the full observer graph and constructor initialization remain separate |
| Silence handling in CLAP | Native Focus activity feeds Wobble's previously verified silence/tail path | Connected in the new native-batch module; existing study plugin retains compatibility |
| Focus and Color Rack | Exact Focus leaves, local complementary container, main/Echo resource wiring and latency rules | Focus is implemented and exposed in the new module; movable main/Echo wiring is now available in the separate Color Rack Native study |
| Full-plugin routing/lifecycle/validation | Resource-defined master graph, native root-pull model, native isolated scheduling and composed Wobble audio | Full original Store/graph/JUCE lifecycle and end-to-end plugin comparison are not executed |

## 1. Host/model scheduling and activity

Engine prepare/process/render are `0x82ab0`, `0x84850`, `0x86270`. The engine
collects complete sixty-four-frame batches across arbitrary host buffers,
returns the previous rendered batch and starts with explicitly zeroed output.
This gives sixty-four samples of buffering latency. Shipped
`Resources/RC20v2_AudioBoot.lua:11` selects `DoSyncEveryBatch=1`.
Models therefore synchronize before each admitted batch, at sample_rate/64.

Model `doSync` at `0x3b3810` drives up to sixteen handlers in order and then
flushes observers to convergence with a twenty-pass cap. Drive disabled still
flushes observers. Preparation itself can run a model synchronization; resetting
a bank and ticking only on first audio does not prove original startup phase.
The [scheduler findings](model-scheduler-v2.md) include all REA evidence IDs.
The original dispatcher passes [48 cases](model-scheduler-v2-validation.json),
and original host copying/batching passes [eight schedules / 32,848 samples](engine-batching-v2-validation.json)
with synthetic callbacks replacing the model and wet graph.

Input activity is measured by `Block::cAudioInBlock::process` at `0x4b6670`.
RTTI name `N5Block13cAudioInBlockE` at `0x1513864` resolves to typeinfo
`0x1802260`, vtable `0x18021d0`, process slot `+0x20`. It clears context
activity `+0x18`, tests each channel's samples at float indices 0,4,...,60,
and sets activity to one when any sampled absolute value is strictly greater
than float constant `0x1512638` = `9.999999717180685e-10`. It also updates a
per-channel active bitmap and drives admitted connections with a processed flag
preventing duplicate dispatch. NaNs fail the greater-than comparison; infinities
pass it. This is not a full-buffer RMS/peak detector, and an isolated impulse
at frame one does not wake this detector.

REA evidence `ev_9d377e34208fda82acd99ae21d8f0892388841d1056b5ad5edf20cab0f107e2c`
is saved in `analysis/toolchain/v2-input-activity-rea.json`.
`src/dsp/audio_activity.c` matches [5,760 original native classifications](audio-activity-v2-validation.json),
including both channel masks, every impulse location, threshold boundaries and
nonfinite values. Synthetic pre-marked links exclude downstream dispatch from
that fixture. The adapter sanitizes nonfinite audio before detection.

## 2. Activity and silence in CLAP

Classifying each host callback would make the result depend on callback size.
The [new native-batch adapter](wobble-native-batches.md) instead accumulates the
complete batch before calling the input detector. It passes the resulting
activity through native-equivalent Focus, then calls
`retro_wobble_set_input_activity` with the band activity before rendering.
The existing native tail countdown, held histories and resume smoothing are
therefore exercised through an actual CLAP process path.

The adapter has a separate plugin ID, reports sixty-four samples latency and
keeps the previous module's sessions intact. Its host tests establish C/CLAP
composition, callback partition independence and state migration. They do not
prove the entire original host's parameter delivery or transport notifications.

## 3. Focus container and Color Rack routing

Shipped `RC20v2_BlockSystemConfig.lua:126–155` defines two HP6 and two LP6
stages. The complementary split at lines180–198 derives input minus band;
Wobble container lines647–680 sends only the band through `cWobbler` and
sums the remainder at the same output. There is deliberately no outer enable
fade, since Wobbler performs its own fade. There is no sides delay, since its
modulated tap has no fixed latency. `RC20v2_FxModules.lua:248–251` declares
logarithmic 20–20,000 Hz controls copied to the Wobble Focus chain.

Saved Focus REA evidence is
`ev_0a3b8bf7c076de0007aac9b06dd472b8e8975d56300b61954db74ae9e368bac0`
(setter), `ev_34f0aa58aa810f30bab10aa277ef3e7685d2d416823f152feb160295aacedfc3`
(prepare), `ev_0687d2987a0fffb7f49ea54604a680908cc84048c2f508122e87af6b91cba251`
(process), and `ev_48adebc2ecd88974017e39051f7090d90a90ae4f231c91b3f7190858900f6a35`
(stereo chain).

Native `cAELHP6Plug` RTTI resolves to vtable `0x1801a58`: setter `0x4aae90`,
prepare `0x4ab080`, reset `0x4ab180`, process `0x4ab1a0`. The recurrence is
`history += (input-history)*current`; HP returns input minus history, LP
returns history. Unlike the older rack helper, it has no plus/minus 0.0001
bias. Coefficients slew once per admitted batch. The shared slew feed is
`1-exp((-2*pi*64*10)/sample_rate)`. Endpoint targets are zero for HP and one
for LP; bypass thresholds are approximately 1e-5 and 0.9999. A silent leaf
with history magnitude at most 1e-6 clears history and sleeps without slewing.
A processed history below 1e-9 is snapped to zero. A leaf that processes
publishes active even when the resulting sample values happen to be zero.

`src/dsp/wobble_focus.c` ports that recurrence, endpoint behavior, coefficient
slew and activity propagation. Original setters/prepare/reset/process match
[1,835,008 band samples and 1,835,008 remainder samples](wobble-focus-v2-validation.json),
all eight leaf states and fourteen soft resets. The original leaf process
is also composed with original Drive and Wobbler: [1,835,008 summed audio samples](wobble-focus-audio-v2-validation.json)
match with changing cutoffs, crossed bands, free/synced operation, both seed
banks, zero-Wow controls, silence and disable/re-enable.

The local Wobble container is now implemented in the new adapter. The legacy Distort
adapter `process_wet` in `src/clap/distort_plugin.c` still runs its fixed
Distort→Digital→Space sequence. Its Echo callbacks also omit Wobble. Adding a
single Wobble call there would not reconstruct the shipped movable PatchBay,
feedback copy and latency propagation. Those routing changes now exist in the separate [Color Rack Native study](color-rack-native.md), with Magnetic Loss and original-host limitations made explicit.

## 4. Full-plugin routing and validation boundary

The shipped master graph is explicit code in `RC20v2_BlockSystemConfig.lua`:
input gain/width, pre noise and compressor/limiter, Varispeed, the movable
PatchBay, Echo dry/wet sum, master EQ/Tone, output compressor/limiter, post
noise, output width, Clip or matched delay, and output gain/meter. Root output
selects the delayed dry bypass and gated wet graph. See the existing
[global audio map](v2-global-audio.md) for individual modules.

`addSwappableBlocks` at lines810–825 creates Wobble/Distort/Digital/Space/Loss
containers. `addPatchBayConnections` at lines802–805 binds every numbered send
and return. The Echo copy at lines829–852 has a second PatchBay; post-loop
modules use passthrough slots and run after `Delay.postOut`. The latency code
`RC20v2_LatencyConfig.lua:151–184` subtracts in-loop latency from Echo reads
and walks connected module order to supply Wobble/Magnetic upstream latency.
The feedback Wobble copy retains zero upstream-latency correction. Its seed
bank uses the recovered +100 offset.

Native RenderOneBatch uses a root-pull graph, rather than a fixed flat list.
Port process `0x4d8fc0` deduplicates pulls by timestamp. Gain driver `0x528000`
can suppress propagation at stable zero gain, so the resource bypass mix alone
does not prove whether all wet nodes continue running. The new adapter's
wet-through-bypass policy is documented as its own choice.

Remaining full-plugin work is concrete: instantiate the declared observer graph
and prepare-time initialization order; finish native v2 Loss/Codec and fixed Noise paths around the new movable main/Echo PatchBays; resolve graph wake/
suspend behavior under bypass; then compare complete original-host renders,
including startup, automation, seeks, silence, rack permutations and reloads.
The new local composition and native scheduling fixtures reduce these unknowns
but do not substitute for that final end-to-end test.

## Reproduction

All native probes require Linux x86-64 and the pinned reference slice:

```sh
python3 tools/compare_native_model_scheduler.py BINARY --output REPORT
python3 tools/compare_native_engine_batches.py BINARY --output REPORT
python3 tools/compare_native_audio_activity.py BINARY build-release/libretro_dsp.so --output REPORT
python3 tools/compare_native_wobble_focus.py BINARY build-release/libretro_dsp.so --output REPORT
python3 tools/compare_native_wobble_flux_audio_v2.py BINARY build-release/libretro_dsp.so --focus --silence --transitions --output REPORT
ctest --test-dir build-release --output-on-failure
```
