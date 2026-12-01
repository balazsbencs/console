#include "dist_v2_tube.h"

#include "dist_v2.h"
#include "magic.h"
#include "noise_biquad.h"
#include "noise_follow_filter.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>

struct rs_dist_v2_tube {
    retro_magic *magic;
    rs_dist_v2_focus focus;
    rs_dist_v2_tube_params parameters;
    rs_dist_v2_targets routing;
    float before_tube, after_tube, makeup;
    float dc_coefficients[5], dc_history[2][4];
    unsigned remaining;
};

rs_dist_v2_tube *rs_dist_v2_tube_create(void) {
    rs_dist_v2_tube *s = calloc(1, sizeof(*s));
    if (!s)
        return NULL;
    s->magic = retro_magic_create();
    if (!s->magic) {
        free(s);
        return NULL;
    }
    s->parameters = (rs_dist_v2_tube_params){.mix = 1, .magnitude = 1, .low_hz = 20, .high_hz = 20000};
    return s;
}

void rs_dist_v2_tube_destroy(rs_dist_v2_tube *s) {
    if (s) {
        retro_magic_destroy(s->magic);
        free(s);
    }
}

bool rs_dist_v2_tube_set(rs_dist_v2_tube *s, const rs_dist_v2_tube_params *p) {
    if (!s || !p || !(p->amount >= 0 && p->amount <= 1) ||
        !(p->mix >= 0 && p->mix <= 1) || !(p->magnitude >= 0 && p->magnitude <= 1) ||
        !(p->low_hz >= 20 && p->low_hz <= 20000) || !(p->high_hz >= 20 && p->high_hz <= 20000))
        return false;
    s->parameters = *p;
    return true;
}

bool rs_dist_v2_tube_prepare(rs_dist_v2_tube *s, float rate) {
    if (!s || !rs_dist_v2_focus_prepare(&s->focus, rate))
        return false;
    retro_magic_params magic = retro_magic_defaults();
    magic.mix = 100;
    if (!retro_magic_set(s->magic, &magic) || !retro_magic_prepare(s->magic, rate))
        return false;
    rs_noise_follow_filter(rate, 20, s->dc_coefficients);
    rs_dist_v2_tube_reset(s);
    return true;
}

void rs_dist_v2_tube_reset(rs_dist_v2_tube *s) {
    if (!s)
        return;
    rs_dist_v2_focus_reset(&s->focus);
    retro_magic_reset(s->magic);
    memset(s->dc_history, 0, sizeof(s->dc_history));
    s->remaining = 0;
}

static float db_to_gain(float db) {
    return expf((db * .05f) * 2.3025851f);
}

static void begin_batch(rs_dist_v2_tube *s) {
    const rs_dist_v2_tube_params *p = &s->parameters;
    float amount = p->amount * p->magnitude;
    rs_dist_v2_map(RS_DIST_V2_TUBE_PAIR, amount, p->mix, 0, p->enabled, &s->routing);
    rs_dist_v2_focus_set(&s->focus, p->low_hz, p->high_hz, p->cut);
    retro_magic_params magic = retro_magic_defaults();
    magic.mix = 100;
    magic.amount = amount * 100;
    retro_magic_set(s->magic, &magic);
    float drive_db = 22 * amount;
    s->before_tube = db_to_gain(-12) * db_to_gain(drive_db);
    s->after_tube = db_to_gain(-drive_db) * db_to_gain(12);
    s->makeup = db_to_gain(s->routing.makeup_db);
    s->remaining = 64;
}

void rs_dist_v2_tube_process(rs_dist_v2_tube *s, float *left, float *right, size_t frames) {
    if (!s || !s->focus.rate || !left || !right)
        return;
    while (frames) {
        if (!s->remaining)
            begin_batch(s);
        size_t count = frames < s->remaining ? frames : s->remaining;
        if (s->routing.wet_enabled && s->routing.wet_input > 0) {
            float wet[2][64], remainder[2][64];
            for (size_t i = 0; i < count; ++i) {
                wet[0][i] = left[i] * s->routing.wet_input;
                wet[1][i] = right[i] * s->routing.wet_input;
            }
            rs_dist_v2_focus_process(&s->focus, wet[0], wet[1], remainder[0], remainder[1], count);
            for (unsigned c = 0; c < 2; ++c)
                for (size_t i = 0; i < count; ++i)
                    wet[c][i] *= s->before_tube;
            retro_magic_process(s->magic, wet[0], wet[1], count);
            float *out[] = {left, right};
            for (unsigned c = 0; c < 2; ++c)
                for (size_t i = 0; i < count; ++i) {
                    float band = wet[c][i] * s->after_tube * s->makeup;
                    band = rs_noise_biquad_sample(s->dc_coefficients, s->dc_history[c], band);
                    float sample = out[c][i] * s->routing.dry_mix + band;
                    out[c][i] = s->focus.cut ? sample : sample + remainder[c][i];
                }
        }
        left += count;
        right += count;
        frames -= count;
        s->remaining -= (unsigned)count;
    }
}
