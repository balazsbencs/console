#include "dist_v2_tube.h"

#include "classic_chain.h"
#include "classic.h"
#include "curves.h"
#include "magic.h"
#include "noise_biquad.h"
#include "noise_follow_filter.h"
#include "peak_eq.h"
#include "relations.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>

typedef struct {
    float envelope;
    float bias_amount;
} dynamic_bias;

struct rs_dist_v2_tube {
    retro_magic *magic[3];
    retro_classic *classic[3];
    rs_peak_eq classic_eq[3][2], heavy_extra[2];
    rs_dist_flux flux;
    rs_dist_v2_type character, requested_character;
    rs_dist_v2_focus focus;
    rs_dist_v2_tube_params parameters;
    rs_dist_v2_targets routing;
    float pre_gain, post_gain, makeup, flux_in, flux_out, flux_amount;
    float overload, overload_amount, overload_envelope;
    float attack, release, bias_smoothing;
    dynamic_bias bias[RS_DIST_V2_TYPE_COUNT];
    float preamp_shelf[5], preamp_highpass[5], preamp_history[2][3][4];
    float preamp_drive, preamp_knee, preamp_trim;
    float dc_coefficients[5], dc_history[2][4];
    unsigned remaining;
};

rs_dist_v2_tube *rs_dist_v2_tube_create(void) {
    rs_dist_v2_tube *s = calloc(1, sizeof(*s));
    if (!s)
        return NULL;
    for (unsigned i = 0; i < 3; ++i) {
        s->magic[i] = retro_magic_create();
        s->classic[i] = retro_classic_create();
        if (!s->magic[i] || !s->classic[i]) {
            rs_dist_v2_tube_destroy(s);
            return NULL;
        }
    }
    s->parameters = (rs_dist_v2_tube_params){
        .mix = 1, .magnitude = 1, .low_hz = 20, .high_hz = 20000,
    };
    s->requested_character = RS_DIST_V2_TUBE_PAIR;
    return s;
}

void rs_dist_v2_tube_destroy(rs_dist_v2_tube *s) {
    if (s) {
        for (unsigned i = 0; i < 3; ++i) {
            retro_magic_destroy(s->magic[i]);
            retro_classic_destroy(s->classic[i]);
        }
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

bool rs_dist_v2_tube_set_model(rs_dist_v2_tube *s, rs_dist_v2_type character, float flux) {
    if (!s || ((unsigned)character > RS_DIST_V2_IRON && character != RS_DIST_V2_CLASSIC_PRE) ||
        !(flux >= 0 && flux <= 1))
        return false;
    s->requested_character = character;
    s->flux_amount = flux;
    return true;
}

bool rs_dist_v2_tube_set_overload(rs_dist_v2_tube *s, float overload) {
    if (!s || !(overload >= 0 && overload <= 1))
        return false;
    s->overload_amount = overload;
    return true;
}

bool rs_dist_v2_tube_prepare(rs_dist_v2_tube *s, float rate) {
    if (!s || !rs_dist_v2_focus_prepare(&s->focus, rate))
        return false;
    for (unsigned i = 0; i < 3; ++i) {
        retro_magic_params magic = retro_magic_defaults();
        magic.character = (float)i;
        if (!retro_magic_set(s->magic[i], &magic) || !retro_magic_prepare(s->magic[i], rate) ||
            !retro_classic_prepare(s->classic[i], rate))
            return false;
        for (unsigned j = 0; j < 2; ++j) {
            if (!rs_peak_eq_set(&s->classic_eq[i][j], i == 2 ? 850 : 900, i == 2 ? .2f : .4f, 0) ||
                !rs_peak_eq_prepare(&s->classic_eq[i][j], rate))
                return false;
        }
    }
    for (unsigned j = 0; j < 2; ++j)
        if (!rs_peak_eq_set(&s->heavy_extra[j], 900, .4f, 0) ||
            !rs_peak_eq_prepare(&s->heavy_extra[j], rate))
            return false;
    rs_noise_follow_filter(rate, 20, s->dc_coefficients);
    rs_noise_follow_filter(rate, 10, s->preamp_highpass);
    /* The Classic Pre emphasis shelves both have unity gain at the factory setting. */
    float angle = fminf(525 / rate, .49f) * 6.2831855f;
    float alpha = (sinf(angle) * .5f) / .707f;
    float twice_alpha = alpha + alpha;
    float inverse = 1 / (2 + twice_alpha);
    s->preamp_shelf[0] = 1;
    s->preamp_shelf[1] = (-4 * cosf(angle)) * inverse;
    s->preamp_shelf[2] = (2 - twice_alpha) * inverse;
    s->preamp_shelf[3] = s->preamp_shelf[1];
    s->preamp_shelf[4] = s->preamp_shelf[2];
    s->attack = expf(-2.1972246f / (rate * .01f));
    s->release = expf(-2.1972246f / (rate * .666f));
    s->bias_smoothing = expf(-6.2831855f / rate);
    rs_dist_v2_tube_reset(s);
    return true;
}

void rs_dist_v2_tube_reset(rs_dist_v2_tube *s) {
    if (!s)
        return;
    rs_dist_v2_focus_reset(&s->focus);
    for (unsigned i = 0; i < 3; ++i) {
        retro_magic_reset(s->magic[i]);
        retro_classic_reset(s->classic[i]);
        for (unsigned j = 0; j < 2; ++j)
            rs_peak_eq_reset(&s->classic_eq[i][j]);
    }
    for (unsigned j = 0; j < 2; ++j)
        rs_peak_eq_reset(&s->heavy_extra[j]);
    rs_dist_flux_reset(&s->flux, 7);
    s->overload_envelope = 0;
    memset(s->bias, 0, sizeof(s->bias));
    memset(s->preamp_history, 0, sizeof(s->preamp_history));
    memset(s->dc_history, 0, sizeof(s->dc_history));
    s->remaining = 0;
}

static float db_to_gain(float db) {
    return expf((db * .05f) * 2.3025851f);
}

static void begin_batch(rs_dist_v2_tube *s) {
    const rs_dist_v2_tube_params *p = &s->parameters;
    float amount = p->amount * p->magnitude;
    s->character = s->requested_character;
    rs_dist_flux_tick(&s->flux, s->focus.rate, p->magnitude, s->flux_amount, p->amount);
    retro_dist_chain_params legacy = {
        .amount = p->amount, .mix = p->mix, .magnitude = p->magnitude,
    };
    float pre_db, post_db;
    s->overload = s->overload_amount;
    rs_dist_v2_map(s->character, amount, p->mix, s->overload, p->enabled, &s->routing);
    rs_dist_v2_focus_set(&s->focus, p->low_hz, p->high_hz, p->cut);
    if (s->character == RS_DIST_V2_CLASSIC_PRE) {
        rs_dist_targets t;
        rs_dist_flux_targets(&s->flux, &legacy, &t);
        s->preamp_drive = db_to_gain(16 * amount);
        s->preamp_knee = .5f + 3 * amount;
        s->preamp_trim = db_to_gain(retro_scale_fit3(amount, 0, -3.0351f, -2.9802f));
        s->flux_in = t.input_gain;
        s->flux_out = t.output_gain;
        s->pre_gain = 1;
        s->post_gain = 1;
        s->makeup = 1;
        s->remaining = 64;
        return;
    }
    if (s->character < RS_DIST_V2_TUBE_PAIR) {
        unsigned i = (unsigned)s->character;
        rs_classic_targets t;
        rs_classic_chain_targets(&s->flux, &legacy, &t);
        retro_classic_params c = retro_classic_defaults();
        c.character = (float)i;
        c.mix = 100;
        c.amount = t.engine_amount[i];
        c.dist_db = t.engine_db[i];
        c.output_hz = t.output_hz[i];
        c.reference_db = t.reference_db[i];
        retro_classic_set(s->classic[i], &c);
        float hz = i == 2 ? 850 : 900, q = i == 2 ? .2f : .4f;
        rs_peak_eq_set(&s->classic_eq[i][0], hz, q, t.eq_db[i]);
        rs_peak_eq_set(&s->classic_eq[i][1], hz, q, -t.eq_db[i]);
        if (i == RS_DIST_V2_HEAVY) {
            rs_peak_eq_set(&s->heavy_extra[0], 900, .4f, t.eq_db[0]);
            rs_peak_eq_set(&s->heavy_extra[1], 900, .4f, -t.eq_db[0]);
        }
        pre_db = t.pre_db;
        post_db = t.post_db;
        s->flux_in = t.input_gain;
        s->flux_out = t.output_gain;
    } else {
        unsigned i = (unsigned)s->character - RS_DIST_V2_TUBE_PAIR;
        rs_dist_targets t;
        rs_dist_flux_targets(&s->flux, &legacy, &t);
        retro_magic_params magic = retro_magic_defaults();
        magic.character = (float)i;
        magic.amount = t.engine_amount[i];
        retro_magic_set(s->magic[i], &magic);
        pre_db = i == 0 ? t.tube_db : i == 2 ? t.iron_db : 0;
        post_db = -pre_db;
        s->flux_in = t.input_gain;
        s->flux_out = t.output_gain;
    }
    s->pre_gain = db_to_gain(-12) * db_to_gain(pre_db);
    s->post_gain = db_to_gain(post_db) * db_to_gain(12);
    s->makeup = db_to_gain(s->routing.makeup_db);
    s->remaining = 64;
}

static float follow(float previous, float input, float attack, float release) {
    return (previous - input) * (input > previous ? attack : release) + input;
}

static void apply_overload(rs_dist_v2_tube *s, float *left, float *right, float *gain, size_t frames) {
    dynamic_bias *bias = &s->bias[s->character];
    for (size_t i = 0; i < frames; ++i) {
        float level = (fabsf(left[i]) + fabsf(right[i])) * .5f;
        s->overload_envelope = follow(s->overload_envelope, level, s->attack, s->release);
        gain[i] = fminf(1 + (8 * s->overload) * s->overload_envelope, 63.095699f);
        float driven_left = left[i] * gain[i];
        float driven_right = right[i] * gain[i];
        float mid = (driven_left + driven_right) * .5f;
        bias->envelope = follow(bias->envelope, mid, s->attack, s->release);
        bias->bias_amount = bias->bias_amount * s->bias_smoothing +
            s->routing.dynamic_bias * (1 - s->bias_smoothing);
        float offset = bias->envelope * bias->bias_amount;
        left[i] = driven_left + offset;
        right[i] = driven_right + offset;
    }
}

static void process_character(rs_dist_v2_tube *s, float *left, float *right, size_t frames) {
    unsigned i = (unsigned)s->character;
    if (i == RS_DIST_V2_CLASSIC_PRE) {
        float *channels[] = {left, right};
        float level = 1 / s->preamp_knee;
        for (unsigned c = 0; c < 2; ++c) {
            float (*history)[4] = s->preamp_history[c];
            for (size_t frame = 0; frame < frames; ++frame) {
                float signal = channels[c][frame] * s->preamp_drive;
                signal = rs_noise_biquad_sample(s->preamp_shelf, history[0], signal);
                for (unsigned stage = 0; stage < 3; ++stage)
                    signal = tanhf(signal * s->preamp_knee) * level;
                signal = rs_noise_biquad_sample(s->preamp_shelf, history[1], signal);
                signal = rs_noise_biquad_sample(s->preamp_highpass, history[2], signal);
                channels[c][frame] = signal * s->preamp_trim;
            }
        }
        return;
    }
    if (i >= RS_DIST_V2_TUBE_PAIR) {
        retro_magic_process(s->magic[i - RS_DIST_V2_TUBE_PAIR], left, right, frames);
        return;
    }
    if (i == RS_DIST_V2_HEAVY)
        rs_peak_eq_process(&s->heavy_extra[0], left, right, frames);
    rs_peak_eq_process(&s->classic_eq[i][0], left, right, frames);
    retro_classic_process(s->classic[i], left, right, frames);
    if (i == RS_DIST_V2_HEAVY)
        rs_peak_eq_process(&s->heavy_extra[1], left, right, frames);
    rs_peak_eq_process(&s->classic_eq[i][1], left, right, frames);
}

void rs_dist_v2_tube_process(rs_dist_v2_tube *s, float *left, float *right, size_t frames) {
    if (!s || !s->focus.rate || !left || !right)
        return;
    while (frames) {
        if (!s->remaining)
            begin_batch(s);
        size_t count = frames < s->remaining ? frames : s->remaining;
        if (s->routing.wet_enabled && s->routing.wet_input > 0) {
            float wet[2][64], remainder[2][64], overload_gain[64];
            float input_gain = s->routing.wet_input * s->flux_in;
            for (size_t i = 0; i < count; ++i) {
                wet[0][i] = left[i] * input_gain;
                wet[1][i] = right[i] * input_gain;
            }
            rs_dist_v2_focus_process(&s->focus, wet[0], wet[1], remainder[0], remainder[1], count);
            apply_overload(s, wet[0], wet[1], overload_gain, count);
            for (unsigned c = 0; c < 2; ++c)
                for (size_t i = 0; i < count; ++i)
                    wet[c][i] *= s->pre_gain;
            process_character(s, wet[0], wet[1], count);
            float *out[] = {left, right};
            for (unsigned c = 0; c < 2; ++c)
                for (size_t i = 0; i < count; ++i) {
                    float band = wet[c][i] * s->post_gain * s->makeup;
                    band = rs_noise_biquad_sample(s->dc_coefficients, s->dc_history[c], band);
                    band *= 1 + .7f * (1 / overload_gain[i] - 1);
                    if (!s->focus.cut)
                        band += remainder[c][i];
                    out[c][i] = out[c][i] * s->routing.dry_mix + band * s->flux_out;
                }
        }
        left += count;
        right += count;
        frames -= count;
        s->remaining -= (unsigned)count;
    }
}
