# Color Rack Native 0.3.0

The separate `RetroStudyColorRackNative.clap` build, ID
`local.retro-study.color-rack-native`, now routes five movable slots through
both the main and Echo chains. Its sixty-four-frame engine adapter preserves
host partition independence and reports that buffering latency in addition to
Distort/Clip latency. The existing Distort 0.27.0 plugin and saved sessions keep
their earlier behavior and ID. This is a reconstructed rack study, with the
limitations below.

## Routing and controls

Rack Order (ID 7080) stores a permutation of digits 1–5:
Wobble, Distort, Digital, Space, Loss. Invalid/repeated digits are rejected.
Order changes use the recovered anti-click fade, delayed rewire and fade-in;
module histories are retained. The main and Echo paths share the current order.
Space's Echo slot passes through, with its independent return running after
the delay. See [native switching evidence](patchbay-v2.md).

Wobble controls occupy IDs 7081–7098; Echo Wobble is 7099. Wobble includes
Amount/Balance/Flux, Stereo, Mix, Warp/Morph, independent shape/rate selectors,
Focus cutoffs and note-based sync. Main Wobble gets the actual Distort latency
when Distort precedes it in the current order. The Echo copy uses zero upstream
latency correction and the +100 seed bank, as declared by the resources.

Magnetic Loss controls occupy IDs 7100–7106 and Echo Loss is 7107. This slot
uses revised v2 Magnetic modulation targets with explicit main seeds
11/12/13/14 and feedback +100. Native Drive states/outputs and settled resource
targets are validated, and the rack now uses the v2 Magnetic core in active/free-rate context.
Extended Magnetic controls, sync/Focus/silence integration and Codec FFT remain open; see
[Loss evidence and limits](loss-v2.md). Wobble and Loss
are off by default. Parameter editors group new controls under Rack, Wobble,
Loss Magnetic and Echo.

A reusable active-context Wobble slot preserves the exact recovered Focus
arithmetic, six-stream Flux and audio cadence across single-sample feedback
calls, without adding an extra delay inside Echo. It keeps Focus/Flux active;
it does not reproduce original graph sleep/wake or silence classification.
The separate Wobble Native Batches module remains the supplied-silence-context
study. Global bypass here continues wet rendering and selects the matched dry
path. Native gain timestamp callbacks demonstrably keep pulling active input
even at zero gain, but the whole graph configuration is still unresolved;
see [wake/bypass evidence](graph-wake-v2.md).

Noise is fixed outside the order: pre Noise is added after input width and
before input compression; post Noise uses the MasterEQ sidechain and is added
after output compression. IDs 7108–7117 expose Enable/Amount/Type/Tone/Follow/
Duck/Flux/PrePost/Low/High. The two copies use independent seeds 1/2 and 101/102,
33 local v2 textures, native-verified Tone and v2 Follow arithmetic, Focus cuts
and ducking. Missing assets are silent. Original random seek, stack playback
and level smoothing remain open; see [setup and exact Noise scope](noise-v2.md).

## Preparation, state and validation

On full preparation the Wobble banks receive one supplied-control prepare tick before audio.
Normal activation performs full preparation. Stop/start without deactivation
preserves pending batches and DSP state. The original reuse guard applies only
when FreeRunningMode is enabled, which the rack does not assume by default.
The render extension exposes realtime/offline mode and requests restart for
active mode changes.
Space controls are settled before reset to avoid cold/warm predelay differences.
See [startup evidence and limits](startup-v2.md). Note-based transport uses
stable input-time anchors across host callback rounding, while unsupported
Wobble tempo ramps fall back to free-running behavior.

State `RSV2` v20 stores the two Tone capture selectors and imports versions
1–19 with the original default captures. States before v19 select Magnetic
to preserve their Loss sound. New instances default to Codec, with Loss disabled.
Imported v15 states retain rack/Wobble/Loss values and default Noise off. Imported v1–v14
states use default order 12345 with Wobble/Loss off. Match/Throw/Clear remain
transient. The older Distort module rejects native rack states v15 and later.

The appended Magnetic controls retain earlier CLAP IDs: shape, warp, morph,
Volume/Filter, note period/sync, Focus Low/High, filter minimum and resonance.
Main and Echo use independent Focus histories with the same shared controls.
The synchronized core comparison covers all12 shapes, seven rates, seeks,
negative positions, latency offsets, activity loss and re-enable transitions
bitwise. This does not establish original graph initialization or whole-rack parity.

Echo free seconds and synchronized whole-note periods are now independent
(period IDs7128/7129). Sync uses four quarter-note beats per whole note; Link
continues selecting the left timing for the right channel. Importing states
before v18 derives period from old shared beat values divided by four, clamped
to the supported1/32–2 whole-note interval. Values outside that interval cannot
retain the earlier study timing exactly. v17 imports also preserve Magnetic
controls, while v16 imports use their default values. Host tests check state
migration, independent timing, native grains and partition-invariant reset.

[The assembled CLAP host report](color-rack-host-validation.json) covers seven
rates, seven regular/mixed partitions, all 120 orders, order and Wobble amount
automation, Echo Clear, independent reordered feedback processing, warm reset,
in-place rendering, convolution paths, state migration, oversampling restart
and latency-matched bypass. Its 413 portable renders process 3,383,296
channel samples, exercising all 33 Noise type controls
and pre/post endpoints, plus mid-batch
stop/start continuity, normal-reactivation full reset, and offline/realtime re-preparation.
This is host validation of the reconstruction, not original-host comparison.
[The reference-resource build](color-rack-reference-host-validation.json)
passes the same suite using local Sounds.xpak-derived Tone and Space payloads.
The optional asset bank enables all 32 complete Space captures and 17 Tone
captures. The portable build uses sparse Space and its two study Tone filters
when the bank is absent. The [full-resource host suite](color-rack-full-space-host-validation.json)
includes 482 renders and 3,948,544 channel samples. See [full FIR boundaries](space-full-ir.md).

## Whole original-host limitation

[The environment check](original-host-availability.json) records Linux x86-64,
a supplied macOS Mach-O v2 target, an `invalid ELF header` loader result and
no Wine. There are also no linked execution environments. The local Windows
installer is v1.0.5, so it cannot establish v2 host parity. No full original
v2 plugin/host render was executed. Native code fixtures execute isolated
numerical/control paths with supplied objects; they are not a substitute.

See the [current remaining-work ledger](remaining-v2.md).

Still open: full constructor/observer initialization and graph scheduling,
v2 Magnetic audio and Codec FFT, Noise stack/random-seek/level smoothing,
native convolution arithmetic/resampling/decay and automatic rack loading,
and complete native-host render/reload comparison. These remain gaps despite
the passing reconstruction-host and isolated numerical tests.

```sh
cmake --build build-release --target retro_color_rack_native color_rack_host_test
ctest --test-dir build-release -R color_rack_host --output-on-failure
```


Main Loss Mode and Echo Loop Loss Mode select Codec independently.
The added parameter IDs 7130–7136 cover main Mode, Dropout Mode, Stretch,
Blur, Mix, Filter Mode and Loop Loss Mode. Both copies share the existing Loss amount balance,
Dropouts, Flux and cutoff controls. Packet Repeat and FFT Freeze are selectable.
Mode and Loss Enable changes that affect Codec latency request a CLAP restart.
The host sees the new delay at activation. The adapter aligns the bypass and
post Noise and includes Codec in Wobble and Echo latency calculations.

The public map now covers all 112 original host automation entries. The map
records correspondence. Full control curves, model ordering, original switch
fades, advanced Codec settings and whole-host fidelity remain open. The
automatic Codec channel sizes verified so far are 1024, 2048 and 4096 samples.
Activating Codec above the current C FFT limit of 8192 stops activation instead
of silently selecting a different transform.
