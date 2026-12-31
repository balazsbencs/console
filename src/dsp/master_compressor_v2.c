#include "master_compressor_v2.h"
#include <math.h>

static float adapt_coeff(float base_coeff, float mod_coeff, float delta,
                         float range, float amount) {
    if (base_coeff != mod_coeff && amount > 0.0f) {
        float weight = fabsf(delta) / (amount * range + 9.999999960041972e-13f);
        weight = fminf(1.0f, weight);
        if (weight < 0.0f) {
            weight = 0.0f;
        }
        return (base_coeff - mod_coeff) * weight + mod_coeff;
    }
    return base_coeff;
}

float rs_master_compressor_v2_envelope_tick(
    rs_master_compressor_v2_envelope *envelope,
    const rs_master_compressor_v2_envelope_plan *plan,
    float input,
    int decreasing_attack) {
    float *history = envelope->value;
    const float *coeff = plan->coefficient;
    float previous = history[1];
    float peak_mix = coeff[10];
    float output = 0.0f;

    if (peak_mix < 1.0f) {
        int is_attack = decreasing_attack ? (previous > input) : (input > previous);
        float base = is_attack ? coeff[0] : coeff[2];
        float mod = is_attack ? coeff[1] : coeff[3];
        float smooth = adapt_coeff(base, mod, input - previous, coeff[8], coeff[9]);
        float next = (previous - input) * smooth + input;
        output += (1.0f - peak_mix) * next;
    }

    if (peak_mix > 0.0f) {
        float hold_smooth = adapt_coeff(coeff[6], coeff[7], input - previous, coeff[8], coeff[9]);
        float peak = (history[5] - input) * hold_smooth + input;
        float bounded = decreasing_attack ? fminf(peak, input) : fmaxf(peak, input);
        float release_smooth = adapt_coeff(coeff[4], coeff[5], input - previous, coeff[8], coeff[9]);
        float next = (previous - bounded) * release_smooth + bounded;
        output += peak_mix * next;
        history[5] = peak;
    }

    float result = output;
    if (coeff[13] != 0.0f) {
        float delta = output - previous;
        float correction = ((history[21] - delta) * coeff[14] + delta) * coeff[13];
        correction = fminf(coeff[12], correction);
        if (correction < coeff[11]) {
            correction = coeff[11];
        }
        result = correction + output;
        history[21] = correction;
    }

    history[1] = output;
    return result;
}

static float linear_to_db(float value) {
    return log10f(fmaxf(value, 0.0f) + 1.000000013351432e-10f) * 20.0f;
}

static float db_to_linear(float db) {
    return db == 0.0f ? 1.0f : expf((db * 0.05f) * 2.3025851249694824f);
}

static float transfer_curve_db(float input_db, const rs_master_compressor_v2_params *params) {
    float delta = input_db - params->threshold_db;
    float reduction = 0.0f;
    float slope = 1.0f / params->ratio - 1.0f;

    if (params->knee_db > fabsf(delta) + fabsf(delta)) {
        float offset = delta + params->knee_db * 0.5f;
        reduction = ((slope * offset) * offset) / (params->knee_db + params->knee_db);
    } else if (params->threshold_db < input_db) {
        reduction = delta * slope;
    }

    if (params->shape != 0.5f && reduction != 0.0f) {
        reduction = copysignf(powf(reduction * reduction, params->shape), reduction);
    }
    return reduction;
}

void rs_master_compressor_v2_gain64(
    rs_master_compressor_v2 *state,
    const rs_master_compressor_v2_params *params,
    float levels[64]) {
    if (!state || !params || !levels) {
        return;
    }
    if (!(params->ratio > 0.0f) || params->ratio == 1.0f) {
        for (unsigned i = 0; i < 64; ++i) {
            levels[i] = 1.0f;
        }
        state->reduction_db = linear_to_db(1.0f);
        return;
    }

    for (unsigned i = 0; i < 64; ++i) {
        float amplitude = fabsf(levels[i]);
        float pre_gain = 1.0f;
        float post_gain = 1.0f;

        if (params->pre_post_mix < 1.0f) {
            float level_db;
            if (params->linear_log_mix == 0.0f) {
                level_db = linear_to_db(rs_master_compressor_v2_envelope_tick(
                    &state->envelope[0], &params->envelope[0], amplitude, 0));
            } else if (params->linear_log_mix == 1.0f) {
                level_db = rs_master_compressor_v2_envelope_tick(
                    &state->envelope[1], &params->envelope[1], linear_to_db(amplitude), 0);
            } else {
                float linear_db = linear_to_db(rs_master_compressor_v2_envelope_tick(
                    &state->envelope[0], &params->envelope[0], amplitude, 0));
                float log_db = rs_master_compressor_v2_envelope_tick(
                    &state->envelope[1], &params->envelope[1], linear_to_db(amplitude), 0);
                level_db = (log_db - linear_db) * params->linear_log_mix + linear_db;
            }
            pre_gain = db_to_linear(transfer_curve_db(level_db, params));
        }

        if (params->pre_post_mix > 0.0f) {
            float reduction_db = transfer_curve_db(linear_to_db(amplitude), params);
            if (params->linear_log_mix == 0.0f) {
                post_gain = rs_master_compressor_v2_envelope_tick(
                    &state->envelope[2], &params->envelope[2], db_to_linear(reduction_db), 1);
            } else if (params->linear_log_mix == 1.0f) {
                post_gain = db_to_linear(rs_master_compressor_v2_envelope_tick(
                    &state->envelope[3], &params->envelope[3], reduction_db, 1));
            } else {
                float linear_gain = rs_master_compressor_v2_envelope_tick(
                    &state->envelope[2], &params->envelope[2], db_to_linear(reduction_db), 1);
                float log_gain = db_to_linear(rs_master_compressor_v2_envelope_tick(
                    &state->envelope[3], &params->envelope[3], reduction_db, 1));
                post_gain = (log_gain - linear_gain) * params->linear_log_mix + linear_gain;
            }
        }

        levels[i] = (post_gain - pre_gain) * params->pre_post_mix + pre_gain;
    }

    state->reduction_db = linear_to_db(levels[63]);
}

static void prepare_coeff_pair(float out_pair[2], float time_sec, float sample_rate,
                               float octave_mod) {
    out_pair[0] = 0.0f;
    out_pair[1] = 0.0f;
    if (time_sec > 0.0f) {
        float clamped_mod = fminf(32.0f, fmaxf(-32.0f, octave_mod));
        float factor = expf(clamped_mod * 0.6931471824645996f);
        float frames = time_sec * sample_rate;
        out_pair[0] = expf(-2.1972246170043945f / frames);
        out_pair[1] = expf(-2.1972246170043945f / (factor * frames));
    }
}

int rs_master_compressor_v2_envelope_prepare(
    rs_master_compressor_v2_envelope *envelope,
    rs_master_compressor_v2_envelope_plan *plan,
    float sample_rate,
    float attack_sec,
    float release_sec,
    float attack_mod,
    float release_mod) {
    if (!envelope || !plan || !isfinite(sample_rate) || sample_rate < 1000.0f ||
        !isfinite(attack_sec) || attack_sec < 0.0f ||
        !isfinite(release_sec) || release_sec < 0.0f ||
        !isfinite(attack_mod) || !isfinite(release_mod)) {
        return 0;
    }

    float total_time = attack_sec + release_sec;
    float peak_attack = total_time > 0.0f ? (attack_sec / total_time) * release_sec : 0.0f;
    float peak_release = total_time > 0.0f ? (release_sec / total_time) * release_sec : 0.0f;

    prepare_coeff_pair(&plan->coefficient[0], attack_sec, sample_rate, attack_mod);
    prepare_coeff_pair(&plan->coefficient[2], release_sec, sample_rate, release_mod);
    prepare_coeff_pair(&plan->coefficient[4], peak_attack, sample_rate, attack_mod);
    prepare_coeff_pair(&plan->coefficient[6], peak_release, sample_rate, release_mod);

    envelope->value[1] = envelope->value[0];
    envelope->value[5] = envelope->value[0];
    envelope->value[21] = 0.0f;
    return 1;
}

static float quantize_denormal(float sample) {
    volatile float biased = sample + 9.999999747378752e-05f;
    return biased + -9.999999747378752e-05f;
}

float rs_master_compressor_v2_detect(
    rs_master_compressor_v2_detector *detector,
    const rs_master_compressor_v2_detector_plan *plan,
    float left,
    float right) {
    float input[2] = {left, right};
    float detected[2];

    for (unsigned ch = 0; ch < 2; ++ch) {
        float low = quantize_denormal(
            detector->low[ch] * plan->low_feedback[ch] + input[ch] * plan->low_feed[ch]);
        float high = quantize_denormal(
            detector->high[ch] * plan->high_feedback[ch] +
            (low - detector->previous[ch]) * plan->high_feed[ch]);
        detector->low[ch] = low;
        detector->previous[ch] = low;
        detector->high[ch] = high;
        detected[ch] = plan->saturation != 0.0f
            ? fabsf(atanf(plan->saturation * high) / plan->saturation)
            : fabsf(high);
    }

    return (detected[1] + detected[0]) * 0.5f;
}
