# Original preparation and reconstructed startup

The original engine preparation at `0x82ab0` already has saved REA evidence
`ev_f80bb464aeb375695228b0f0310d8e1fc15deab97d8053653e1678e44dc4f823`.
It prepares the graph and driver objects, zeros sixty-four-frame engine buffers,
sets the fill count to zero, then invokes model synchronization before audio.
The [scheduler findings](model-scheduler-v2.md) describe the full recovered
control flow and the supplied-observer limitations.

## Executed preparation stage

The exact native segment `0x831f8` through `0x83239` loads sample rate from
engine `+0x4bc`, obtains ModelSyncDriveEnable through `+0x2a8`, compares it to
one, multiplies sample rate by 1/64 and calls the synchronization object at
engine `+0xe0`, virtual slot `+8`. An ABI wrapper supplies the original rbx,
r15 and stack scratch; execution stops immediately after that call.

`tools/compare_native_startup_v2.py` runs this original segment against a
supplied engine/sync object. Its callback executes the original six-stream
NoiseGen Drive. The [report](startup-v2-validation.json) covers seventy
preparation calls with Drive disabled/enabled, both main/feedback seed banks
and seven rates. After each call, three admitted audio ticks compare all six
generator states and outputs; 1,260 published values match bit for bit.
The sequence exercises live bank continuity around preparation ticks. It does
not imply that the earlier, excluded preparation stages preserve every bank.

`rs_wobble_slot_prime` exposes one admitted model tick without rendering or
resetting audio. The new rack adapter calls it after establishing supplied
controls and resetting its study bank, before the first audio batch. Full
adapter reset returns to that same prepared study state. Invalid flags and
priming partway through a slot batch are rejected.

## Cold versus warm host startup

The assembled host test found a separate initialization-order issue: Space
was reset using its constructor predelay on the first run, while later resets
used the already-applied predelay control. A sub-sample difference in the
predelay smoother changed the eventual reverb output. The new rack adapter
now settles current Space controls before its reset/rewind, making cold and
warm starts deterministic. The older Distort adapter keeps its previous path.

A shared continuous input-time anchor also prevents fixed-point CLAP transport
rounding from changing Wobble phase when a 64-frame engine batch straddles
host buffers. Snapshots within 1e-7 beats at unchanged constant tempo preserve
the anchor; actual seeks and tempo changes establish a new one. This is an
explicit host-adapter policy, tested across callback partitions.

## Remaining original initialization scope

The original Store constructor at 0x612a60 has one direct allocator caller
at 0x60b2ec. The allocator is called by the first virtual method of
`cCottonGlobals` at 0x15f9f0. That method allocates the Store before it checks
for the app Params.csv and before it creates fallback state and window keys.
The Noise block factory at 0x55a510 forwards its supplied model context to
the constructor. The constructor reads the already allocated Store's ID.
This identifies the ownership and order at those entry points. The count of
global construction calls per original host instance still needs a host trace.

These findings do not reconstruct the complete constructor/Lua/observer graph.
The fixture supplies settled controls and generator descriptors. Resource boot
and constructor notifications can introduce work before the admitted prepare
call; actual notification registration/order and warm reactivation need a full
original-host trace to establish total startup phase. Magnetic Loss currently
uses the older recovered study kernel/macro, and other rack modules retain
their documented initialization choices. A global whole-plugin startup claim
would therefore exceed the evidence.

```sh
python3 tools/compare_native_startup_v2.py BINARY build-release/libretro_dsp.so --output REPORT
```

## FreeRunningMode preparation guard (0.1.1 follow-up)

The native entry at `0x82ab0` checks FreeRunningMode (cached key at engine
`+0x4f4`), previous float sample rate at `+0x4bc`, input/output model keys at
`+0x500`/`+0x504`, and `IsOffline`. With FreeRunningMode nonzero and the other
values matching, it returns through `0x83568` without rebuilding the graph,
clearing partial batches, or executing the admitted preparation tick.

The property identity matters: registration at `0x810df..0x81121` resolves
its name at `0x1703d4b` and creates a missing FreeRunningMode value as zero.
It is not a generic prepared flag. The default zero therefore does not select
the reuse branch. [The static identity report](prepare-model-identities-v2.json)
records the exact instruction checks and string address. An earlier inference
from the guard alone treated it as a prepared flag; tracing registration
corrected that interpretation before retaining any normal-reactivation reuse.

The original accepted rate interval for this entry is 500–500,000 Hz. An
out-of-range request uses the previous nonzero rate, or 44,100 Hz if no rate
has been stored. NaN behavior is not offered by the public C helper, whose
caller validates rates before activation.

`tools/compare_native_prepare_cache.py` enters the original prologue and runs
its rate fallback and reuse tests with supplied Store values, stopping before
rebuild side effects. [All 4,608 cases pass](prepare-cache-v2-validation.json),
including 120 reuse decisions with FreeRunningMode enabled. Changed/unchanged
rates, mono/stereo counts, offline mode, FreeRunningMode, fallback boundaries
and positive infinity are covered. Existing complete prepare REA evidence
covers this branch; `src/dsp/engine_prepare.c` ports the conditional decision.

Color Rack Native 0.1.1 keeps full preparation on normal activation. Stop/start
without deactivation preserves pending batches and DSP state, and the host
regression interrupts at sample 1537 to verify exact continuity. The CLAP
render extension accepts realtime/offline mode; active mode changes request
restart and activation prepares the new mode. Normal reactivation is separately checked for a full reset; offline/realtime
full startup is tested for deterministic output. The original constructor and full host
lifecycle remain outside that adapter claim.

## Optional offline loading pump

The original branch at `0x833e5` runs only for offline preparation AND when the
user file `Settings/wait_for_loadingdata.txt` exists. It is not an unconditional
offline startup delay. It flushes observers at engine `+0x28` and `+0x38`,
advances `IdleTimerTick` by 4096 modulo 24 bits, calls model synchronization at
sample_rate/64 with the current DriveEnable flag when a sync object is present,
then reads LoadingData (key cached at `+0x514`). Zero exits; otherwise it sleeps
10 ms and repeats. It performs at least one iteration when the branch is enabled,
even if LoadingData initially reads zero.

`tools/compare_native_prepare_wait.py` executes this native guard and loop with
supplied filesystem/Store/loading callbacks and a recorded sleep function.
[All 48 scenarios pass](prepare-wait-v2-validation.json), including 28 loading
iterations, observer order, idle-counter wrap, sync presence and Drive gates.
The full prepare REA evidence records the strings and branch. Actual loaders,
user settings, constructor callbacks and full original-host execution remain
outside this fixture. The reconstructed rack prepares its local payloads
synchronously; it does not invent an asynchronous LoadingData wait.

```sh
python3 tools/compare_native_prepare_cache.py BINARY build-release/libretro_dsp.so --output REPORT
python3 tools/compare_native_prepare_wait.py BINARY --output REPORT
```
