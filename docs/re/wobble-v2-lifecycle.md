# Wobble v2 disable and restart

Standalone Wobble 0.5.1 applies the original v2 enable envelope in V2 Macro
mode. Direct and Legacy Macro retain their earlier behavior. State v5 and all
thirty parameter IDs remain unchanged.

## Recovered processing behavior

The saved REA process evidence at `0x5d7620`
(`ev_905af02e05fcf8f2050680277c0f489b9c316341bed832924eb8abc2c596d464`)
contains the enable counter at state `0x1afc`, maximum at `0x1b00`, and
inverse control-block size at `0x1af8`. The fixture supplies maximum ten and
block size sixty-four. Each admitted process block moves the counter one step
toward its enabled or disabled endpoint. Reversing Enable preserves the
current counter. Once disabled at zero, processing returns without advancing
delay, oscillator or smoother histories and clears the started flag.

With old/new counters `a`/`b` and reverse sample index `r` from 63 to 0,
the envelope is `((a-b)/10)*(1/64)*r + b/10`. The changing-counter branch
uses linear delay interpolation, multiplies the current sample's smoothed Mix
by this envelope, and scales compensation as `(gain-1)*envelope + 1`.
The last disabled sample therefore reaches dry unity gain. The settled branch
retains its existing cubic interpolation and gain behavior.

On restart, the original virtual call through vtable slot `0x90` invokes
`0x5d7360`, which marks fourteen smoother histories initial. Direct inspection
of the pinned image establishes this target; the native fixture now calls it.
The process then resets oscillator phases and delay-filter histories and
restarts its depth fade, retaining the ring-buffer contents and positions.
The C v2-control path follows this ordering: already-read shape/depth/scale
histories reset for the following control tick, while later stereo/Mix/activity
reads see initial histories immediately.

## Native and portable verification

[The native report](wobble-v2-lifecycle-validation.json) records 28 cases,
7,168 control ticks and 917,504 bitwise-equal stereo output samples. The
comparison combines original six-stream Drive and Wobbler execution at seven
sample rates, main and feedback seeds, and free/synced oscillators. Each case
includes five disable intervals: short interruptions, complete fade-out and
skipped processing blocks, re-enable, and another disable during fade-in.
Generator outputs and all generator-state bytes are checked each tick,
including zero-gain advancement while audio processing is gated.

Reproduce on Linux x86_64:

```sh
python3 tools/compare_native_wobble_flux_audio_v2.py \
  analysis/rc20-v2.0.1.z8GKU5/rc20-v2-x86_64.macho \
  build-release/libretro_dsp.so --transitions \
  --output docs/re/wobble-v2-lifecycle-validation.json
```

The fixture checks the original binary digest before execution. Physical
getters, resource-equation targets, initial histories and transport remain
explicitly supplied; the constructor, original observer scheduler and outer
host lifecycle do not run. Free-rate getters receive the exact physical values
mapped by the C controls rather than rounded nominal Hz values.

The portable `wobble_sync` regression embeds 48 native sample anchors around
disable, full dry passage, resume and interrupted fade-in. It also checks exact
dry output during skipped blocks and equality under irregular partitions.
Existing CLAP tests exercise this C composition through host Enable events.
Full original host/model scheduling and Color Rack integration remain open.

## Supplied input activity and silence tails

The C API now accepts `retro_wobble_set_input_activity(state, active)`, with
`active` restricted to zero or one. The default is active. The v2-control path
uses this explicit context flag; it does not estimate an activity threshold
from sample amplitudes. Repeating the same value preserves control cadence.
A changed value starts a new control interval at the next sample. Full reset
preserves the caller's activity selection while clearing drain history.

This ports the saved native process's context-energy branch at context
`0x18`, silence counter at state `0x1408`, and draining flag at `0x1ac8`.
The first silent block starts a countdown from the delay length
`2*int(sample_rate*0.02)+1` when smoothed Wow depth is nonzero. Each drain
block subtracts sixty-four, clamped to zero, forces zero input and renders the
remaining delay tail. The next block after exhaustion returns without advancing
the ring, phases or delay filter. Shape/depth/scale control reads still happen
before that return. The enable counter also runs before the silence gate.

The native decision tests Wow depth alone: with zero Wow and nonzero Flutter,
a newly silent context returns immediately. The C path preserves this behavior.
Activity returning after drain calls the original smoother-reset equivalent
and restarts the depth/noise fade without resetting oscillator phase or delay
filter history. By contrast, a processing restart following full disable also
resets phase and delay-filter histories, as described above.

The [silence report](wobble-v2-silence-validation.json) covers fifty-six cases:
seven rates, two seed banks, free/synced operation, and normal or zero-Wow
balance. All 1,835,008 audio samples match the native process bit for bit;
6,404 held blocks additionally preserve native ring positions, oscillator
phases and delay-filter histories. The same scenarios combined with the five
disable intervals match another 1,835,008 samples, including 4,452 held blocks;
see [combined report](wobble-v2-silence-disable-validation.json).

Reproduce using the command above with `--silence` instead of `--transitions`,
or both flags for the combined run. The native fixture supplies context
activity directly and executes the original branch. The portable regression
adds forty-eight native sample anchors around short silence, long silence and
resume, plus irregular in-place rendering, invalid activity rejection, silent
reset and exact-zero checks after tail exhaustion.

The existing study CLAP keeps the default active context. The separate
[Native Batches adapter](wobble-native-batches.md) now connects the recovered
input detector and Focus activity to this API over complete 64-frame batches.
Full original observer graph and constructor initialization remain open. The standalone descriptor and packaging
metadata are both version 0.5.1; its state format remains v5.
