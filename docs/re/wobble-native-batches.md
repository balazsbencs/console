# Wobble Native Batches 0.1.0

`RetroStudyWobbleNative.clap` is a separate opt-in adapter around the recovered
Wobble path, with plugin ID `local.retro-study.wobble-native`. It collects
complete sixty-four-frame input batches, measures their native input activity,
propagates activity through the recovered Focus chain, renders Wobble and adds
the complementary remainder. The CLAP latency extension reports sixty-four
samples. The original `RetroStudyWobble.clap` 0.5.1 keeps its existing behavior
and plugin ID.

## Controls and audio behavior

The adapter preserves IDs 2000–2029 and adds Focus Low/High (Hz) at IDs
2030/2031, each 20–20,000 Hz. Endpoints open the corresponding filter side;
crossed cutoffs are permitted by the original mapping. Control Mode defaults
to V2 Macro; increase Amount from zero and select Shapes for Warp/Morph Flux.
Direct and Legacy Macro remain available as study modes; native silence-tail
handling belongs to the v2-control kernel selected by V2 Macro.

After an initial sixty-four zero samples, each batch is rendered when the next
input sample is requested. Partial batches carry across host calls. Macro
banks tick once immediately before rendering an admitted batch. Parameter
values published before that render are used for that batch. Automation is
therefore quantized to the native batch render boundary, unlike the existing
sample-offset study adapter. Steady transport anchors are captured at the
start of the corresponding collected input batch. Original host transport
notification ordering and ramps are not established by this adapter.

The input detector samples frames 0,4,...,60 per channel and tests absolute
amplitude strictly greater than the original float threshold near 1e-9.
Focus may keep the band active while its filter histories drain even after
the input detector reports silence. Wobble receives that band activity and
uses its recovered tail drain and resume behavior. Focus is a complementary
HP6→HP6→LP6→LP6 split; the remainder rejoins after Wobble with no separate
sides delay or container enable fade.

Adapter reset clears batching output, resets both banks and the audio engine,
and soft-resets Focus histories with settled current coefficients. Global
Bypass selects delayed dry output while this adapter continues its wet path.
This bypass continuation is a tested adapter choice: original graph scheduling
through stable zero-gain connections is still unresolved. Input nonfinite
samples are sanitized before processing. Original constructor/resource startup
is not reproduced; in particular, native engine preparation can already tick
model drivers before the first audio batch.

## State and validation

State `RSWB` v6 holds thirty-two controls. Versions 1–5 load their earlier
controls and open Focus endpoints. The existing study module still saves v5
and rejects native v6 states. The new plugin has its own ID so hosts do not
substitute it into existing sessions.

`wobble_native_host` tests the adapter against the verified C composition at
seven rates, with nine regular/mixed partition schedules, in-place rendering,
long silence and resume, reset, delayed bypass, and mid-batch Focus/Enable/
Bypass automation. It also checks latency and v5/v6 state migration.
Separate native comparisons establish the input detector, Focus leaves,
Drive/Wobbler/remainder composition and the original engine's sixty-four-frame
buffering. See the [four-area recovery ledger](wobble-remaining-integration-v2.md).
These tests do not execute the full original plugin in a native audio host.
