# Fixed Noise v2 study integration

Color Rack Native 0.2.0 adds two fixed Noise copies around the movable rack.
The resource graph puts pre Noise after input width and before input compression,
and post Noise after output compression but before output width. The post
sidechain comes from MasterEQ before compression. Generated post Noise passes
through Distort latency compensation before its cut filters and ducking.
The current rack has no Codec latency to compensate.

## Recovered controls and numerical paths

`RC20v2_BlockSystemConfig.lua:getNoiseFXSpec` configures kpId 990102 with 33
textures. Both copies contain NoiseCut (HP6 twice, LP6 twice), followed by the
sidechain compressor. The proxy controls fan out into independent copies;
there is no third audio generator and Noise is outside the movable order.
`RC20v2_FxModules.lua` declares seeds 1/2 for pre Noise and 101/102 for post
Noise. The normalized pre/post connection gains are 1-mix and mix.

The new two-stream helper follows the declared Flux gain, smoothing and
modulation equations. The original ModelStore Drive instructions match all
14,336 outputs and generator states over 7,168 ticks, seven rates, both seed
banks and 42 resets. Settings/targets are independently checked against the
resource equations, with original observer ordering excluded.
See [the report](noise-flux-v2-validation.json).

REA decompilation of v2 Noise process `0x5587e0` and native numerical fixtures
confirm the existing Tone arithmetic can be reused: prepare prefix
`0x558420`, control `0x558fb7`, filter `0x559493`. A synthetic sample player
and original resource/constructor preparation are excluded. The comparison
matches 5,308,416 stereo channel samples and 3,566,592 state bytes exactly,
including smoothing, tone changes, reset and irregular partitions across
nine rates. See [Tone validation](noise-tone-v2-validation.json).

The Follow code differs from the older study: v2 bypasses while playing for
normalized Follow below 0.005, and uses that threshold for its default release
branch. `rs_noise_follow_process_v2` preserves that rule without changing the
older API. The original envelope/filter slice with supplied physical metadata
matches 3,244,032 gain samples and 2,493,756 state bytes, including values on
both sides of the threshold. See [Follow validation](noise-follow-v2-validation.json).
The fixture executes `0x559215` and the out-of-line branch at `0x55967c`,
returning at `0x559285` before sample-player rendering. It does not prove
constructor defaults or original sampling/stack behavior.

## Local assets and CLAP behavior

`tools/prepare_noise_v2.py` reads the supplied local Sounds.xpak, verifies XPak
CRC, checks all 33 stack-to-capture references and exports the NXAC files with
a SHA256 manifest. The v2 capture names differ from the v1 assets. No texture
bytes are committed or embedded in the portable module.

```sh
python3 tools/prepare_noise_v2.py '/path/to/Sounds.xpak' /path/to/NoiseV2
RETRO_STUDY_NOISE_V2_DIR=/path/to/NoiseV2 your-clap-host
```

The rack also looks for an installed bank under
`$XDG_DATA_HOME/RetroStudy/NoiseV2` on Linux, or
`~/.local/share/RetroStudy/NoiseV2` when `XDG_DATA_HOME` is unset, and under
`~/Library/Application Support/RetroStudy/NoiseV2` on macOS. An explicit
`RETRO_STUDY_NOISE_V2_DIR` takes precedence. Instances using the same directory share decoded PCM.
An empty bank does not reserve a cache entry. A bank is freed after its last
instance closes.

[The decoded-asset audit](noise-v2-assets-validation.json) confirms all 33
textures load with their original lengths/rates and 37,684,352 finite, nonempty
channel samples.

The shared asset bank loads and decodes on plugin creation. Parameter changes
and audio processing perform no file I/O or decoding. Missing files produce
silence for that texture; they do not substitute v1 assets. The environment
variable must be set before the first rack instance is created.

Noise parameters occupy IDs 7108–7117: Enable, Amount, Type, Tone, Follow,
Duck, Flux, Pre/Post, Low Cut, High Cut. Type follows the 33-entry UI order,
starting with Vinyl A. Both copies have independent playback/filter/duck/Flux
histories. Both start from the same deterministic seek seed per rack instance.
The rack allocates this seed from a process-local counter at instance creation,
following the observed original Store counter. Reset and reactivation reuse
the instance's seed. Which Store IDs the original allocates during a full
plug-in startup still needs verification.

The assembled host suite exercises all 33 types with regular and mixed
partitions, in-place rendering, reset, pre/post endpoints and their midpoint,
plus type-name round trips and mid-batch type/Tone/pre-post automation. Running with the supplied local assets requires
a measurable Noise contribution; the portable run checks the missing-resource
path too. [Resource validation](color-rack-noise-assets-validation.json) records
418 renders and 3,424,256 channel samples with the Noise bank.
This is reconstruction-host validation, not an original-host comparison.

## Stack playback

All 33 shipped stacks point their sole slot back to itself with `JumpTo=0`,
so the parser at 0x48fe2f records loop bounds `[At, HeadLth)`. The stack loader
at 0x48de9a passes those bounds to the LoopedSample factory when the end is
positive. The wrapper reports 0x20000000 virtual source frames at 0x57f4e0.
Its read method at 0x57f5a0 wraps the read offset and caps each child read at
the physical loop end. The supplier at 0x569410 completes the block across
that seam and preserves its stereo interpolation history. The NXAC reader
starts each read at the containing 64-frame codec block.

The candidate uses this supplier before Tone in both Noise paths. On initial
selection, a texture change, or reset, it runs the original default seeded
seek. The seed selects an output-rate position quantized to 64 frames.
The supplier converts that position to source coordinates and prefills
from the NXAC-aligned source cursor. When the module is disabled or its
scaled amount is zero, the adapter preserves the supplier cursor and
resets the level ramp, following the original Enable branch at 0x558950.

The [v2 loop fixture](noise-loop-v2-validation.json) compares 37,684,352
decoded channel samples, 512 decoder coefficients, and 695,772 supplier
channel samples through voice startup and 495 loop seams. Original decoder
and supplier results match bitwise across all 33 textures. The fixture
supplies preloaded cluster records and uses the original numeric table
initializer, NXAC decoder, loop wrapper, supplier and seek. The [bounded source
fixture](noise-supplier-v2-validation.json) separately covers 19,200 reads
and 1,200 seeks.

The original process reads the stack's gain through its virtual getter at
0x558b68 and multiplies it into the target before the batch level smoother.
PCM then passes Tone, optional Follow, and the final constant batch gain
call at 0x559a44. That call multiplies the populated audio planes at 0x55a300.
The C adapter has the same Tone/Follow/level order and uses the shipped stacks'
unity channel gains.

## Remaining fidelity gaps

The original host still needs to verify complete pre/post Noise, cuts, ducking,
graph sleep/wake, asset readiness and transitions, visualization roots and
startup seed allocation. The shipped internal RandomSeekEnable control is
enabled in the rack, and the original's internal automation of that control
is still open.
