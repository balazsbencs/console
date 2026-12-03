#include "master_echo.h"

#include "curves.h"
#include <math.h>
#include <stdlib.h>
#include <string.h>

void rs_master_echo_reset(rs_master_echo *state) {
    state->head = state->filled = 0;
    state->initial = true;
    memset(state->cut, 0, sizeof(state->cut));
    memset(state->smooth_peak, 0, sizeof(state->smooth_peak));
    rs_noise_comp_reset(&state->duck);
    rs_master_compressor_prepare(&state->compressor, state->rate);
}

bool rs_master_echo_prepare(rs_master_echo *state, float rate) {
    const size_t capacity = (size_t)ceilf(8.02f * rate) + 2;
    float *line = realloc(state->line, 2 * capacity * sizeof(float));
    if (!line)
        return false;
    state->line = line;
    state->capacity = capacity;
    state->rate = rate;
    rs_noise_comp_prepare(&state->duck, rate);
    rs_master_echo_reset(state);
    return true;
}

static float delayed(const rs_master_echo *state, unsigned channel, float delay) {
    const size_t whole = (size_t)delay;
    const float fraction = delay - (float)whole;
    const size_t index = (state->head + state->capacity - whole) % state->capacity;
    const float *line = state->line + channel * state->capacity;
    const float a = whole <= state->filled ? line[index] : 0;
    const float b = whole < state->filled ? line[index ? index - 1 : state->capacity - 1] : 0;
    return a + (b - a) * fraction;
}

void rs_master_echo_process(rs_master_echo *state, const rs_master_echo_params *params,
                            rs_dist_v2_tube *loop_distort, rs_master_compressor_targets compress,
                            double tempo, float *left, float *right, size_t count) {
    if (!params->enabled) {
        if (!state->initial) {
            rs_master_echo_reset(state);
            rs_dist_v2_tube_reset(loop_distort);
        }
        return;
    }
    const float rate = state->rate;
    const float beat_seconds = (float)(60 / (tempo > 0 ? tempo : 120));
    const float scale_l = params->sync ? beat_seconds : 1;
    const float scale_r = (params->link ? params->sync : params->sync_r) ? beat_seconds : 1;
    const float compensation = (float)rs_dist_v2_tube_latency(loop_distort);
    const float left_time = params->time_l;
    const float right_time = params->link ? left_time : params->time_r;
    const float target[] = {
        fminf(8 * rate, fmaxf(1, (left_time * scale_l + params->scrub) * rate - compensation)),
        fminf(8 * rate, fmaxf(1, (right_time * scale_r + params->scrub) * rate - compensation)),
    };
    if (state->initial) {
        memcpy(state->delay, target, sizeof(target));
        state->initial = false;
    }
    const float delay_feed = 1 - expf(-1 / (.02f * rate));
    const float low_feed = 1 - expf(-6.2831855f * fminf(.49f, params->low / rate));
    const float high_feed = 1 - expf(-6.2831855f * fminf(.49f, params->high / rate));
    const float attack = 1 - expf(-1 / (.02f * rate));
    const float release = 1 - expf(-1 / (.08f * rate));
    const float dry_gain = !params->solo && params->amount < 1 ?
        powf(10, retro_scale_fit3(1 - params->amount, -120, 0, -3) * .05f) : 0;
    const float wet_gain = params->amount > 0 ?
        powf(10, retro_scale_fit3(params->amount, -120, 0, -3) * .05f) : 0;
    rs_noise_comp_params duck = rs_noise_comp_defaults();
    duck.enable = params->duck > 0;
    duck.threshold = params->duck;
    rs_noise_comp_set(&state->duck, &duck);
    const float ping = fabsf(params->ping);
    const float steer_left = fmaxf(0, -params->ping);
    const float steer_right = fmaxf(0, params->ping);
    for (size_t i = 0; i < count; ++i) {
        state->delay[0] += (target[0] - state->delay[0]) * delay_feed;
        state->delay[1] += (target[1] - state->delay[1]) * delay_feed;
        float echo_l = delayed(state, 0, state->delay[0]);
        float echo_r = delayed(state, 1, state->delay[1]);
        const float input_l = left[i], input_r = right[i];
        float send[] = {
            input_l * (1 - steer_right) + input_r * steer_left +
                params->feedback * (echo_l + (echo_r - echo_l) * ping),
            input_r * (1 - steer_left) + input_l * steer_right +
                params->feedback * (echo_r + (echo_l - echo_r) * ping),
        };
        rs_master_compressor_process(&state->compressor, compress, send, send + 1, 1);
        rs_dist_v2_tube_process(loop_distort, send, send + 1, 1);
        for (unsigned c = 0; c < 2; ++c) {
            float x = send[c];
            if (params->low > 20) {
                state->cut[c][0] += (x - state->cut[c][0]) * low_feed;
                x -= state->cut[c][0];
            }
            if (params->high < 20000) {
                state->cut[c][1] += (x - state->cut[c][1]) * high_feed;
                x = state->cut[c][1];
            }
            if (params->smooth > 0) {
                const float amplitude = fabsf(x);
                const float d = amplitude - state->smooth_peak[c];
                state->smooth_peak[c] += d * (d > 0 ? attack : release);
                const float softened = fminf(1, state->smooth_peak[c] / fmaxf(amplitude, 1e-9f));
                x *= 1 + params->smooth * (softened - 1);
            }
            state->line[c * state->capacity + state->head] = fminf(8, fmaxf(-8, x));
        }
        state->head = (state->head + 1) % state->capacity;
        if (state->filled < state->capacity - 1)
            ++state->filled;
        if (params->width < 1) {
            const float mid = (echo_l + echo_r) * .5f;
            echo_l = mid + (echo_l - mid) * params->width;
            echo_r = mid + (echo_r - mid) * params->width;
        } else if (params->width > 1) {
            const float offset = .01f * rate * (params->width - 1);
            echo_r = delayed(state, 1, state->delay[1] + offset + 1);
        }
        rs_noise_comp_process(&state->duck, &echo_l, &echo_r, &input_l, &input_r, 1);
        left[i] = input_l * dry_gain + echo_l * wet_gain;
        right[i] = input_r * dry_gain + echo_r * wet_gain;
    }
}
