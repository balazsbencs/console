#include "master_eq.h"

#include "curves.h"
#include "noise_biquad.h"
#include "noise_tone_coeff.h"
#include "relations.h"
#include <math.h>
#include <string.h>

static void cut_coefficients(float coefficients[5], float rate, float hz, float q, bool highpass) {
    const float angle = fminf(hz / rate, .49f) * 6.2831855f;
    const float cosine = cosf(angle);
    const float alpha = (sinf(angle) * .5f) / q;
    const float b1 = highpass ? -1.0f - cosine : 1.0f - cosine;
    const float b0 = b1 * (highpass ? -.5f : .5f);
    const float inverse = 1.0f / (1.0f + alpha);
    coefficients[0] = b0 * inverse;
    coefficients[1] = b1 * inverse;
    coefficients[2] = coefficients[0];
    coefficients[3] = (-2.0f * cosine) * inverse;
    coefficients[4] = (1.0f - alpha) * inverse;
}

void rs_master_eq_set(rs_master_eq *state, const rs_master_eq_params *params) {
    if (!state || !params)
        return;
    const bool clear_low = state->params.low_hard != params->low_hard;
    const bool clear_high = state->params.high_hard != params->high_hard;
    const bool clear_tone = state->params.mode != params->mode;
    const bool disabling = state->params.enabled && !params->enabled;
    state->params = *params;
    if (disabling)
        rs_master_eq_reset(state);
    if (!state->rate)
        return;

    const float lo = retro_log_normalize(params->low_hz, 20, 20000);
    const float hi = retro_log_normalize(params->high_hz, 20, 20000);
    const float scaled_lo = lo * params->magnitude;
    const float scaled_hi = 1 - (1 - hi) * params->magnitude;
    const float low_hz = retro_scale_log(scaled_lo, 20, 20000);
    const float high_hz = retro_scale_log(scaled_hi, 20, 20000);
    if (clear_low || scaled_lo <= 0) {
        memset(state->cut[0].history, 0, sizeof(state->cut[0].history));
        memset(state->one_pole[0], 0, sizeof(state->one_pole[0]));
    }
    if (clear_high || scaled_hi >= 1) {
        memset(state->cut[1].history, 0, sizeof(state->cut[1].history));
        memset(state->cut[2].history, 0, sizeof(state->cut[2].history));
        memset(state->one_pole[1], 0, sizeof(state->one_pole[1]));
    }
    state->low_active = scaled_lo > 0;
    state->high_active = scaled_hi < 1;
    if (params->low_hard && state->low_active) {
        const float q_position = rs_relation_from_to(scaled_lo, 0, 1, .5f, .8f, .999f);
        cut_coefficients(state->cut[0].coefficients, state->rate, low_hz,
                         .1f * powf(50, q_position), true);
    }
    if (params->high_hard && state->high_active) {
        cut_coefficients(state->cut[1].coefficients, state->rate, high_hz, retro_scale_log(.5f, .1f, 5), false);
        memcpy(state->cut[2].coefficients, state->cut[1].coefficients, sizeof(state->cut[1].coefficients));
    }
    state->low_feed = 1 - expf(fminf(low_hz / state->rate, .49f) * -6.2831855f);
    state->high_feed = 1 - expf(fminf(high_hz / state->rate, .49f) * -6.2831855f);

    const float tone = params->tone * params->magnitude;
    const float db = copysignf(tone * tone * 24, tone);
    (void)rs_gain_set(&state->makeup, rs_relation_knob_to_gain(.5f + tone * .5f, 12, -12, .2f, .2f), 0);
    if (params->mode == 1) {
        if (clear_tone)
            (void)rs_peak_eq_set_initial(&state->mid, params->mid_hz, params->mid_q, db);
        else
            (void)rs_peak_eq_set(&state->mid, params->mid_hz, params->mid_q, db);
    } else {
        float unused_compensation;
        if (clear_tone || db == 0)
            memset(state->tilt.history, 0, sizeof(state->tilt.history));
        state->tilt_active = db != 0;
        if (state->tilt_active)
            rs_noise_tone_coeff(state->rate, db, state->tilt.coefficients, &unused_compensation);
    }
}

void rs_master_eq_reset(rs_master_eq *state) {
    memset(state->one_pole, 0, sizeof(state->one_pole));
    memset(state->tilt.history, 0, sizeof(state->tilt.history));
    for (unsigned i = 0; i < 3; ++i)
        memset(state->cut[i].history, 0, sizeof(state->cut[i].history));
    const float tone = state->params.tone * state->params.magnitude;
    const float mid_db = state->params.mode == 1 ? copysignf(tone * tone * 24, tone) : 0;
    (void)rs_peak_eq_set_initial(&state->mid, state->params.mid_hz, state->params.mid_q, mid_db);
    rs_gain_reset(&state->makeup);
    rs_tone_convolution_reset(&state->convolution);
}

bool rs_master_eq_prepare(rs_master_eq *state, float rate) {
    if (!state || !isfinite(rate) || rate < 1000.0f || rate > 1536000.0f)
        return false;
    if (!rs_tone_convolution_prepare(&state->convolution, rate))
        return false;
    state->rate = rate;
    if (!(state->params.mid_hz >= 20.0f && state->params.mid_hz <= 20000.0f))
        state->params.mid_hz = 1000.0f;
    if (!(state->params.mid_q >= 0.01f && state->params.mid_q <= 10000.0f))
        state->params.mid_q = 0.707f;
    if (!rs_peak_eq_set(&state->mid, state->params.mid_hz, state->params.mid_q, 0) ||
        !rs_peak_eq_prepare(&state->mid, rate) ||
        !rs_gain_prepare(&state->makeup, rate))
        return false;
    rs_master_eq_set(state, &state->params);
    rs_master_eq_reset(state);
    return true;
}

static void biquad(rs_master_biquad *state, float *left, float *right, size_t frames) {
    float *channels[] = {left, right};
    for (unsigned c = 0; c < 2; ++c)
        for (size_t i = 0; i < frames; ++i)
            channels[c][i] = rs_noise_biquad_sample(state->coefficients, state->history[c], channels[c][i]);
}

static void one_pole(float memories[2], float feed, bool highpass, float *left, float *right, size_t frames) {
    float *channels[] = {left, right};
    for (unsigned c = 0; c < 2; ++c) {
        float memory = memories[c];
        for (size_t i = 0; i < frames; ++i) {
            const float sample = channels[c][i];
            volatile float bias = (sample - memory) + .0001f;
            memory += (bias - .0001f) * feed;
            channels[c][i] = highpass ? sample - memory : memory;
        }
        memories[c] = memory;
    }
}

void rs_master_eq_process(rs_master_eq *state, float *left, float *right, size_t frames) {
    if (!state->params.enabled)
        return;
    if (state->low_active && state->params.low_hard)
        biquad(&state->cut[0], left, right, frames);
    if (state->high_active && state->params.high_hard) {
        biquad(&state->cut[1], left, right, frames);
        biquad(&state->cut[2], left, right, frames);
    }
    if (state->low_active && !state->params.low_hard)
        one_pole(state->one_pole[0], state->low_feed, true, left, right, frames);
    if (state->high_active && !state->params.high_hard)
        one_pole(state->one_pole[1], state->high_feed, false, left, right, frames);
    const unsigned mode = state->params.mode;
    rs_tone_convolution_process(&state->convolution, mode,
        state->params.tone * state->params.magnitude, left, right, frames);
    if (mode >= 2)
        return;
    if (mode == 1)
        rs_peak_eq_process(&state->mid, left, right, frames);
    else if (state->tilt_active)
        biquad(&state->tilt, left, right, frames);
    rs_gain_process(&state->makeup, left, right, frames);
}
