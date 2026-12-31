# Standalone Wobble 0.5.1 V2 Macro mode

Control Mode (ID 2010) now has three values: Direct (0), Legacy Macro (1), and
V2 Macro (2). Direct and Legacy Macro retain their earlier behavior and seed
controls. V2 Macro selects the six-generator main bank with seeds
3/4/5/6/19/20, the resource-declared gain gates and modulation targets, and the
C v2-control kernel mode. Select Shapes to hear its Warp/Morph modulation;
Legacy Sine remains available independently.

## Host controls

V2 Macro uses Amount, Magnitude, Flux, Wow/Flutter Balance, Stereo and Enable.
Warp L supplies the shared normalized Warp baseline after conversion from its
existing 0.01–0.99 knob range; Morph L supplies the Morph baseline. As in the
v2 declarations, Wow and Flutter share these baselines. Right Warp/Morph are
produced from the same baselines with independent streams when Stereo is on;
when off they select the left targets. The existing right-side manual controls
are used by Direct/Legacy Macro, not by V2 Macro. The two shape selectors,
free-rate controls, Mix and tempo-sync controls remain available.

V2 Macro uses fixed declared main seeds. The older Wow/Flutter seed parameters
only affect Legacy Macro; changing them while in V2 Macro does not reset its
bank. The standalone effect is the main copy, so its feedback gate is one.
The +100 feedback bank remains available in the C API and native comparisons,
but is not a standalone host option.

Generator ticks occur once per 64 rendered frames. Disable sets the macro DSP
gate to zero and publishes zero-gain generator outputs while their internal
states continue advancing; bypass freezes DSP and generator progression.
Changing macro/shape controls applies new targets at the sample offset, while
the bank keeps its existing 64-frame clock. Entering or leaving V2 Macro clears
study audio history and resets both macro banks. Reset/activation also restore
the seeds. Version 0.5.1 adds the native reversible enable fade and processing-restart
smoother reset. Its [native lifecycle comparison](wobble-v2-lifecycle.md)
covers the kernel gate and restart; outer host lifecycle choices remain
explicitly tested adapter behavior, with original ModelStore scheduling open.

Tempo-sync behavior is described in [synced audio](wobble-v2-synced-audio.md).
The v2 depth curves, clipping/bias limits, post-warp StereoPhase and waveform
smoothing remain active with either free or synced oscillators in this mode.

## Saved state and verification

State `RSWB` v5 still stores thirty parameter IDs. Versions 1/2/3/4 load their
existing Direct/Legacy Macro selection and defaults for any missing controls.
A v5 state round-trips V2 Macro. An older-format state claiming the new value
is rejected atomically. No seed or knob IDs have changed.

Host tests compare CLAP rendering against the tested C bank/target/kernel
composition, including regular/irregular partitions, repeated activation,
warm reset, disable/re-enable, bypass/resume, stereo changes and ignored legacy
seed edits. Simultaneous sample-177 Amount/Morph events render identically
with a 512-frame buffer or seven-frame buffers, both free-running and synced.
State migration, named Control Mode text and invalid mode parsing are covered.
The existing native comparison of the composed Drive/Wobbler path matches
458,752 samples; host tests validate the adapter around that C composition.

The C kernel also supports an explicitly supplied silent context with native
tail drain and resume. CLAP currently supplies the default active context;
[activity propagation](wobble-v2-lifecycle.md#supplied-input-activity-and-silence-tails)
is now implemented in the separate [Native Batches adapter](wobble-native-batches.md).

Full original constructor/host lifecycle, observer scheduling, tempo ramps,
Focus filtering and Color Rack integration remain open. V2 Macro is an opt-in
study path, not a claim that the complete plugin has been reconstructed.
