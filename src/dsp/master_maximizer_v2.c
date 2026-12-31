#include "master_maximizer_v2.h"
#include "noise_tone_coeff.h"
#include <math.h>
#include <string.h>

void rs_master_maximizer_v2_reset(rs_master_maximizer_v2 *state) {
    if (state) {
        memset(state, 0, sizeof(*state));
    }
}

static float apply_biquad(const float coeff[7], float history[4], float input) {
    float output = coeff[0] * input;
    output += coeff[1] * history[0];
    output += coeff[2] * history[1];
    output -= coeff[3] * history[2];
    output -= coeff[4] * history[3];
    volatile float biased = output + 9.999999747378752e-05f;
    output = biased + -9.999999747378752e-05f;
    history[1] = history[0];
    history[0] = input;
    history[3] = history[2];
    history[2] = output;
    return output;
}

float rs_master_maximizer_v2_shape(
    rs_master_maximizer_v2 *state,
    const rs_master_maximizer_v2_params *params,
    unsigned stage,
    unsigned channel,
    float input) {
    if (stage >= 4 || channel >= 2) {
        return input;
    }

    float sample = apply_biquad(params->pre, state->pre[stage][channel],
                                input * params->input_gain);
    sample *= params->correction;
    sample *= params->drive;

    float magnitude = fabsf(sample);
    float poly = ((magnitude * -0.0625f + -0.375f) * magnitude + -0.0625f) * magnitude + 1.5f;
    poly *= magnitude;

    float shaped = fmaxf((2.0f - magnitude) * magnitude * params->shape +
                         (1.0f - params->shape) * poly, 0.0f);
    if (!(magnitude < params->shape_ceiling)) {
        shaped = params->shape_ceiling;
    }
    shaped *= params->shape_gain;
    shaped = sample > 0.0f ? shaped : -shaped;

    float dry = sample * params->shape_gain;
    sample = (shaped - dry) * params->shape_mix + dry;
    return apply_biquad(params->post, state->post[stage][channel], sample) * params->correction;
}

static float compute_reduction_db(float sample, float ceiling) {
    float magnitude = fabsf(sample);
    if (ceiling >= magnitude) {
        return 0.0f;
    }
    return log10f(fmaxf(9.999999960041972e-13f, fminf(ceiling, magnitude))) * 20.0f -
           log10f(fmaxf(9.999999960041972e-13f, magnitude)) * 20.0f;
}

void rs_master_maximizer_v2_process(
    rs_master_maximizer_v2 *state,
    const rs_master_maximizer_v2_params *params,
    float *left,
    float *right,
    size_t frames) {
    if (!state || !params || !left || (params->channels >= 2 && !right) || !params->channels) {
        return;
    }
    unsigned stage_count = params->stages < 4 ? params->stages : 4;
    unsigned channel_count = params->channels >= 2 ? 2u : 1u;

    for (unsigned stage = 0; stage < stage_count; ++stage) {
        for (size_t i = 0; i < frames; ++i) {
            float shaped[2] = {
                rs_master_maximizer_v2_shape(state, params, stage, 0, left[i]),
                0.0f
            };
            if (channel_count >= 2) {
                shaped[1] = rs_master_maximizer_v2_shape(state, params, stage, 1, right[i]);
            }

            float red_left = compute_reduction_db(shaped[0], params->ceiling);
            float red_right = channel_count >= 2
                ? compute_reduction_db(shaped[1], params->ceiling)
                : red_left;
            if (params->release > 0.0f) {
                red_left = red_right = fminf(red_left, red_right);
            }

            for (unsigned ch = 0; ch < channel_count; ++ch) {
                float target_db = ch ? red_right : red_left;
                float previous_db = state->reduction[stage][ch];
                float delta_db = target_db < previous_db
                    ? -0.0f
                    : (previous_db - target_db) * params->release;
                float reduction_db = delta_db + target_db;
                state->reduction[stage][ch] = reduction_db;

                float gain = reduction_db == 0.0f
                    ? 1.0f
                    : expf((reduction_db * 0.05f) * 2.3025851249694824f);
                float limited = shaped[ch] * gain * params->output_gain;

                float *dc_hist = state->dc[stage][ch];
                volatile float dc_biased =
                    (limited - dc_hist[0]) * params->dc_feed +
                    dc_hist[1] * params->dc_feedback +
                    9.999999747378752e-05f;
                float dc_out = dc_biased + -9.999999747378752e-05f;
                dc_hist[0] = limited;
                dc_hist[1] = dc_out;

                float *channel_out = ch ? right : left;
                channel_out[i] = channel_out[i] * (1.0f - params->wet) + dc_out * params->wet;
            }
        }
    }
}

int rs_master_maximizer_v2_plan(
    rs_master_maximizer_v2_params *params,
    float sample_rate,
    float cutoff_hz,
    float tilt_db) {
    if (!params || !isfinite(sample_rate) || sample_rate < 1000.0f ||
        !isfinite(cutoff_hz) || cutoff_hz <= 0.0f ||
        !isfinite(tilt_db) || fabsf(tilt_db) > 100.0f) {
        return 0;
    }

    rs_high_shelf_coeff(sample_rate, cutoff_hz, 0.7070000171661377f, tilt_db, params->pre);

    float norm_freq = fminf(cutoff_hz / sample_rate, 0.49f);
    float angle = norm_freq * 6.2831855f;
    float alpha = (sinf(angle) * 0.5f) / 0.7070000171661377f;
    float cosine = cosf(angle);
    float amp = expf((tilt_db * 0.025f) * 2.3025851f);
    float beta = sqrtf(amp) * alpha;
    beta += beta;

    float amp_minus = -1.0f + amp;
    float amp_plus = 1.0f + amp;
    float cos_plus = cosine * amp_plus;
    float cos_minus = cosine * amp_minus;
    float a1 = (amp_minus + cos_plus) * -2.0f;
    float center = amp_plus + cos_minus;
    float a2 = center - beta;
    float b0 = ((amp_plus - cos_minus) + beta) * amp;
    float b2 = ((amp_plus - cos_minus) - beta) * amp;
    float b1 = (amp_minus - cos_plus) * (amp + amp);
    float inv_a0 = 1.0f / (beta + center);

    params->post[0] = b0 * inv_a0;
    params->post[1] = b1 * inv_a0;
    params->post[2] = b2 * inv_a0;
    params->post[3] = a1 * inv_a0;
    params->post[4] = inv_a0 * a2;
    params->correction = expf(((tilt_db * -0.5f) * 0.05f) * 2.3025851249694824f);
    params->dc_feedback = expf((10.0f / sample_rate) * -6.2831854820251465f);
    params->dc_feed = (params->dc_feedback + 1.0f) * 0.5f;
    return 1;
}
