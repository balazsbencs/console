#include "varispeed.h"

#include <float.h>
#include <math.h>
#include <stdlib.h>

enum { batch_frames = 64 };

bool rs_varispeed_prepare(rs_varispeed *state, float sample_rate) {
    if (!state || !isfinite(sample_rate) || sample_rate < 1000.0f || sample_rate > 1536000.0f)
        return false;
    const float max_delay = sample_rate * 8;
    size_t capacity = 1;
    while (capacity < (size_t)max_delay + 4)
        capacity *= 2;
    float *history = realloc(state->history, 2 * capacity * sizeof(float));
    if (!history)
        return false;
    state->history = history;
    state->capacity = capacity;
    state->sample_rate = sample_rate;
    state->max_delay = max_delay;
    rs_varispeed_reset(state);
    return true;
}

void rs_varispeed_reset(rs_varispeed *state) {
    if (!state)
        return;
    state->head = 0;
    state->available = 0;
    state->delay = 0;
    state->rate = state->target_rate = 1;
    state->rate_step = 0;
    state->play_gain = 1;
    state->fade = state->fade_step = 0;
    state->last_grid = -DBL_MAX;
    state->remaining = 0;
    state->initial = state->initial_mix = true;
    state->fading = state->playing = false;
    state->beat = state->tempo = state->tempo_inc = 0;
}

static float tap(const rs_varispeed *state, const float *history, size_t offset) {
    return offset < state->available ? history[(state->head - offset) & (state->capacity - 1)] : 0;
}

static float delayed_sample(const rs_varispeed *state, const float *history) {
    const size_t offset = (size_t)state->delay;
    const float fraction = state->delay - (float)offset;
    const float a = tap(state, history, offset), b = tap(state, history, offset + 1);
    if (!offset)
        return (b - a) * fraction + a;
    const float before = tap(state, history, offset - 1), after = tap(state, history, offset + 2);
    const float quadratic = ((2 * before + a * -5) + b * 4) - after;
    const float cubic = ((after + b * -3) + a * 3) - before;
    return (((cubic * fraction + quadratic) * fraction + (b - before)) * (fraction * .5f)) + a;
}

static void start_fade(rs_varispeed *state, double grid_beats) {
    if (state->fading || state->delay <= 0)
        return;

    const float fade_frames = fmaxf(1, .002f * state->sample_rate);
    if (state->playing && state->tempo > 0 && grid_beats > 0.0 && isfinite(grid_beats)) {
        double grid = (floor(state->beat / grid_beats) + 1) * grid_beats;
        if (fabs(grid - state->last_grid) < .5 * grid_beats)
            grid += grid_beats;
        const double until = (grid - state->beat) * (60.0 * state->sample_rate / state->tempo);
        /* Tolerate accumulated beat-clock error at the window boundaries while
         * retaining the fractional distance for the fade increment. */
        if (until >= .5 * fade_frames - 1e-7 && until <= fade_frames + 1e-7 &&
            state->target_rate < 1 &&
            state->rate == state->target_rate && state->rate >= .01f) {
            state->fade_step = 1 / fmaxf(1, (float)until);
            state->last_grid = grid;
            state->fading = true;
            return;
        }
    }
    if (state->target_rate == 1 && (state->rate == 1 || state->delay >= state->max_delay)) {
        state->fade_step = 1 / fade_frames;
        state->fading = true;
    }
}

void rs_varispeed_process(rs_varispeed *state, unsigned octave, float magnitude, float mix,
                          double resync_beats, float *left, float *right, size_t count) {
    if (!state || !state->history || !state->capacity || !(state->sample_rate > 0.0f) ||
        !left || !right)
        return;
    const float mag = isfinite(magnitude) ? fminf(1.0f, fmaxf(0.0f, magnitude)) : 0.0f;
    const unsigned clamped_octave = octave < 16u ? octave : 16u;
    const size_t mask = state->capacity - 1;
    for (size_t i = 0; i < count; ++i) {
        if (!state->remaining) {
            const unsigned steps = (unsigned)((float)(clamped_octave + 1u) * mag);
            const float target = ldexpf(1, -(int)(steps < clamped_octave ? steps : clamped_octave));
            if (state->initial) {
                state->rate = state->target_rate = target;
                state->initial = false;
            }
            if (target != state->target_rate) {
                state->target_rate = target;
                state->rate_step = fabsf(target - state->rate) / (.4f * state->sample_rate);
            }
            state->target_mix = mix;
            state->remaining = batch_frames;
        }
        --state->remaining;
        if (state->target_rate < 1 || state->delay > 0 || state->fading) {
            if (state->initial_mix) {
                state->mix = state->target_mix;
                state->initial_mix = false;
            }
            start_fade(state, resync_beats);
            const float change = state->target_rate - state->rate;
            state->rate += fminf(state->rate_step, fmaxf(-state->rate_step, change));
            state->delay = fminf(state->max_delay, (state->delay + 1) - state->rate);
            const float tail_frames = .05f * state->sample_rate;
            const float end_gain = fminf(1, (state->max_delay - state->delay) / tail_frames);
            const float gain_step = 1 / tail_frames;
            const float gain_target = state->rate >= .01f ? 1 : 0;
            state->play_gain += fminf(gain_step, fmaxf(-gain_step, gain_target - state->play_gain));
            const float mix_step = 1 / (.02f * state->sample_rate);
            const float mix_delta = state->target_mix - state->mix;
            state->mix += fminf(mix_step, fmaxf(-mix_step, mix_delta));
            float dry_gain = 0, wet_gain = 1;
            if (state->fading) {
                state->fade = fminf(1, state->fade + state->fade_step);
                const float angle = state->fade * 1.5707962513f;
                dry_gain = sinf(angle);
                wet_gain = cosf(angle);
            }
            state->head = (state->head + 1) & mask;
            if (state->available < state->capacity)
                ++state->available;
            float *channels[] = {left, right};
            for (unsigned c = 0; c < 2; ++c) {
                float *history = state->history + c * state->capacity;
                const float dry = channels[c][i];
                history[state->head] = dry;
                const float wet = end_gain * state->play_gain * delayed_sample(state, history);
                const float shifted = dry_gain * dry + wet_gain * wet;
                channels[c][i] = (shifted - dry) * state->mix + dry;
            }
            if (state->fading && state->fade >= 1) {
                state->fading = false;
                state->fade = state->delay = 0;
                if (state->target_rate == 1)
                    state->rate = state->play_gain = 1;
            }
        } else {
            state->available = 0;
        }
        if (state->playing) {
            state->beat += state->tempo / (60.0 * state->sample_rate);
            state->tempo += state->tempo_inc;
        }
    }
}
