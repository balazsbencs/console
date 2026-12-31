# Wobble v2 free-rate control path

The saved process evidence `ev_905af02e05fcf8f2050680277c0f489b9c316341bed832924eb8abc2c596d464`
shows settled physical Rate/Rate2 getters feeding four oscillator caches.
The original free Wow region at 0x5d8195–0x5d81e5 writes Hz to 0x14c0/0x14f0
and multiplies it by scales at 0x14c4/0x14f4 to produce increments at
0x14bc/0x14ec. Flutter at 0x5d829e–0x5d82df writes Hz to 0x1520/0x1550
and multiplies scales at 0x1524/0x1554 into increments at 0x151c/0x154c.
Each channel therefore owns its scale and caches even when both share Hz.

`src/dsp/wobble_rate.c` implements these writes with explicit layer selection.
Prepare changes scales while retaining caches, and applying a selected layer
refreshes its Hz and increment. This separates rate arithmetic from the
original dirty and tempo-sync branch decisions; the layer mask is an adapter
API, not a reconstruction of those decisions. Invalid selected inputs are
rejected before any state changes. The helper is compiled into the shared DSP
library but is not yet integrated into Wobble audio or CLAP.

The normalized helper uses the Lua definitions in
`Resources/RC20v2_FxModules.lua:255` and `:316`: Wow Fit3 anchors are
0.1/1/4 Hz, Flutter 6/10/20 Hz (low/middle/high). This reuses the already
native-tested generic Fit3 arithmetic. The constructor fallback metadata at
0x5d5e4a and 0x5d5ea6 instead supplies Wow 0.1/4/8 and Flutter 4/8/16.
These are distinct sources; the standalone normalized helper explicitly uses
the Lua ranges. The native comparison below supplies already-scaled Hz and
does not execute the v2 metadata callback or resolve Model startup precedence.

`tools/compare_native_wobble_rate_v2.py` maps the hash-pinned v2 reference,
replaces the physical getter with a load from supplied settled values, and
runs the two original write regions with synthetic ABI/stack state. Return
patches stop before surrounding sync branching. In 14,336 cases at
32/44.1/48/88.2/96/176.4/192 kHz, all 114,688 Hz/increment cache values match
float bits exactly. Cases cover updates to neither/either/both layers and
independent per-channel scales. See [report](wobble-v2-rate-validation.json).
Portable checks cover normalized anchors, selective updates, retained caches
across prepare, rate refresh and invalid-input atomicity.

```sh
python3 tools/compare_native_wobble_rate_v2.py BINARY build-release/libretro_dsp.so --output REPORT
```

This establishes supplied-Hz free-rate arithmetic. Tempo sync, transport phase
alignment, dirty-flag handling, original scheduler lifecycle and complete v2
audio processing remain pending.

## Tempo-sync numerical core

`retro_wobble_sync_calculate` now ports the isolated sync period/rate/cycle
arithmetic. Wow at 0x5d80c0 clamps the supplied float note period to
0.0625–6; Flutter at 0x5d848d clamps it to 0.01171875–0.125. These correspond
to the Lua sync bounds. Both convert the clamped period to double and compute
`rate_numerator / period` and `position / period`. The latter quotient uses
SSE4.1 floor rounding (`roundsd ..., 0x9`), then subtracts the floor to retain
a fractional cycle. Negative positions therefore wrap into the positive cycle.
The numerator is read from the native BarSync field at 0x1488; this helper
accepts it and the corrected position explicitly rather than assuming a
conversion from a CLAP transport structure.

`tools/compare_native_wobble_sync_v2.py` executes the original Wow and Flutter
instruction ranges, supplies the position local and numerator field, and
captures both original double locals before waveform selection. Synthetic ABI
and return patches do not change the arithmetic. In 21,200 cases / 42,400
double values the C outputs match native bits exactly, including both clamp
boundaries, out-of-range periods, negative positions and large positions.
See [sync validation](wobble-v2-sync-validation.json). Portable tests also
check wrapped negative positions and unchanged outputs on invalid input.

```sh
python3 tools/compare_native_wobble_sync_v2.py BINARY build-release/libretro_dsp.so --output REPORT
```

This completes the isolated sync numerical core, not the full synced engine.
The process subtracts a latency-related correction from the BarSync position
before these instructions and adds a cached waveform/warp/morph-dependent
offset afterward. Those paths, original notification flags, transport mapping
and final oscillator writes remain to be composed and validated.
