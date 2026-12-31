#include "dist_v2_tube.h"

#include "classic_chain.h"
#include "classic.h"
#include "curves.h"
#include "magic.h"
#include "noise_biquad.h"
#include "noise_follow_filter.h"
#include "peak_eq.h"
#include "relations.h"
#include "tape_wet.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>

typedef struct {
    float envelope;
    float bias_amount;
} dynamic_bias;

typedef struct {
    float level[2], held[2];
    float previous_input[2], previous_output[2];
} porta_history;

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
    porta_history porta;
    float porta_drive, porta_trim, porta_knee_adjust, porta_attack, porta_release;
    float porta_dc_pole, porta_dc_feed;
    rs_tape_wet tape;
    rs_tape_phase_history tape_dry, tape_remainder;
    bool tape_ready;
    rs_dist_oversampling oversampling[RS_DIST_V2_TYPE_COUNT];
    rs_dist_delay dry_delay, remainder_delay;
    float character_rate;
    float dc_coefficients[5], dc_history[2][4];
    unsigned remaining;
    bool classic_eq_ready[3];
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
    if (!s || (unsigned)character >= RS_DIST_V2_TYPE_COUNT ||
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
    return rs_dist_v2_tube_prepare_oversampling(s, rate, false);
}

bool rs_dist_v2_tube_prepare_oversampling(rs_dist_v2_tube *s, float rate, bool oversampling) {
    if (!s || !rs_dist_v2_focus_prepare(&s->focus, rate))
        return false;
    unsigned factor = oversampling ? rs_dist_oversampling_factor(rate) : 1;
    s->character_rate = rate * (float)factor;
    for (unsigned i = 0; i < RS_DIST_V2_TYPE_COUNT; ++i)
        rs_dist_oversampling_prepare(&s->oversampling[i], factor);
    for (unsigned i = 0; i < 3; ++i) {
        retro_magic_params magic = retro_magic_defaults();
        magic.character = (float)i;
        if (!retro_magic_set(s->magic[i], &magic) || !retro_magic_prepare(s->magic[i], s->character_rate) ||
            !retro_classic_prepare(s->classic[i], s->character_rate))
            return false;
        for (unsigned j = 0; j < 2; ++j) {
            if (!rs_peak_eq_set(&s->classic_eq[i][j], i == 2 ? 850 : 900, i == 2 ? .2f : .4f, 0) ||
                !rs_peak_eq_prepare(&s->classic_eq[i][j], s->character_rate))
                return false;
        }
    }
    for (unsigned j = 0; j < 2; ++j)
        if (!rs_peak_eq_set(&s->heavy_extra[j], 900, .4f, 0) ||
            !rs_peak_eq_prepare(&s->heavy_extra[j], s->character_rate))
            return false;
    rs_noise_follow_filter(rate, 20, s->dc_coefficients);
    rs_noise_follow_filter(s->character_rate, 10, s->preamp_highpass);
    s->porta_dc_pole = expf(-6.2831855f * (10 / s->character_rate));
    s->porta_dc_feed = (1 + s->porta_dc_pole) * .5f;
    /* The Classic Pre emphasis shelves both have unity gain at the factory setting. */
    float angle = fminf(525 / s->character_rate, .49f) * 6.2831855f;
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

static float porta_saturate(float input, float envelope, float positive, float negative) {
    float knee = (1 + envelope) * (input < 0 ? negative : positive);
    knee = fminf(10, fmaxf(.031622775f, knee));
    return (float)(tanh((double)input / ((double)knee + 1e-12)) * (double)knee);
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
    memset(s->classic_eq_ready, 0, sizeof(s->classic_eq_ready));
    s->overload_envelope = 0;
    memset(s->bias, 0, sizeof(s->bias));
    memset(s->preamp_history, 0, sizeof(s->preamp_history));
    s->porta = (porta_history){0};
    float idle_a = porta_saturate(.001f, 0, .55f, .5f);
    float idle_b = porta_saturate(idle_a + .0005f, 0, .6f, .52f);
    s->porta.held[1] = s->porta.level[1] = idle_a;
    s->porta.previous_input[0] = s->porta.previous_input[1] = (idle_b - .001f) - .0005f;
    s->tape_ready = false;
    s->tape_dry = (rs_tape_phase_history){0};
    s->tape_remainder = (rs_tape_phase_history){0};
    for (unsigned i = 0; i < RS_DIST_V2_TYPE_COUNT; ++i)
        rs_dist_oversampling_reset(&s->oversampling[i]);
    s->dry_delay = (rs_dist_delay){0};
    s->remainder_delay = (rs_dist_delay){0};
    memset(s->dc_history, 0, sizeof(s->dc_history));
    s->remaining = 0;
}

static float db_to_gain(float db) {
    return expf((db * .05f) * 2.3025851f);
}

static float porta_envelope_feed(float rate, float normalized) {
    float root = .1f + normalized * (cbrtf(.5f) - .1f);
    float time = root * root * root;
    return 1 - expf(-2 / (rate * time));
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
    if (s->character >= RS_DIST_V2_TAPE) {
        rs_dist_targets t;
        rs_dist_flux_targets(&s->flux, &legacy, &t);
        s->makeup = 1;
        if (s->character == RS_DIST_V2_TAPE) {
            const rs_tape_wet_controls controls = {
                .drive = db_to_gain(-16 + 32 * amount), .width = .7f, .saturation = amount,
                .compand_amount = rs_relation_from_to(amount, 0, 1, .05f, .4f, (.2f - .05f) / (.4f - .05f)),
                .comp_exp_mix = .2f, .tilt = .2f, .bump_frequency = 62,
                .bump_db = retro_scale_fit3(amount, 0, 6, 1.5f),
            };
            if (!s->tape_ready && s->routing.wet_enabled) {
                s->tape_ready = rs_tape_wet_reset(&s->tape, s->focus.rate, 9000, &controls);
                s->tape.head_rate = s->character_rate;
            }
            if (s->tape_ready)
                rs_tape_wet_set(&s->tape, &controls);
            s->makeup = db_to_gain(retro_scale_fit3(amount, -3.7417f, -7, -6));
        } else if (s->character == RS_DIST_V2_CLASSIC_PRE) {
            s->preamp_drive = db_to_gain(16 * amount);
            s->preamp_knee = .5f + 3 * amount;
            s->preamp_trim = db_to_gain(retro_scale_fit3(amount, 0, -3.0351f, -2.9802f));
        } else {
            s->porta_drive = db_to_gain(18 * amount);
            s->porta_trim = db_to_gain(retro_scale_fit3(amount, 0, 8, 2));
            s->porta_knee_adjust = -5 + 10 * rs_relation_from_to(amount, 0, 1, .4f, .2f, .5f);
            float attack = rs_relation_from_to(amount, 0, 1, .01f, .3f, (.1f - .01f) / (.3f - .01f));
            s->porta_attack = porta_envelope_feed(s->character_rate, attack);
            s->porta_release = porta_envelope_feed(s->character_rate, .2f);
        }
        s->flux_in = t.input_gain;
        s->flux_out = t.output_gain;
        s->pre_gain = 1;
        s->post_gain = 1;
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
        int (*set_eq)(rs_peak_eq *, float, float, float) =
            s->classic_eq_ready[i] ? rs_peak_eq_set : rs_peak_eq_set_initial;
        s->classic_eq_ready[i] = true;
        set_eq(&s->classic_eq[i][0], hz, q, t.eq_db[i]);
        set_eq(&s->classic_eq[i][1], hz, q, -t.eq_db[i]);
        if (i == RS_DIST_V2_HEAVY) {
            set_eq(&s->heavy_extra[0], 900, .4f, t.eq_db[0]);
            set_eq(&s->heavy_extra[1], 900, .4f, -t.eq_db[0]);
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

static float porta_follow(rs_dist_v2_tube *s, unsigned stage, float input) {
    porta_history *p = &s->porta;
    float rectified = fabsf(input);
    float feed = rectified > p->level[stage] ? s->porta_attack : s->porta_release;
    p->level[stage] += (rectified - p->level[stage]) * feed;
    feed = p->level[stage] > p->held[stage] ? 1 : s->porta_release;
    p->held[stage] += (p->level[stage] - p->held[stage]) * feed;
    return p->held[stage] * s->porta_knee_adjust;
}

static void process_porta(rs_dist_v2_tube *s, float *left, float *right, size_t frames) {
    float *channels[] = {left, right};
    float compensate = 1 / s->porta_drive;
    for (size_t frame = 0; frame < frames; ++frame) {
        float envelope_a = porta_follow(s, 0, (float)(((double)left[frame] + right[frame]) * .5));
        float a_left = porta_saturate(left[frame] * s->porta_drive + .001f, envelope_a, .55f, .5f);
        float a_right = porta_saturate(right[frame] * s->porta_drive + .001f, envelope_a, .55f, .5f);
        float envelope_b = porta_follow(s, 1, a_left * .5f + a_right * .5f);
        const float stage_a[] = {a_left, a_right};
        for (unsigned c = 0; c < 2; ++c) {
            float sample = porta_saturate(stage_a[c] * s->porta_drive + .0005f, envelope_b, .6f, .52f);
            sample = (sample - .001f) - .0005f;
            float highpass = (sample - s->porta.previous_input[c]) * s->porta_dc_feed +
                s->porta.previous_output[c] * s->porta_dc_pole;
            volatile float biased = highpass + .0001f;
            highpass = biased - .0001f;
            s->porta.previous_input[c] = sample;
            s->porta.previous_output[c] = highpass;
            channels[c][frame] = (highpass * compensate) * s->porta_trim;
        }
    }
}

static void process_character_core(rs_dist_v2_tube *s, float *left, float *right, size_t frames) {
    unsigned i = (unsigned)s->character;
    if (i == RS_DIST_V2_PORTA) {
        process_porta(s, left, right, frames);
        return;
    }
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

static void process_character(rs_dist_v2_tube *s, float *left, float *right, size_t frames) {
    rs_dist_oversampling *oversampling = &s->oversampling[s->character];
    if (s->character == RS_DIST_V2_TAPE) {
        rs_tape_wet_process_oversampled(&s->tape, oversampling, left, right, frames);
    } else if (oversampling->stages) {
        float high_rate[2][RS_DIST_BLOCK * RS_DIST_MAX_FACTOR];
        rs_dist_oversampling_up(oversampling, left, right, high_rate, frames);
        process_character_core(s, high_rate[0], high_rate[1], frames << oversampling->stages);
        rs_dist_oversampling_down(oversampling, high_rate, left, right, frames);
    } else {
        process_character_core(s, left, right, frames);
    }
}

unsigned rs_dist_v2_tube_latency(const rs_dist_v2_tube *s) {
    return s ? s->oversampling[0].latency : 0;
}

void rs_dist_v2_tube_bypass(rs_dist_v2_tube *s, float *left, float *right, size_t frames) {
    if (!s || !left || !right)
        return;
    rs_dist_delay_process(&s->dry_delay, rs_dist_v2_tube_latency(s), left, right, frames);
    s->remainder_delay = (rs_dist_delay){0};
}

void rs_dist_v2_tube_process(rs_dist_v2_tube *s, float *left, float *right, size_t frames) {
    if (!s || !s->focus.rate || !left || !right)
        return;
    while (frames) {
        if (!s->remaining)
            begin_batch(s);
        size_t count = frames < s->remaining ? frames : s->remaining;
        const bool tape = s->character == RS_DIST_V2_TAPE && s->tape_ready && s->routing.wet_enabled;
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
            if (tape && !s->focus.cut)
                rs_tape_phase_process(&s->tape.crossover, &s->tape_remainder, remainder[0], remainder[1], count);
            rs_dist_delay_process(&s->remainder_delay, rs_dist_v2_tube_latency(s), remainder[0], remainder[1], count);
            rs_dist_delay_process(&s->dry_delay, rs_dist_v2_tube_latency(s), left, right, count);
            if (tape && s->routing.dry_mix > 0)
                rs_tape_phase_process(&s->tape.crossover, &s->tape_dry, left, right, count);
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
        } else {
            rs_dist_v2_tube_bypass(s, left, right, count);
            if (tape)
                rs_tape_phase_process(&s->tape.crossover, &s->tape_dry, left, right, count);
        }
        left += count;
        right += count;
        frames -= count;
        s->remaining -= (unsigned)count;
        if (!s->remaining)
            rs_dist_oversampling_finish_batch(&s->oversampling[s->character]);
    }
}
