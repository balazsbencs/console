# Native Codec physical channel

The independent C core `codec_channel_v2` composes the STFT, cepstral formant,
independently generated masking tables, lossy threshold/quantization, Blur with
static phase and moving RNG, hard-bin cut and soft prefilter with latency-aligned
residual reconstruction. Allocate/create outside the audio thread, then set the
physical params and process. The FFT size is caller-selected and fixed, hop N/4,
audio latency N. `reset` clears histories and retains both running RNG values, as the original channel reset does.
Caller supplies the phase seed and soft filter's normalized cutoff clamp; their
outer constructor identities are not inferred by this core.

Original FFT imaginary signs are positive: the original neutral FFT comparison
alone could not reveal the sign convention. The composed Blur test exposed it;
packing/unpacking in `codec_stft_v2.c` now converts the independent negative-sign
FFT to the native positive-sign packed real convention.

Evidence is the pinned original x86_64 image at the existing REA decompilations
`analysis/toolchain/codec-envelope-exact-v2.c` (0x523b30),
`codec-lossy-v2.c` (0x524000), and `v2-codec-channel.c` (0x520770).
The numerical reports distinguish envelope-only, composed formant audio, and
composed channel audio. The latter covers 24 scenarios /196608 samples over
1024/2048 FFT sizes,44.1/48/96kHz, nonzero supplied phase seed243, quantization,
static/moving Blur and hard/soft filters. Maximum error3.129243850708008e-7,
under predeclared absolute2e-5. No alignment or gain fit is used.

FFT freeze is implemented and compared separately:24 scenarios/196608samples,
midstream reset, irregular C partitions and exact Blur/freeze RNG comparisons.
The maximum audio error5.945563316345215e-6 is below the predeclared2e-5
absolute bound; independent FFT/libm arithmetic enters captured phase and then
accumulates during freeze synthesis. The nonfrozen comparison has a separate
3.129243850708008e-7 maximum. Neither report fits gain, time or phase.

The outer size instructions at 0x51e6b0 select 1024 times two raised to the
nonnegative rounded base-two log of rate divided by 48000. The fixture
compares 344 rates, including float values around rate boundaries. Both
original channels receive a 512-bin cap. At higher rates the cepstral
envelope uses the retained band, while the audio FFT uses the larger size.

Prepared channel comparisons cover seven rates from 32 to 192 kHz and batch
phases 0 and 2, including reset, arbitrary partitions and exact tested RNG
state. Each report covers 28 cases and 229,376 samples. Peak errors are
2.8871e-7 without freeze and 4.8559e-6 with freeze. Both use the declared
2e-5 absolute bound. Startup phase comes from the original cursor assignment
at 0x5204e6–0x520599, supplied in the fixture.

The stereo adapter runs cGlitch before Codec and mixes against Codec's own
delayed input. It is wired to both Loss copies. Rack coverage verifies reported
delay, bypass alignment, and mode restart. Whole original graph and startup
render comparisons remain pending. Production target smoothing, wake and
crossfade timing still need native comparisons.
