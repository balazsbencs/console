# Echo caller recovery

Pinned original SHA256: 6d74a315f4ccb55ce5aafb100586718a4b2283443a635475e7c43909f7a34f02.

## Production integration

Native mode now uses recovered64-sample Throw control cadence, two-observation
gate filtering, native send/return sample ramps, finite per-channel feedback
duck windows and Throw-only rising-edge clearing. Legacy behavior is retained.
Native readers do not inspect the study filled counter: clearing invalidates
the native voice bank and zeroes the ring. RNG continuity is retained on Throw.

Constructor binding calls0x4fca83..0x4fccba identify model offsets+2498
ThrowOnly,+2580 ThrowGain,+2668 ThrowFeedback,+2750 ThrowRepeats,+2838 ThrowDuck,
+2920 ThrowLevel,+2a08 ThrowRelease. Resource definitions agree. Caller
0x4ff028..0x4ff0f9 supplies base send1, ThrowGain, ThrowLevel, ThrowRepeats,
hold .08s, ThrowOnly and ThrowRelease. Six is the repeats multiplier. Gate is
current-positive AND previous-positive. Prepare establishes rate and64/rate;
reset establishes send/target and return/target all1, other ramps0.

Throw entry initializes left/right duck windows: total=trunc(delaySamples+1),
attack=max(1,min(trunc(.015*fs),total/3)), release similarly .020*fs.
At sample cursor i, gain=1+(ThrowDuck-1)*min(1,(total-i-1)/release,(i+1)/attack).
ThrowReturn publication is active ? max(.001,(3-2*d)*(d*d)) :0, where d is the
native duck control value. Its auxiliary graph gain at amount0 is -6dB.

Native return stage processes Space return before Throw return ramp and Width.
A separate ring plane stores LEFT wet; Haas-delayed left feeds output-left,
right remains current right. Width under1 uses midpoint/side narrowing. The
10Hz width smoother adds1e-4 then subtracts1e-4 with float rounding and snaps
within1e-5. Native Haas formula reaches20ms atwidth2, despite Lua comments10ms.

## Validation

- Throw helper:168000 original ticks bitwise. Recovered outer control policies:
  another16800 ticks with64 sample ramp steps, bytewise native-helper equality.
  The sample-ramp branch comparisons are source-transcribed, not original
  full-caller execution.
- Production return/Width:35 scenarios (seven rates x five width trajectories),
  224000 samples bitwise against original stage0x500f10 entered through original
  prologue/epilogue. Model getter, buffers/ring/controls supplied; cache/meter,
  graph and full Echo excluded. Fixture tests/echo_return_v2_shim.c and tool
  compare_native_echo_return_v2.py retain this boundary.
- Native supplied-context smoother0x502b10:80000 original ticks bitwise.
  Its physical-control mapping and production use remain unresolved.
- tests/echo_native_reset.c verifies stale samples/voices cannot survive
  Throw-only or Clear; tests/echo_native_partition.c checks10seconds of
  Throw-only, grains, pitch/inversion over1..61 and64 frame host partitions:
  all960000 stereo samples bitwise, finite. Both pass release and ASan/UBSan.
- Main color_rack_host passes after integration.

REA send/return evidence is retained in analysis/toolchain/v2-echo-send-rea.json
(entry0x4fe6b0) and v2-echo-return-rea.json (entry0x5007d0), with corresponding
.c pseudocode files. Original VA preserved in raw-slice analysis.

## Remaining I01-I03 gaps

The native rack now uses the two cascaded 3 Hz delay time poles validated in
280,000 original sample ticks. The original tap subtracts 65 samples because
its ring has a cached previous 64-frame return and a last-written cursor.
The rack loop runs inline with a next-write cursor and subtracts the actual
effect latency instead. That includes Codec when selected in the loop. Full
native graph comparisons, including automation during active feedback, remain
open. Native Scrub/Flux mapping, feedback filtering and transient smoothing
also require further work. The original advanced Throw defaults are supplied
by the adapter. Whole-plugin Echo and Space return comparisons await macOS.
