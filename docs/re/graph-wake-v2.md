# v2 graph wake, sleep and bypass driver behavior

Recovered graph behavior distinguishes **downstream wake propagation**, **audio
pulling**, and **registered timestamp drivers**. A silent final wet connection
alone does not establish that the wet DSP freezes: a registered zero-gain node
can continue pulling its active input through its timestamp callback.

## Target and evidence

Pinned original x86-64 slice SHA-256:
`6d74a315f4ccb55ce5aafb100586718a4b2283443a635475e7c43909f7a34f02`.
Raw extracts retain original virtual addresses; REA/Ghidra decompilation records
are saved at `analysis/toolchain/v2-{gain,port}-*-rea.json`. Native comparisons
execute the original image, separately from these decompilation extracts.

| Routine | Address | REA evidence |
| --- | --- | --- |
| Gain constructor | `0x526d90` | `ev_7786be80f6b8af674191cf83f3840321d08c6b19910eee2a8bc3d42d8a1317a2` |
| Gain observer | `0x527c40` | `ev_5d4ca13b0e49c9286195bb13e1ea30aaf7f298f3fa85756aa89256e5d23698c3` |
| Gain timestamp activity callback | `0x527f70` | `ev_b4ed0111dd38d57b6860c7299c3abf82fa84d76dd760ac0908e682cd14de9481` |
| Gain downstream driver | `0x528000` | `ev_e3094a7ff97445763cd4a55cfe6b5152077cf9453bba7784d11cb001926aa993` |
| Gain audio process | `0x528120` | `ev_68402ef286b4c33b99fae4b5c4d93e04eb5d5664f01427a2ab950ae974aaabe9` |
| Port audio process | `0x4d8fc0` | `ev_b940aa059aa98a96161452c8521aeac1c04460c61232ea8d255013f8a80fdafa` |
| Port merger | `0x4d9770` | `ev_1e793d8828aae904fb6bc967891353d7f7d1e9389edeef4e5dfcd11a9c44124e` |
| Port downstream driver | `0x4da290` | `ev_14eba78fc81b4a21bf4f8b6a9d96716526e58008abc0bbea4e8844c6290d657e` |

Gain vtable `0x18049f0` contains audio process at `+8`, timestamp callback
at `+0x18`, downstream driver at `+0x20`, initial-gain synchronization at
`+0x38`, observer at `+0x90`. Port vtable `0x1802f90` contains audio process
at `+8` and downstream driver at `+0x20`. These slots establish propagation
direction: the port driver's list at `+0x20..+0x28` contains downstream
registrations. Audio process instead pulls its upstream list at `+8..+0x10`.

## Activity and repeated timestamps

The port compares context timestamp `+0x1c` against its stamp `+0x80`.
A new stamp marks the port as evaluating, starts with activity zero, and visits
only connections whose activity byte `+0x1c` is set. Each visited connection's
byte is replaced with `returned_activity != 0`; NaN is active. A silent source
therefore stops receiving audio pulls on later timestamps until its connection
is marked again by a downstream wake path.

A completed repeated timestamp returns cached activity and, if active, cached
samples. Cache retention is conditional: the native process copies its result
when it has at least two downstream registrations. The fixture supplies two;
it does not claim that a single-consumer port retains audio for arbitrary
extra consumers. A silent cached context does not clear sample memory.

A reentrant call with the same stamp while evaluating returns **64 zero samples
per channel with activity one**. This terminates an immediate graph cycle while
preserving activity metadata. It is not equivalent to returning an inactive
context. Channel-count mismatch copying and the merger are statically inspected
but are not reconstructed or exhaustively compared by this fixture.

Port downstream drive marks each unmarked registration before calling the
consumer's slot `+0x20`. Repeated drive dispatch through an already marked
registration is suppressed. Marks are per link, not per processor.

## Gain expression, observer and startup edges

The gain expression begins at one. Each 24-byte term supports inversion
(`1-value`) and a polarity switch: a switched term flips the product's sign
when its value is at least 0.5, and otherwise leaves the product unchanged.
Other terms multiply the product. Evaluation clears parameter bytes `+0xe0`
and `+0xe1`, reads the model getter, and caches the result at gain `+0x120`
with valid byte `+0x124`.

The downstream driver admits propagation when the driver key at `+0x160` is
`-1`, or the cached expression gain is nonzero, or previous processed gain
`+0x158` is nonzero. An already marked output registration still suppresses
the call. Both signed zero values count as zero and NaN counts as nonzero.
The driver then calls the manager mark helper `0x527e60` with one, even when
it did not propagate downstream. This final manager operation matters to
bypass behavior.

Observer `0x527c40` reads the current `TimeStamp` model through Store slot
`+0x38`. A notification for that key dispatches gain slot `+0x18` and preserves
the expression cache. Other notifications invalidate the cache and dispatch
gain slot `+0x20` only while input-active byte `+0x144` is set. The thunk at
`0x527cb0` performs the same operation on the observer subobject at `this+0xf0`.

Constructor instructions initialize cached expression to one, cache-valid and
initial/silent byte `+0x125` to one, input-active to one, previous gain to zero,
driver/timestamp/channel keys to `-1`, cached activity to zero, and default
channel count to two. Its registration path resolves the `TimeStamp` key and
allocates a manager key from `counter + 0x61a81`, storing the gain object's
pointer in the manager node. It registers gain-term model observers through
Store slot `+0x60`, invalidates the expression cache, and registers named
`in`/`out` ports at `+0x148`/`+0x150`. The separate initialization routine
`0x527b80` evaluates the expression if needed then copies it into previous gain.
These are local constructor edges; the full engine/Lua/Store startup ordering
has not been executed by this fixture.

## Stable zero gain and global bypass

The original gain audio process at stable target zero returns output activity
zero while its input-active flag can remain one. For a registered gain it need
not overwrite the source sample memory, because zero activity makes the audio
consumer ignore those samples. It requests manager mark **one**. The original
manager helper updates the corresponding 16-byte driver record's first byte.

The engine's already recovered render procedure `0x86270` iterates these
records before pulling its final audio root and calls slot `+0x18` for marked
records. Gain callback `0x527f70` pulls its input once per timestamp, even at
zero gain, while input-active is set; it keeps the manager mark equal to the
returned input activity. Once that input returns zero it clears both its input
activity flag and manager mark. A zero-gain node therefore can keep active
upstream audio advancing while its output connection remains inactive.

The native fixture demonstrates this with a zero-gain audio pull at timestamp
640 followed by original timestamp callbacks at 704 and 768: the synthetic wet
source is called three times, output activity stays zero, and the original
manager record stays marked. A silent source at 832 clears that record; another
callback at 896 performs no source pull. The fixture supplies an existing map
record so the original mark helper runs without invoking its allocation path.
The callback loop is manually driven as the engine record loop would drive it;
the whole original engine is not constructed in this test.

The retained `RC20v2_BlockSystemConfig.lua:1041,1051–1052` declares final wet
`OutLoudnessMeasure -> outAudio` multiplied by `!GlobalBypass`, plus delayed dry
`BypassLatencyDelay -> outAudio` multiplied by `GlobalBypass`. The input
measurement branch is separately gated by `!MuteInMeasure`. These declarations
and the recovered registered-driver mechanism support continued input priming
under a muted output branch. They do **not** prove lifetime of every wet node
in the constructed plugin: all actual gain registrations, remaining root taps,
module input-activity callbacks, smoothing transitions, and observers still
need an integrated original-graph run before claiming full bypass equivalence.
In particular, suppressing the ordinary downstream driver at stable zero must
not be implemented as unconditional freezing of all upstream wet state.

## Implementation and validation

`src/dsp/graph_wake.{h,c}` exposes independent C primitives for expression
products, downstream gain drive admission, gain observer actions, port stamp
dispatch, and link activity. It deliberately does not implement a whole graph,
cache allocator, manager tree or complete gain smoothing. It is not production
wired by this change.

[Native report](graph-wake-v2-validation.json): 120 gain gate combinations,
eight expression cases, eight observer cases, repeated port timestamps,
per-link silence/sleep/wake, reentrant zero-active output, downstream-drive
deduplication, and stable-zero registered-driver input continuation.
The probe hash-checks its target before execution. Model getter and source
callbacks are supplied. The manager helper is substituted for isolated dispatch
counts and restored to original bytes for the stable-zero manager case.

```sh
python3 tools/compare_native_graph_wake.py BINARY --output docs/re/graph-wake-v2-validation.json
cc -std=c11 -O2 -Wall -Wextra -Werror -I src/dsp tests/graph_wake.c src/dsp/graph_wake.c -o /tmp/test_graph_wake
/tmp/test_graph_wake
```
