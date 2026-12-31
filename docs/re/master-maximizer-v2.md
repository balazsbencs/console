# Native maximizer numeric core

`master_maximizer_v2.c/.h` implements the full maximizer sample path with up to
four layers and two channels: complementary shelves around native polynomial
waveshaping, threshold reduction, optional linked-stereo release, layer DC
rejection and wet/dry mixing. Its API consumes audio at the effective processing
rate; the caller owns oversampling and original model smoothing/publication.
`rs_master_maximizer_v2_plan` computes native type7/type6 shelves (Q0.707000017,
not the more common0.70710677), half-tilt correction, and10Hz DC coefficients.
No process allocation occurs. Reset clears all independent layer/channel
histories; control changes preserve them.

REA evidence `analysis/toolchain/maximizer-shaper-rea.json` decompiles original
0x534ab0 from a correctly addressed raw slice. Original instruction comparisons
in `compare_native_master_maximizer_v2.py` cover24576waveshaper samples across
12shape/mix settings and all4layers/2channels, plus140complementary shelf plans
across7rates,4cutoffs and5tilt gains. All output and active histories match
bitwise. The full original maximizer node0x533d20 is also executed across1440
blocks (5rates,1/2/4layers,3release modes), including a zero-input tail; audio,
pre/post histories, reduction states and DC histories match bitwise. This
whole-node fixture supplies model getter/smoother values, uses original
coefficient preparation at fixed zero tilt and disables oversampling. Report:
master-maximizer-v2-validation.json, pinned original SHA recorded within.

Production integration still needs original model defaults/parameter smoothing,
64-frame latching, dynamic tilt plan transitions, graph tail/bypass markers and
optional native oversampling. Full master chain and original-host acceptance
remain open. The existing study compressor/limiter adapter has not been silently
replaced. Link this source with noise_tone_coeff.c and libm, FP contraction off.
