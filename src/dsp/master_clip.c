#include "master_clip.h"

#include <math.h>
#include <string.h>

static const float threshold_db = (.495f - .5f) * 20.0f;
static const float cubic_linear = 1.54f;
static const float cubic_shape = -.54f;

void rs_master_clip_reset(rs_master_clip *state) {
    if (!state) return;
    rs_dist_oversampling_reset(&state->oversampling);
    state->dry = (rs_dist_delay){0};
    state->amount = 0.0f;
    state->ramp_start = 0.0f;
    state->ramp_end = 0.0f;
    state->ramp_delta = 0.0f;
    state->remaining = 0;
    state->initial = true;
}

void rs_master_clip_prepare(rs_master_clip *state, float rate, unsigned factor) {
    if (!state || !isfinite(rate) || rate <= 0.0f) return;
    rs_dist_oversampling_prepare(&state->oversampling, factor);
    state->slew_limit = (64.0f / (.02f * rate)) * 16384.0f;
    state->slew = 1.0f - expf((state->slew_limit * -3.141592741f) / .2f);
    state->drive = (float)pow(10.0, -(double)threshold_db / 20) * .7253845334f;
    state->output_gain = (float)pow(10.0, (double)threshold_db / 20);
    if (!isfinite(state->target)) state->target = 0.0f;
    rs_master_clip_reset(state);
}

static void begin_batch(rs_master_clip *state, unsigned factor) {
    const float target = state->target < 1e-6f ? .016384f : state->target * 16384.0f;
    state->remaining = RS_DIST_BLOCK;
    if (state->initial) {
        state->amount = target;
    } else {
        const float delta = (target - state->amount) * state->slew;
        if (fabsf(delta) < .016384f)
            state->amount = target;
        else
            state->amount += copysignf(fminf(fabsf(delta), state->slew_limit), delta);
    }
    const float current = state->amount * (1.0f / 16384.0f);
    state->ramp_start = state->initial ? current : state->ramp_end;
    state->ramp_end = current;
    state->ramp_delta = ((current - state->ramp_start) * 4.0f) / (float)(RS_DIST_BLOCK * factor);
    state->initial = false;
}

static float cubic(float sample, float amount, float drive) {
    const float x = fmaxf(-1, fminf(1, (sample * amount) * drive));
    return x * cubic_linear + ((x * x) * x) * cubic_shape;
}

static void shape(const rs_master_clip *state, float *left, float *right, unsigned first, size_t count) {
    const float compensation = state->drive * cubic_linear * state->output_gain;
    for (size_t i = 0; i < count;) {
        const unsigned position = first + (unsigned)i;
        const unsigned group = position / 4 + 1;
        const float amount = state->ramp_start + state->ramp_delta * (float)group;
        const float square = amount * amount;
        const float makeup = ((1.0f - square) + square * compensation) / (amount * compensation)
                           * state->output_gain;
        const size_t group_end = i + 4 - position % 4;
        const size_t end = group_end < count ? group_end : count;
        for (; i < end; ++i) {
            left[i] = cubic(left[i], amount, state->drive) * makeup;
            right[i] = cubic(right[i], amount, state->drive) * makeup;
        }
    }
}

void rs_master_clip_process(rs_master_clip *state, bool enabled, float *left, float *right, size_t frames) {
    if (!state || !left || !right) return;
    const unsigned factor = 1u << state->oversampling.stages;
    while (frames) {
        if (!state->remaining)
            begin_batch(state, factor);
        const size_t count = frames < state->remaining ? frames : state->remaining;
        const unsigned first = (RS_DIST_BLOCK - state->remaining) * factor;
        if (factor > 1) {
            float delayed[2][RS_DIST_BLOCK], up[2][RS_DIST_BLOCK * RS_DIST_MAX_FACTOR];
            memcpy(delayed[0], left, count * sizeof(float));
            memcpy(delayed[1], right, count * sizeof(float));
            rs_dist_delay_process(&state->dry, state->oversampling.latency, delayed[0], delayed[1], count);
            rs_dist_oversampling_up(&state->oversampling, left, right, up, count);
            shape(state, up[0], up[1], first, count * factor);
            rs_dist_oversampling_down(&state->oversampling, up, left, right, count);
            if (!enabled) {
                memcpy(left, delayed[0], count * sizeof(float));
                memcpy(right, delayed[1], count * sizeof(float));
            }
        } else if (enabled) {
            shape(state, left, right, first, count);
        }
        state->remaining -= (unsigned)count;
        if (!state->remaining && factor > 1)
            rs_dist_oversampling_finish_batch(&state->oversampling);
        left += count;
        right += count;
        frames -= count;
    }
}
