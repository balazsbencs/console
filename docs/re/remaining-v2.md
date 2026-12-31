# Remaining v2 fidelity work after Color Rack Native 0.3.0

Authoritative full backlog: [Complete reconstruction plan](COMPLETION-PLAN.md).

[Latest native follow-up](native-followup-v2.md) records Noise gain/seek recovery,
the isolated Magnetic audio comparison and the constructor-order boundary.

The C rack and CLAP module run and pass their reconstruction-host tests. They
are not complete equivalents of the original plugin. This is the current
remaining-work ledger; older milestone sections in STATUS retain historical
context.

The current detailed state is [execution progress](execution-progress.md) and
[the machine-readable task ledger](execution-ledger.json). Required work remains
in constructor/observer initialization, actual graph activity and lifecycle,
Noise stack/seek composition, complete Magnetic composition, Codec packet/freeze
and mode integration, full Space/Tone resource preparation and swaps, remaining
Wobble/Distort/Digital module coverage, complete Echo/master audio, public feature
classification/presets/CLAP delivery and original-host acceptance.

Magnetic is already the v2 core in main/Echo, with extended controls, Focus and
sync; the old claim that these require initial porting is obsolete. Codec neutral,
spectral/formant and Space loader numerical fixtures now work. These are bounded
comparisons, and the complete Codec mode and full Space resource workflow remain
open. Noise gain smoothing is already connected; original stack/seam and seed
lifecycle remain open.

A Mac is available according to the user; its link request is pending. The exact
original plugin has not yet been rendered in a full host. See the complete plan
for every required task and its acceptance criterion; this page is an index,
not a replacement shortened backlog.
