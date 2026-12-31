#include "tape_compand.h"

#include <math.h>

static void set_ratio(rs_tape_compand_gain *gain, float ratio)
{
    const float minimum_db = -40.0f;
    gain->slope = 1.0f + (-1.0f / ratio);
    gain->floor_db = gain->threshold_db + (ratio < 1.0f
        ? (minimum_db - gain->threshold_db) * ratio : minimum_db);
}

bool rs_tape_compand_set(rs_tape_compand *state, float amount, float tilt)
{
    if (!isfinite(amount) || !isfinite(tilt) || amount < 0.0f || amount > 1.0f ||
        tilt < 0.0f || tilt > 1.0f) {
        return false;
    }

    const float ratio = 1.0f + (amount + amount);
    const float reciprocal = 1.0f / ratio;
    const float compression = tilt > 0.5f
        ? (ratio - 1.0f) * ((1.0f - tilt) * 2.0f) + 1.0f : ratio;
    const float expansion = tilt <= 0.5f
        ? (reciprocal - 1.0f) * (tilt + tilt) + 1.0f : reciprocal;

    for (int band = 0; band < 2; ++band) {
        set_ratio(&state->compressor[band], compression);
        set_ratio(&state->expander[band], expansion);
    }
    return true;
}

static rs_tape_compand_gain prepare_gain(float rate, float threshold_db, float attack_seconds)
{
    const float settle = -2.1972246f;
    const float release_seconds = 0.0886f;
    return (rs_tape_compand_gain){
        .threshold_db = threshold_db,
        .attack = expf(settle / (attack_seconds * rate)),
        .release = expf(settle / (release_seconds * rate)),
    };
}

bool rs_tape_compand_reset(rs_tape_compand *state, float rate, float amount, float tilt)
{
    if (!(rate > 0.0f) || !isfinite(rate)) {
        return false;
    }
    rs_tape_compand prepared = {0};
    for (int band = 0; band < 2; ++band) {
        prepared.compressor[band] = prepare_gain(rate, -15.0f, 0.3f);
        prepared.expander[band] = prepare_gain(rate, -10.0f, 0.0016f);
    }
    if (!rs_tape_compand_set(&prepared, amount, tilt)) {
        return false;
    }
    *state = prepared;
    return true;
}

float rs_tape_compand_process(rs_tape_compand_gain *state, float detector)
{
    if (state->slope == 0.0f) {
        return 1.0f;
    }

    const float level = fabsf(detector);
    const float coefficient = state->envelope < level ? state->attack : state->release;
    state->envelope = level + (state->envelope - level) * coefficient;
    const float level_db = log10f(state->envelope + 1e-10f) * 20.0f;
    const float reduction_db = (state->threshold_db - fmaxf(level_db, state->floor_db)) * state->slope;
    return level_db < state->threshold_db && reduction_db != 0.0f
        ? expf(reduction_db * 0.05f * 2.3025851f) : 1.0f;
}

static void apply_gain(float *left, float *right, float gain, float scale, float normalization)
{
    if (fabsf(scale) < 1e-6f || normalization == 0.0f) {
        *left *= gain;
        *right *= gain;
        return;
    }
    *left = tanhf(*left * gain * scale) / normalization;
    *right = tanhf(*right * gain * scale) / normalization;
}

void rs_tape_compress(rs_tape_compand *state, float drive, float *low[2], float *high[2], size_t frames)
{
    if (!state || !low || !high || !low[0] || !low[1] || !high[0] || !high[1] || !isfinite(drive))
        return;
    const float scale = drive * 0.2f;
    const float normalization = tanhf(scale);
    for (size_t i = 0; i < frames; ++i) {
        const float low_mean = fabsf(low[0][i]) * 0.5f + fabsf(low[1][i]) * 0.5f;
        const float high_mean = fabsf(high[0][i]) * 0.5f + fabsf(high[1][i]) * 0.5f;
        const float low_gain = rs_tape_compand_process(&state->compressor[0], low_mean);
        const float high_gain = rs_tape_compand_process(&state->compressor[1], high_mean);
        apply_gain(&low[0][i], &low[1][i], low_gain, scale, normalization);
        apply_gain(&high[0][i], &high[1][i], high_gain, scale, normalization);
    }
}

void rs_tape_expand(rs_tape_compand *state, float drive, float *low[2], float *high[2], size_t frames)
{
    if (!state || !low || !high || !low[0] || !low[1] || !high[0] || !high[1] || !isfinite(drive))
        return;
    const float scale = drive * 0.2f;
    const float normalization = tanhf(scale);
    for (size_t i = 0; i < frames; ++i) {
        const float low_peak = fmaxf(fabsf(low[0][i]), fabsf(low[1][i]));
        const float high_peak = fmaxf(fabsf(high[0][i]), fabsf(high[1][i]));
        const float low_gain = rs_tape_compand_process(&state->expander[0], low_peak);
        const float high_gain = rs_tape_compand_process(&state->expander[1], high_peak);
        apply_gain(&low[0][i], &low[1][i], low_gain, scale, normalization);
        apply_gain(&high[0][i], &high[1][i], high_gain, scale, normalization);
    }
}
