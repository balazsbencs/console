#include "dist_oversampling.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>

typedef struct {
    unsigned even_count, count;
    float alpha[7];
} halfband;

/* Constructor 0xc539d0, with even-branch coefficients followed by the odd branch. */
static const halfband up[] = {
    {4, 7, {0x1.769ae0p-5f, 0x1.547b2cp-2f, 0x1.538f38p-1f, 0x1.de225ap-1f,
            0x1.583e48p-3f, 0x1.024bf4p-1f, 0x1.9b892ap-1f}},
    {3, 5, {0x1.bc4230p-5f, 0x1.985e3cp-2f, 0x1.b9d05ep-1f, 0x1.98fc18p-3f, 0x1.3e0068p-1f}},
};
static const halfband down[] = {
    {3, 6, {0x1.bc2664p-5f, 0x1.88480cp-2f, 0x1.7f585ap-1f,
            0x1.930ad0p-3f, 0x1.257222p-1f, 0x1.d41e4ep-1f}},
    {2, 4, {0x1.21db7ap-4f, 0x1.06bde6p-1f, 0x1.080aa4p-2f, 0x1.a2776cp-1f}},
};

unsigned rs_dist_oversampling_factor(float rate)
{
    if (!(rate >= 1000 && rate <= 1536000))
        return 1;
    const int hz = (int)rate;
    const int error_2x = abs(2 * hz - 192000);
    const int error_4x = abs(4 * hz - 192000);
    if (error_4x < 20000 && error_4x < error_2x)
        return 4;
    return error_2x < 20000 ? 2 : 1;
}

void rs_dist_oversampling_prepare(rs_dist_oversampling *state, unsigned factor)
{
    *state = (rs_dist_oversampling){0};
    if (factor < 2)
        return;
    state->stages = factor == 4 ? 2 : 1;
    float delay = 6.274641990661621f * 0.5f;
    if (state->stages == 2)
        delay += 5.181406021118164f * 0.25f;
    state->correction = 1.0f - (delay - floorf(delay));
    if (state->correction < 0.618f)
        state->correction += 1.0f;
    state->latency = (unsigned)(delay + state->correction);
    /* A correction above one sample uses the same Thiran section at D > 1. */
    const float fraction = state->correction;
    state->alpha = (1.0f - fraction) / (1.0f + fraction);
}

void rs_dist_oversampling_reset(rs_dist_oversampling *state)
{
    rs_dist_oversampling_prepare(state, 1u << state->stages);
}

static float allpass(float input, const float *alpha, float *history, unsigned count)
{
    for (unsigned i = 0; i < count; ++i) {
        const float output = alpha[i] * input + history[i];
        history[i] = input - alpha[i] * output;
        input = output;
    }
    return input;
}

static void clear_small_states(float history[2][7])
{
    for (unsigned c = 0; c < 2; ++c)
        for (unsigned i = 0; i < 7; ++i)
            if (fabsf(history[c][i]) <= 1e-8f)
                history[c][i] = 0.0f;
}

void rs_dist_oversampling_finish_batch(rs_dist_oversampling *state)
{
    for (unsigned i = 0; i < state->stages; ++i) {
        clear_small_states(state->stage[i].up);
        clear_small_states(state->stage[i].down);
    }
}

static void interpolate(const halfband *filter, float *history,
                        const float *input, float *output, size_t count)
{
    const unsigned split = filter->even_count;
    for (size_t i = 0; i < count; ++i) {
        output[i * 2] = allpass(input[i], filter->alpha, history, split);
        output[i * 2 + 1] = allpass(input[i], filter->alpha + split, history + split, filter->count - split);
    }
}

static void decimate(const halfband *filter, float *history, float *odd,
                     const float *input, float *output, size_t count)
{
    const unsigned split = filter->even_count;
    for (size_t i = 0; i < count; ++i) {
        const float even = allpass(input[i * 2], filter->alpha, history, split);
        output[i] = (*odd + even) * 0.5f;
        *odd = allpass(input[i * 2 + 1], filter->alpha + split, history + split, filter->count - split);
    }
}

void rs_dist_oversampling_up(rs_dist_oversampling *state, const float *left, const float *right,
                             float output[2][RS_DIST_BLOCK * RS_DIST_MAX_FACTOR], size_t count)
{
    if (!state || state->stages < 1 || state->stages > 2 ||
        !left || !right || !output || count > RS_DIST_BLOCK) {
        return;
    }
    const float *const input[] = {left, right};
    for (unsigned c = 0; c < 2; ++c) {
        if (state->stages == 2) {
            float intermediate[RS_DIST_BLOCK * 2];
            interpolate(&up[0], state->stage[0].up[c], input[c], intermediate, count);
            interpolate(&up[1], state->stage[1].up[c], intermediate, output[c], count * 2);
        } else {
            interpolate(&up[0], state->stage[0].up[c], input[c], output[c], count);
        }
    }
}

void rs_dist_oversampling_down(rs_dist_oversampling *state,
                               float input[2][RS_DIST_BLOCK * RS_DIST_MAX_FACTOR],
                               float *left, float *right, size_t count)
{
    if (!state || state->stages < 1 || state->stages > 2 ||
        !input || !left || !right || count > RS_DIST_BLOCK) {
        return;
    }
    float *const output[] = {left, right};
    for (unsigned c = 0; c < 2; ++c) {
        if (state->stages == 2) {
            float intermediate[RS_DIST_BLOCK * 2];
            decimate(&down[1], state->stage[1].down[c], &state->stage[1].odd[c], input[c], intermediate, count * 2);
            decimate(&down[0], state->stage[0].down[c], &state->stage[0].odd[c], intermediate, output[c], count);
        } else {
            decimate(&down[0], state->stage[0].down[c], &state->stage[0].odd[c], input[c], output[c], count);
        }
        /* The two factory factors both use a single Thiran section with no separate integer delay. */
        for (size_t i = 0; i < count; ++i) {
            const float sample = output[c][i];
            const float corrected = state->previous_input[c] + state->alpha * (sample - state->previous_output[c]);
            state->previous_input[c] = sample;
            state->previous_output[c] = corrected;
            output[c][i] = corrected;
        }
    }
}

void rs_dist_delay_process(rs_dist_delay *state, unsigned latency, float *left, float *right, size_t count)
{
    if (!state || !left || !right || !latency || latency > 2 * RS_DIST_MAX_LATENCY)
        return;
    if (state->cursor >= latency)
        state->cursor = 0;
    for (size_t i = 0; i < count; ++i) {
        unsigned index = state->cursor;
        const float in_left = left[i], in_right = right[i];
        left[i] = state->samples[0][index];
        right[i] = state->samples[1][index];
        state->samples[0][index] = in_left;
        state->samples[1][index] = in_right;
        state->cursor = index + 1 >= latency ? 0 : index + 1;
    }
}
