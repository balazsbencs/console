# Complete-plan execution progress

The authoritative backlog is COMPLETION-PLAN.md; execution-ledger.json retains
79 entries with separate implementation, validation, integration and acceptance.
The reconstruction remains incomplete. No whole-original-host render has passed.

- Lua 5.1 expands 918 declarations and 112 ordered host automation entries.
  All 112 now have a CLAP correspondence. Internal declarations and full
  physical conversion and integration evidence still need classification.
- Segment-aware Mach-O mapping supplies virtual ranges and zero-fill. Imports,
  rebases and ABI ownership remain specific to each fixture.
- Store InstanceId seed has 20 original segment/getter cases. Startup
  constructor, observer order and first audio remain open.
- Magnetic extended controls, Focus and sync are wired in both Loss copies.
  Free, sync and discontinuous transport/activity comparisons each cover 252
  cases and 1,032,192 channel samples bitwise. Native graph startup remains open.
- Codec is selectable in both Loss copies. The original size rule passes 344
  cases. Prepared channel tests cover 28 cases each with and without freeze,
  main/Echo phase and the 512-bin cap. Packet-repeat sections and Flux ticks
  also have original differential coverage. Complete graph and model audio,
  startup, state transitions and control smoothing need original-host evidence.
- Both Noise paths use the recovered NXAC loop wrapper, supplier and seeded seek.
  The v2 fixture matches all 33 native decodes and 495 seams bitwise with
  preloaded clusters. The rack preserves the source cursor while Noise is
  disabled. Original Store allocation order and graph lifecycle remain open.
- All 32 Space and 17 Tone captures pass original decoder and numeric-loader comparisons. The C full FIR
  matches original convolution through both partition thresholds and long tails
  with peak absolute error 3.35e-8. The local raw capture bank enables the
  full Space path and supports both Tone capture selectors. Live changes
  prepare in a main-thread callback and adopt at a batch boundary. Original
  worker scheduling and effect comparisons remain open.
- Echo grain, Throw, return width and 3 Hz delay time smoothing have original
  numerical evidence. The native rack uses the recovered Echo adapter. Native
  feedback routing, Scrub/Flux and whole-graph comparisons remain open.
  Echo Clear and Throw now invalidate delay histories without zeroing the
  full rings in the audio callback. The grain reader matched a physically
  cleared reference bitwise in 10,000 additional cases.
- Varispeed matches 8,564,480 stereo channel samples bitwise across 78 native
  fixture cases, including fractional grid fades, all resync options, clock
  reanchors and the eight-second history limit. All three shipped automation
  controls are available and the rack exercises active Varispeed with a
  candidate-host tempo ramp at seven rates and seven host partitions. The rack
  keeps the same beat anchor across callbacks on a continuous ramp.
  Original-host startup and continuous tempo ramps remain open.
- Master loudness and meter nodes (`master_loudness_v2`), Match controller
  (`master_match_v2`), maximizer arithmetic (`master_maximizer_v2`) and
  feed-forward compressor (`master_compressor_v2`) are now integrated into the
  native rack across input, Echo feedback loop and output dynamics stages
  (`master_dynamics_v2`). Native global bypass gain ramping
  (`rs_graph_gain_conn_process64`) matches original `0x528120` bitwise across
  105 batches at seven rates, and native Wobble/Magnetic 64-frame activity and
  Focus silence propagation are wired into the rack.
- The local release suite passes 33 tests and 522 full-resource renders
  (4,188,928 stereo channel samples, including all 9 Distort characters and
  Digital v2 full-rack compositions). The Linux realtime probe detected zero
  intercepted allocations, frees, file opens, or mutex acquisitions during
  those callbacks. Full runtime bounds and macOS runtime coverage remain open.
- Noise, Space and Tone support installed user data directories and explicit
  overrides. Capture lifecycle coverage includes failed and cancelled swaps,
  reset, reactivation, and stopped state restore. Linux packaging was exercised
  from the extracted archive. Both native macOS bundles were cross-built and
  checked for both architectures.

The Mac link attempt was blocked by HTTPS reachability. The exact original
plugin has yet to complete a full host render. See the completion plan for the
remaining local work and the final verification order.
