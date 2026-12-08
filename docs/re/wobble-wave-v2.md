# Wobble v2 waveform core

REA decompiled the v2 Wobbler process at `0x5d7620` as evidence
`ev_905af02e05fcf8f2050680277c0f489b9c316341bed832924eb8abc2c596d464`.
The RTTI name at `0x1517fa4` identifies `Block::cWobblerBlock`; its typeinfo
and vtable are at `0x180ae58` and `0x180adb8`. The process selects the
waveform function pointers at `0x5d7740`–`0x5d777b` and samples each channel's
warped phase and waveform through those pointers in the sample loop.

The shipped `WobbleShapeSpec` in `RC20v2_Config.lua` maps IDs 0–11 to Sine,
SineSquare, Triangle, Square, Sawtooth Up/Down, Steps3 Up/Down, Steps4 Up/Down
and Steps6 Up/Down. ID zero uses `0x483d60`; IDs 1–11 use the function table
at `0x180aec0`, covering `0x517d90` through `0x518170`. SineSquare reads its
morph value from the supplied context. The phase-warp callback is `0x5160b0`.
Direct assembly inspection supplied the waveform arithmetic and exact step
thresholds/levels, including 0.167/0.333/0.667/0.833 thresholds and the
0.33/0.6/0.2 intermediate levels.

`src/dsp/wobble_wave.c` ports all twelve shapes, SineSquare morphing and
phase warp without allocation or host dependencies. The optional
`retro_wobble_set_waveform` API selects per-layer shapes and per-channel/layer
Warp and Morph on the existing C Wobble engine. Passing NULL restores its
unchanged legacy Sine path. The setter validates all controls before applying
them. Reset retains the selected waveform controls as parameters.

`tools/compare_native_wobble_wave_v2.py` calls each isolated native shape and
warp function in the hash-pinned v2 image. It compares 172,704 waveform cases
and 18,504 warp cases bit for bit, including boundaries, a phase grid, random
phases, morph endpoints and both sides of Warp's center. The report is
`wobble-wave-v2-validation.json`.

The portable `wobble_wave` CTest checks in-place rendering and mixed buffer
partitions at 32/48/192 kHz for all shapes, Warp/Morph changes at precise sample
offsets, restoring legacy mode, rejection of invalid controls, and neutral
Sine compatibility. This optional C path does not yet implement the full v2
Wobbler's parameter smoothing, depth remapping, tempo sync, independent Warp/
Morph Flux or Focus container. It is not exposed as new CLAP controls or
integrated into the rack editor yet. Those remaining stages must be recovered
and composed before claiming a complete v2 Wobble section.
