#include "codec_stereo_v2.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>

struct rs_codec_stereo_v2 {
    rs_codec_channel_v2 *channel[2];
    rs_codec_glitch_audio_v2 *packet;
    float *dry;
    unsigned size, cursor;
    float mix, makeup;
    int packet_enabled;
};

void rs_codec_stereo_v2_destroy(rs_codec_stereo_v2 *s) {
    if (!s) return;
    rs_codec_channel_v2_destroy(s->channel[0]);
    rs_codec_channel_v2_destroy(s->channel[1]);
    rs_codec_glitch_audio_v2_destroy(s->packet);
    free(s->dry);
    free(s);
}

rs_codec_stereo_v2 *rs_codec_stereo_v2_create(float rate, const unsigned phase_seed[2],
                                             const uint32_t packet_seed[2]) {
    unsigned size = rs_codec_v2_fft_size(rate);
    if (!size || size > 8192 || !phase_seed || !packet_seed) return NULL;
    rs_codec_stereo_v2 *s = calloc(1, sizeof(*s));
    if (!s) return NULL;
    s->size = size;
    s->dry = calloc((size_t)size * 2, sizeof(float));
    s->channel[0] = rs_codec_channel_v2_create_prepared(rate, phase_seed[0]);
    s->channel[1] = rs_codec_channel_v2_create_prepared(rate, phase_seed[1]);
    s->packet = rs_codec_glitch_audio_v2_create((size_t)ceilf(rate), packet_seed[0], packet_seed[1]);
    if (!s->dry || !s->channel[0] || !s->channel[1] || !s->packet) {
        rs_codec_stereo_v2_destroy(s);
        return NULL;
    }
    s->mix = s->makeup = 1;
    return s;
}

unsigned rs_codec_stereo_v2_latency(const rs_codec_stereo_v2 *s) {
    return s ? s->size : 0;
}

int rs_codec_stereo_v2_reset(rs_codec_stereo_v2 *s, unsigned phase, uint32_t timestamp) {
    if (!s) return 0;
    s->cursor = 0;
    memset(s->dry, 0, (size_t)s->size * 2 * sizeof(float));
    rs_codec_glitch_audio_v2_reset(s->packet);
    for (unsigned c = 0; c < 2; ++c) {
        rs_codec_channel_v2_reset(s->channel[c]);
        if (!rs_codec_channel_v2_prime(s->channel[c], phase, timestamp)) return 0;
    }
    return 1;
}

int rs_codec_stereo_v2_set(rs_codec_stereo_v2 *s, const rs_codec_stereo_params_v2 *p) {
    if (!s || !p || !isfinite(p->makeup) || p->makeup < 0 || p->makeup > 4 ||
        !isfinite(p->mix) || p->mix < 0 || p->mix > 1 ||
        !rs_codec_channel_v2_valid(s->channel[0], &p->channel)) return 0;
    if (p->packet_enabled && !rs_codec_glitch_audio_v2_set(s->packet, &p->packet)) return 0;
    /* Both channel instances have the same rate and validation constraints. */
    rs_codec_channel_v2_set(s->channel[0], &p->channel);
    rs_codec_channel_v2_set(s->channel[1], &p->channel);
    s->packet_enabled = p->packet_enabled;
    s->makeup = p->makeup;
    s->mix = p->mix;
    return 1;
}

void rs_codec_stereo_v2_process(rs_codec_stereo_v2 *s, float *left, float *right, size_t frames) {
    if (!s || !left || !right || left == right) return;
    while (frames) {
        unsigned count = frames < 64 ? (unsigned)frames : 64;
        if (s->packet_enabled) rs_codec_glitch_audio_v2_process(s->packet, left, right, count);
        float dry[2][64];
        for (unsigned i = 0; i < count; ++i) {
            unsigned cursor = s->cursor;
            dry[0][i] = s->dry[cursor];
            dry[1][i] = s->dry[s->size + cursor];
            s->dry[cursor] = left[i];
            s->dry[s->size + cursor] = right[i];
            s->cursor = (cursor + 1) & (s->size - 1);
        }
        rs_codec_channel_v2_process(s->channel[0], left, count);
        rs_codec_channel_v2_process(s->channel[1], right, count);
        for (unsigned i = 0; i < count; ++i) {
            left[i] = (left[i] * s->makeup - dry[0][i]) * s->mix + dry[0][i];
            right[i] = (right[i] * s->makeup - dry[1][i]) * s->mix + dry[1][i];
        }
        left += count;
        right += count;
        frames -= count;
    }
}
