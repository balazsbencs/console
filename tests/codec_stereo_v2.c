#include "codec_stereo_v2.h"

#include <assert.h>
#include <math.h>
#include <string.h>

enum { FRAMES = 8192 };
static float input[2][FRAMES], block[2][FRAMES], split[2][FRAMES];

int main(void) {
    const unsigned seed[2] = {243, 244};
    const uint32_t packet_seed[2] = {rs_codec_glitch_seed_v2(0), rs_codec_glitch_seed_v2(1)};
    rs_codec_stereo_v2 *a = rs_codec_stereo_v2_create(96000, seed, packet_seed);
    rs_codec_stereo_v2 *b = rs_codec_stereo_v2_create(96000, seed, packet_seed);
    assert(a && b && rs_codec_stereo_v2_latency(a) == 2048);
    for (unsigned i = 0; i < FRAMES; ++i) {
        input[0][i] = sinf((float)i * .07f) * .5f;
        input[1][i] = cosf((float)i * .03f) * .4f;
    }
    rs_codec_stereo_params_v2 p = {
        .channel = {.formant_factor = .83f, .formant_exponent = 1,
                    .envelope_smoothing = .8f, .lossy = {.rate = 96000}},
        .makeup = 1, .mix = 0,
    };
    assert(rs_codec_stereo_v2_set(a, &p));
    memcpy(block, input, sizeof(block));
    rs_codec_stereo_v2_process(a, block[0], block[1], FRAMES);
    for (unsigned c = 0; c < 2; ++c)
        for (unsigned i = 0; i < FRAMES; ++i)
            assert(block[c][i] == (i < 2048 ? 0 : input[c][i - 2048]));

    p.mix = .7f;
    p.packet_enabled = 1;
    p.packet.amount = .6f;
    p.packet.mix = .7f;
    p.packet.packet_control = .4f;
    p.packet.variance = .5f;
    assert(rs_codec_glitch_prepare_v2(&p.packet, 96000, 4, 96000));
    assert(rs_codec_stereo_v2_set(a, &p) && rs_codec_stereo_v2_set(b, &p));
    assert(rs_codec_stereo_v2_reset(a, 2, 64) && rs_codec_stereo_v2_reset(b, 2, 64));
    memcpy(block, input, sizeof(block));
    memcpy(split, input, sizeof(split));
    rs_codec_stereo_v2_process(a, block[0], block[1], FRAMES);
    for (unsigned at = 0; at < FRAMES;) {
        unsigned count = at % 89 + 1;
        if (count > FRAMES - at) count = FRAMES - at;
        rs_codec_stereo_v2_process(b, split[0] + at, split[1] + at, count);
        at += count;
    }
    assert(memcmp(block, split, sizeof(block)) == 0);
    assert(fabsf(block[0][3000] - input[0][3000 - 2048]) > 1e-4f);
    rs_codec_stereo_v2_destroy(a);
    rs_codec_stereo_v2_destroy(b);
    return 0;
}
