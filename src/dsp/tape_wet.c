#include "tape_wet.h"

#include <math.h>

static bool valid_controls(const rs_tape_wet_controls *controls)
{
    return controls && controls->drive >= 0.1f && controls->drive <= 10.0f
        && controls->width >= 0.0f && controls->width <= 1.0f
        && controls->saturation >= 0.0f && controls->saturation <= 1.0f
        && controls->compand_amount >= 0.0f && controls->compand_amount <= 1.0f
        && controls->comp_exp_mix >= 0.0f && controls->comp_exp_mix <= 1.0f
        && controls->tilt >= 0.0f && controls->tilt <= 1.0f
        && controls->bump_frequency >= 20.0f && controls->bump_frequency <= 20000.0f
        && controls->bump_db >= -24.0f && controls->bump_db <= 24.0f;
}

static void set_controls(rs_tape_wet *state, const rs_tape_wet_controls *controls)
{
    state->drive = controls->drive;
    state->high_gain = controls->tilt * 1.5f + 0.5f;
    state->low_gain = 1.0f / state->high_gain;
    rs_tape_compand_set(&state->compand, controls->compand_amount, controls->comp_exp_mix);
    rs_tape_head_set(&state->head, state->rate, controls->bump_frequency, controls->bump_db);
}

bool rs_tape_wet_reset(rs_tape_wet *state, float rate, float cutoff, const rs_tape_wet_controls *controls)
{
    rs_tape_wet prepared = {0};
    if (!valid_controls(controls) || !rs_tape_crossover_prepare(&prepared.crossover, rate, cutoff)) {
        return false;
    }

    prepared.rate = rate;
    prepared.dc_feedback = expf((10.0f / rate) * -6.2831855f);
    prepared.dc_feed = (1.0f + prepared.dc_feedback) * 0.5f;
    rs_tape_compand_reset(&prepared.compand, rate, controls->compand_amount, controls->comp_exp_mix);
    const rs_tape_play_controls play = {controls->drive, controls->width, controls->saturation};
    for (int channel = 0; channel < 2; ++channel) {
        rs_tape_play_reset(&prepared.play[channel], &play, 0.75);
    }
    set_controls(&prepared, controls);
    *state = prepared;
    return true;
}

bool rs_tape_wet_set(rs_tape_wet *state, const rs_tape_wet_controls *controls)
{
    if (!valid_controls(controls)) {
        return false;
    }

    const rs_tape_play_controls play = {controls->drive, controls->width, controls->saturation};
    for (int channel = 0; channel < 2; ++channel) {
        rs_tape_play_set(&state->play[channel], &play);
    }
    set_controls(state, controls);
    return true;
}

void rs_tape_wet_process(rs_tape_wet *state, float *left, float *right, size_t frames)
{
    while (frames) {
        const size_t count = frames > 64 ? 64 : frames;
        float low_band[2][64], high_band[2][64];
        float *low[] = {low_band[0], low_band[1]};
        float *high[] = {high_band[0], high_band[1]};
        float *const channels[] = {left, right};
        for (int channel = 0; channel < 2; ++channel) {
            for (size_t i = 0; i < count; ++i) {
                rs_tape_crossover_split(&state->crossover, &state->bands.split[channel],
                                         channels[channel][i], &low[channel][i], &high[channel][i]);
                low[channel][i] *= state->low_gain;
                high[channel][i] *= state->high_gain;
            }
        }
        rs_tape_compress(&state->compand, state->drive, low, high, count);
        for (int channel = 0; channel < 2; ++channel) {
            for (size_t i = 0; i < count; ++i) {
                const float combined = low[channel][i] + high[channel][i];
                channels[channel][i] = (float)rs_tape_play_process(&state->play[channel], combined);
            }
        }
        rs_tape_head_process(&state->head, left, right, count);
        for (int channel = 0; channel < 2; ++channel) {
            for (size_t i = 0; i < count; ++i) {
                rs_tape_crossover_split(&state->crossover, &state->bands.merge[channel],
                                         channels[channel][i], &low[channel][i], &high[channel][i]);
                low[channel][i] *= state->high_gain;
                high[channel][i] *= state->low_gain;
            }
        }
        rs_tape_expand(&state->compand, state->drive, low, high, count);
        for (int channel = 0; channel < 2; ++channel) {
            for (size_t i = 0; i < count; ++i) {
                const float input = low[channel][i] + high[channel][i];
                const float output = (input - state->dc_input[channel]) * state->dc_feed
                    + state->dc_output[channel] * state->dc_feedback;
                volatile float biased = output + 0.0001f;
                state->dc_input[channel] = input;
                state->dc_output[channel] = biased - 0.0001f;
                channels[channel][i] = state->dc_output[channel];
            }
        }
        left += count;
        right += count;
        frames -= count;
    }
}
