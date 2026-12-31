# Movable v2 PatchBay

The five digits identify Wobble (1), Distort (2), Digital (3), Space (4) and
Loss (5). `12345` is the resource default. The Echo PatchBay receives the same
order; its Space slot is a passthrough and Space processes the delay return
outside the feedback loop.

## Native code

RTTI resolves `cPatchBay` type information at `0x1806d80`, main vtable
`0x1806cc0`. Routing apply is `0x55bfe0`, the order/batch callback is
`0x55c2a0`, preparation is `0x55c640`, and audio pull/output envelope is
`0x55c6a0`. Saved REA evidence:

- Apply: `ev_9024f8455c17eedbd902a171f270aa13bca2390980af0a491ed78d2067c20431`.
- Callback: `ev_05abaa378aa9f2be4d9d9c8a53d7535d31563c92c5c909d10e87f91222839ff0`.
- Audio: `ev_aeca53cab9fb22ec2a372309278e97d12879eab0b8eb7dda2ad7446c2e0057f4`.

The native requested/current codes are state `0x204`/`0x208`.
Predecessors at `0x20c` and successors at `0x234` connect each numbered
send/return; index zero identifies the outside input/output. The apply routine
validates decimal digits, canonicalizes invalid internal values to the default,
updates both maps, and publishes OrderLoaded. The public C/CLAP setter rejects
invalid orders atomically before they reach that internal stage.

## Anti-click switching

An order change starts a fade down while retaining the current graph. The batch
callback decrements the counter, then rewires only when it reaches zero. The
new graph fades back up. Further requests during fade-out replace the pending
order; a request during fade-in reverses the counter using the native formula.

With sample rate `fs` and physical AntiClickLength in milliseconds, each half
has `ceilf((fs*ms)/128000)` 64-frame batches. The denominator is 128,000,
not 64,000, because the parameter covers both fade halves. Native metadata
names it AntiClickLength, displays milliseconds, and supplies normalized
0.1 over a linear 0–1000 ms range. The rack adapter uses 100 ms.

For counter `n` and half-length `L`, fade-out interpolates from `n/L` to
`(n-1)/L` over samples 1 through 64. Fade-in complements both endpoints.
The implementation preserves the original operation order. No module is reset
when it moves. Preparation/full adapter reset installs the selected graph
without an order-change fade.

`src/dsp/patchbay.c` provides the routing plan and transition state. The rack
adapter advances it once per admitted engine batch, uses its current order for
both paths, applies the envelope after the main rack and inside the Echo loop,
and keeps Space after the Echo delay return. This follows the declared local
routing; the original observer notification graph is not instantiated.

## Validation

[The native report](patchbay-v2-validation.json) covers all 120 maps and 21
transition scenarios at seven rates with zero, 10 and 100 ms switching lengths.
All 393,600 output gain samples match bit for bit. Original apply, preparation,
callbacks and audio code execute with synthetic Store and identity port pulls;
state counters, predecessor/successor maps, delayed rewires and interrupted
fades are compared. Complete graph pulls and actual module audio are outside
this fixture. Parameter-notification timing is explicitly supplied.

```sh
python3 tools/compare_native_patchbay.py BINARY build-release/libretro_dsp.so --output REPORT
```
