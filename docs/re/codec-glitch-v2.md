# cGlitch repeat concealment

Original registration at0x4e0fa7 binds cGlitch to factory0x52ada0, constructor
0x529270, main vtable0x1804b98. REA evidence is retained in
`analysis/toolchain/glitch-v2-{decision,process,audio-prepare}-rea.json`.
The original class precedes the FFT Codec in the shipped rack wiring.

`codec_glitch_v2` ports repeat transition decisions, dual per-channel xorshift
RNG, variable repeat duration, packet capture/double buffering, wrap crossfade,
transition fade, fast/slow envelope transient boost and wet mix. Creation occurs
off audio thread. Reset clears histories/buffers but preserves RNG. Set requires
packet/fade frames to fit allocation; parameter-change scheduling is caller-owned.
The supplied packet_control is normalized, while packet_ms passed to prepare is
physical milliseconds; native scaled and normalized getters differ here.
Native seed hashing is `(seed+1)*0x9e3779b9`. Lua declares seed models default0
for both channels, so the default packet RNG streams correlate.

Numerical comparisons:
-30000 original0x52a240 decisions: exact active, RNG and repeat length.
-42 original0x529920 preparations: exact frame/fade counts,300/15Hz envelope
 coefficients and seed conversion over seven rates, six packet sizes.
-12 original0x52a490 stereo audio cases/786432samples: bitwise equality including
 transient sensitivity0/.5, variable packets64/255/1001, irregular C partitions
 and midstream reset. This fixture supplies fixed model getters, prepared frame
 counts/coefficients and stubs the final model-advance call. Dynamic observer/
 smoothing behavior and complete native block initialization remain separate.
