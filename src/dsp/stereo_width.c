#include "stereo_width.h"

#include <math.h>

enum { width_batch = 64 };

void rs_stereo_width_reset(rs_stereo_width *state) {
    if (!state) return;
    state->mid = state->side = state->previous_width = .5f;
    state->width = 0.0f;
    state->remaining = 0;
    state->initial = true;
}

void rs_stereo_width_prepare(rs_stereo_width *state, float sample_rate) {
    if (!state || !isfinite(sample_rate) || sample_rate <= 0.0f) return;
    state->slew_limit = (sample_rate * .00005f) * .015625f * 16384.0f;
    state->slew = 1.0f - expf((state->slew_limit * -3.141592741f) / .001f);
    rs_stereo_width_reset(state);
}

static void begin_batch(rs_stereo_width *state) {
    const float target = state->target * 16384.0f;
    if (state->initial) {
        state->width = target;
    } else {
        const float delta = (target - state->width) * state->slew;
        if (fabsf(delta) < .016384f)
            state->width = target;
        else
            state->width += copysignf(fminf(fabsf(delta), state->slew_limit), delta);
    }
    state->initial = false;

    const float width = state->width * (1.0f / 16384.0f);
    state->transparent = width == .5f && state->previous_width == .5f;
    state->remaining = width_batch;
    if (!state->transparent) {
        float mid = .5f, side = width;
        if (width >= .5f) {
            const float db = ((width - .5f) * 2.0f) * 6.0f;
            mid = (float)pow(10.0, (double)(-6.0f - db) / 20.0);
            side = (float)pow(10.0, (double)(-6.0f + db) / 20.0);
        }
        state->mid_step = (state->mid - mid) * (1.0f / width_batch);
        state->side_step = (state->side - side) * (1.0f / width_batch);
        state->mid = mid;
        state->side = side;
        state->previous_width = width;
    }
}

void rs_stereo_width_process(rs_stereo_width *state, float *left, float *right, size_t frames) {
    if (!state || !left || !right) return;
    for (size_t i = 0; i < frames; ++i) {
        if (!state->remaining)
            begin_batch(state);
        --state->remaining;
        if (!state->transparent) {
            const float mid_gain = state->mid + state->mid_step * (float)state->remaining;
            const float side_gain = state->side + state->side_step * (float)state->remaining;
            const float mid = (left[i] + right[i]) * mid_gain;
            const float side = (right[i] - left[i]) * side_gain;
            left[i] = mid - side;
            right[i] = mid + side;
        }
    }
}
