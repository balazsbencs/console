# v2 model scheduler and engine batching

The engine and model synchronization control flow are now recovered from the
pinned RC-20 2.0.1 x86-64 slice. These observations describe actual native
control flow, not a reconstruction inferred from the standalone CLAP adapter.

## Procedure identity and evidence

| Routine | Native address | Saved REA evidence |
| --- | --- | --- |
| Engine process | `0x84850` | `ev_82fc77cc80c3b1465ee142a51ada47b06a3348f3d0a2ffa30af6a1a72665ada0` |
| Render one batch | `0x86270` | `ev_c83147584a45b97a09f18c83c59ed5936463aeadac18bacbc02708b8ce8fa92a` |
| Engine prepare | `0x82ab0` | `ev_f80bb464aeb375695228b0f0310d8e1fc15deab97d8053653e1678e44dc4f823` |
| Model `doSync` | `0x3b3810` | `ev_b54cacaa019bea316b6b95aebdc708c4343e1ecab9994e5ce9152cefe1b6d27d` |

REA records are saved under `analysis/toolchain/v2-scheduler-*-rea.json`.
The stripped engine was identified through RTTI: name `18cCottonAudioEngine`
at `0x14e9794`, type information at `0x17ed848`, and vtable at `0x17ed788`.
`cLuaWithModelConnection::sendNotifications` at `0x3cac30` invokes `doSync`
then flushes its other Store observer through virtual slot `0x70`.

## Model synchronization ordering

`doSync` visits sixteen possible relation handlers at `this+8+i*0x15030` in
ascending order, stopping at the first handler whose key at relative offset
`+8` is `-1`. With its Drive flag enabled it invokes the original Drive at
`0x3b39b0` for every admitted handler before flushing any notifications. With
Drive disabled it still flushes notifications.

It then flushes the observer at `this+0x150318` through the Store at
`this+0x150308`, virtual slot `0x70`, until the result is zero or twenty passes
have run. The native v2 limit is twenty, rather than the sixteen used in the
older 1.0.5 code. If pass index fifteen still reports work, a warning/assert
helper is called once, after which the loop can continue to twenty.

The [native scheduler report](model-scheduler-v2-validation.json) records
forty-eight successful cases: zero/one/six/sixteen handlers, Drive on/off,
and zero/one/three/fifteen/nineteen/twenty-five pending passes. The original
`doSync` machine code runs; synthetic Drive and Store callbacks record exact
handler order and flush order. Clock/logging helpers are replaced. This proves
the dispatcher and convergence loop, while the actual observer data structures
and the full relation graph remain outside this fixture.

## Host buffers and control cadence

Engine prepare allocates and explicitly zeros planar 64-frame input and output
buffers, creates their pointer arrays, and sets the carried input fill count
at engine `+0x158` to zero. The process callback accumulates arbitrary host
frame counts into this input buffer. At the top of its copy loop it tests
whether a complete batch was already collected. If so, it synchronizes models,
renders the batch, resets the fill count, then copies the next input fragment
and returns the corresponding fragment of the last rendered output buffer.
Thus a batch filled at the last sample of one callback is rendered when the
next sample is requested. Initial output is sixty-four zeros, and the engine
adds a sixty-four-sample batching delay before any effect-specific latency.

The sample-rate-scaled model tick is `sample_rate*0.015625f`. Whether it runs
once per host callback or once per completed batch is selected by
`DoSyncEveryBatch`; engine prepare looks up that model name and stores its
boolean value at `+0x180`. The shipped `RC20v2_AudioBoot.lua:11` creates it with
value one, specifically to run NoiseGen and model synchronization every batch.
`RC20v2_BlockSystemConfig.lua:1076` separately enables `ModelSyncDriveEnable`.
The resource-selected behavior therefore synchronizes immediately before each
64-frame render, independently of host buffer partitioning.

The [native batching report](engine-batching-v2-validation.json) executes the
original process at `0x84850` against synthetic prepared buffers and model/wet
callbacks. Eight partition schedules (1, 7, 63, 64, 65, 127, 512 and mixed)
produce the expected sixty-four-sample delay in all 32,848 compared stereo
samples. Callback traces show exactly one sync-before-render pair per admitted
batch. Wet processing is a supplied doubling callback so no effect arithmetic
or model observers are implied by this comparison.

## Startup, graph pull and remaining scope

Prepare also invokes one model synchronization after preparing the graph, at
`sample_rate/64` with the current DriveEnable flag. Therefore a standalone
adapter that resets a bank and first ticks on its first audio batch has not
established original bank startup phase. Constructor/resource observer ordering
can produce additional initialization work and must be considered separately.

RenderOneBatch publishes the current timestamp, performs its Store/observer
maintenance and driver callbacks, then pulls the selected root processor
through virtual slot `+8`. Output activity begins at zero; a zero final activity
flag forces the output block to zero. The timestamp advances by sixty-four and
wraps at twenty-four bits. `cPortData::process` at `0x4d8fc0` deduplicates pulls
by context timestamp `+0x1c` versus port state `+0x80`; its upstream connection
entries have a per-link activity flag at `+0x1c`.

Global bypass is declared as two final graph connections:
`OutLoudnessMeasure.out -> outAudio` multiplied by `!GlobalBypass`, and
`BypassLatencyDelay.out -> outAudio` multiplied by `GlobalBypass`
(`RC20v2_BlockSystemConfig.lua:1041,1051–1052`). This establishes output routing,
not unconditional continuation or freezing of every upstream wet node.
The native gain block driver at `0x528000` can suppress propagation when both
current and previous gain are zero, depending on its configured state at
`+0x160`; its process is at `0x528120`. Full graph wake/suspend behavior under
stable bypass is still not established by the isolated batching fixture.

Reproduce on Linux x86-64:

```sh
python3 tools/compare_native_model_scheduler.py BINARY --output docs/re/model-scheduler-v2-validation.json
python3 tools/compare_native_engine_batches.py BINARY --output docs/re/engine-batching-v2-validation.json
```

Both probes verify the original slice SHA-256 before executing mapped code.
They do not load the original JUCE/VST3 host, allocate its original model Store,
or prove full-plugin end-to-end equivalence.


The [startup fixture](startup-v2.md) now executes the exact prepare-time sync
call and the original six-stream Drive with supplied bank state. The separate
[Color Rack Native study](color-rack-native.md) uses that admitted tick and
movable routing; full observer construction and original-host startup remain
outside its equivalence claim.
