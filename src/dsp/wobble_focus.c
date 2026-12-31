#include "wobble_focus.h"
#include <math.h>
#include <string.h>

static float coefficient(float hz, float rate) {
    float ratio = hz / rate;
    float exponent = ratio < .49998998641967773f ? ratio * -6.2831854820251465f : -3.1415297985076904f;
    return 1.0f - expf(exponent);
}

int retro_wobble_focus_set(retro_wobble_focus *s, float low, float high) {
    if (!s || !s->rate || !isfinite(low) || !isfinite(high) ||
        low < 20 || low > 20000 || high < 20 || high > 20000) return 0;
    s->low_hz = low; s->high_hz = high;
    for (unsigned c = 0; c < 2; ++c) for (unsigned i = 0; i < 4; ++i) {
        retro_wobble_focus_leaf *v = &s->leaf[c][i];
        int highpass = i < 2;
        float hz = highpass ? low : high;
        if (highpass && hz == 20) v->target = 0;
        else if (!highpass && hz == 20000) v->target = 1;
        else {
            if (highpass ? v->current < 9.999999747378752e-06f : v->current > .9998999834060669f)
                v->bypass = 0;
            v->target = coefficient(hz, s->rate);
        }
    }
    return 1;
}

int retro_wobble_focus_prepare(retro_wobble_focus *s, float rate) {
    if (!s || !isfinite(rate) || rate < 1000 || rate > 1536000) return 0;
    memset(s, 0, sizeof(*s));
    s->rate = rate;
    s->slew_feed = 1.0f - expf(((64.0f * 10.0f) / rate) * -6.2831854820251465f);
    retro_wobble_focus_set(s, 20, 20000);
    retro_wobble_focus_reset(s);
    return 1;
}

void retro_wobble_focus_reset(retro_wobble_focus *s) {
    if (s) for (unsigned c = 0; c < 2; ++c) for (unsigned i = 0; i < 4; ++i) {
        s->leaf[c][i].history = 0;
        s->leaf[c][i].current = s->leaf[c][i].target;
    }
}

static int process_leaf(retro_wobble_focus_leaf *v, float feed, int highpass, float *data, int silent) {
    if (v->bypass || (silent && fabsf(v->history) <= 9.999999974752427e-07f)) {
        v->history = 0;
        return silent;
    }
    v->current = (v->target - v->current) * feed + v->current;
    if (highpass ? v->current < 9.999999747378752e-06f : v->current > .9998999834060669f) {
        v->bypass = 1;
        return silent;
    }
    for (unsigned i = 0; i < 64; ++i) {
        float input = data[i];
        v->history = (input - v->history) * v->current + v->history;
        data[i] = highpass ? input - v->history : v->history;
    }
    if (fabsf(v->history) < 9.999999717180685e-10f) v->history = 0;
    return 0;
}

int retro_wobble_focus_process(retro_wobble_focus *s, float left[64], float right[64],
    float remainder_left[64], float remainder_right[64], int active) {
    if (!s || !s->rate || !left || !right || !remainder_left || !remainder_right ||
        (active != 0 && active != 1)) return -1;
    float original[2][64];
    float *band[] = {left, right}, *remainder[] = {remainder_left, remainder_right};
    for (unsigned c = 0; c < 2; ++c) for (unsigned i = 0; i < 64; ++i) {
        original[c][i] = active ? band[c][i] : 0;
        band[c][i] = original[c][i];
    }
    int silent = !active;
    for (unsigned i = 0; i < 4; ++i) {
        int left_silent = process_leaf(&s->leaf[0][i], s->slew_feed, i < 2, left, silent);
        int right_silent = process_leaf(&s->leaf[1][i], s->slew_feed, i < 2, right, silent);
        if (!left_silent && right_silent) memset(right, 0, 64 * sizeof(float));
        silent = left_silent && right_silent;
    }
    for (unsigned c = 0; c < 2; ++c) for (unsigned i = 0; i < 64; ++i)
        remainder[c][i] = original[c][i] - band[c][i];
    return !silent;
}
