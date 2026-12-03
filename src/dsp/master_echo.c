#include "master_echo.h"

#include "curves.h"
#include "relations.h"
#include <math.h>
#include <stdlib.h>
#include <string.h>

static void clear_grains(rs_master_echo *state) {
    memset(state->grains, 0, sizeof(state->grains));
    state->grain_wait = 0;
    state->grain_seed = 0xc36a2d95u;
    state->grain_mix = 0;
}

void rs_master_echo_reset(rs_master_echo *state) {
    state->head = state->filled = 0;
    clear_grains(state);
    rs_noisegen_reset(&state->drift, 17);
    state->initial = true;
    state->throw_hold = state->throw_release = 0;
    state->throw_send = 1;
    state->throw_return = state->throw_duck = state->throw_mute = 0;
    state->throw_only = state->throwing = state->clear_held = false;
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
    rs_noisegen_set_params(&state->drift, 1, 0, .91f, .405f, true, rate);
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

static float grain_random(rs_master_echo *state) {
    uint32_t x = state->grain_seed;
    x ^= x << 13;
    x ^= x >> 17;
    x ^= x << 5;
    state->grain_seed = x;
    return (float)(x >> 8) * (1.0f / 16777216.0f);
}

static void start_grain(rs_master_echo *state, const rs_master_echo_params *params,
                        unsigned voices, float pitch_ratio, float spread, const float delay[2]) {
    for (unsigned i = 0; i < voices; ++i) {
        rs_echo_grain *grain = &state->grains[i];
        if (grain->age < grain->length)
            continue;
        const float jitter = (grain_random(state) - .5f) * spread;
        const bool invert = grain_random(state) < (params->invert ? .3f : 0);
        const float playback = (params->reverse ? -1 : 1) * (invert ? 1 / pitch_ratio : pitch_ratio);
        const unsigned length = (unsigned)fmaxf(2, spread * (.5f + grain_random(state)));
        const float step = 1 - playback;
        const float min_offset = 1 + fmaxf(0, -step * length);
        const float max_offset = (float)state->capacity - 2 - fmaxf(0, step * length);
        *grain = (rs_echo_grain){.step = step, .length = length};
        for (unsigned c = 0; c < 2; ++c)
            grain->offset[c] = fminf(max_offset, fmaxf(min_offset, delay[c] + jitter - step * length * .5f));
        return;
    }
}

static void read_grains(rs_master_echo *state, const rs_master_echo_params *params,
                        float pitch_ratio, float level, unsigned voices, unsigned interval,
                        const float delay[2], float *left, float *right) {
    if (params->grains > 0 && !state->grain_wait) {
        const float seconds = fmaxf(delay[0], delay[1]) / state->rate;
        const float spread_knob = rs_relation_from_to(seconds, 0, .129f, .09f, .5f, .5f);
        const float spread = (1048576.0f / 48000) * state->rate * (.001f + .099f * spread_knob);
        start_grain(state, params, voices, pitch_ratio, spread, delay);
        state->grain_wait = interval;
    }
    if (state->grain_wait)
        --state->grain_wait;

    float cloud[2] = {0, 0}, weight = 0;
    for (unsigned i = 0; i < RS_ECHO_GRAIN_VOICES; ++i) {
        rs_echo_grain *grain = &state->grains[i];
        if (grain->age >= grain->length)
            continue;
        const float fade = fminf(128, grain->length * .5f);
        const float envelope = fminf(1, fminf(grain->age, grain->length - grain->age) / fade);
        for (unsigned c = 0; c < 2; ++c) {
            cloud[c] += envelope * delayed(state, c, grain->offset[c]);
            grain->offset[c] += grain->step;
        }
        weight += envelope;
        ++grain->age;
    }
    const float gain = level / fmaxf(1, weight);
    *left = *left * (1 - state->grain_mix) + cloud[0] * gain;
    *right = *right * (1 - state->grain_mix) + cloud[1] * gain;
}

static float slew(float current, float target, float seconds, float rate) {
    const float step = 1 / (seconds * rate);
    const float delta = target - current;
    return fabsf(delta) <= step ? target : current + copysignf(step, delta);
}

static void begin_throw(rs_master_echo *state, const rs_master_echo_params *params,
                        rs_dist_v2_tube *loop_distort) {
    const float round_trip = fmaxf(state->delay[0], state->delay[1]) / state->rate;
    if (params->throw_gate && !state->throwing) {
        const bool idle = state->throw_hold <= 0 && state->throw_release <= 0;
        if (idle) {
            state->throw_only = params->amount == 0;
            state->throw_mute = fmaxf(0, round_trip - .015f);
            if (state->throw_only) {
                state->throw_send = 0;
                state->filled = 0;
                clear_grains(state);
                memset(state->cut, 0, sizeof(state->cut));
                memset(state->smooth_peak, 0, sizeof(state->smooth_peak));
                rs_noise_comp_reset(&state->duck);
                rs_master_compressor_prepare(&state->compressor, state->rate);
                rs_dist_v2_tube_reset(loop_distort);
            }
        }
        state->throw_hold = 6;
        state->throw_release = 0;
    }
    if (!params->throw_gate && state->throwing && state->throw_hold <= 0)
        state->throw_release = fmaxf(.3f, fminf(16, 1.6f * round_trip));
    state->throwing = params->throw_gate;
}

void rs_master_echo_process(rs_master_echo *state, const rs_master_echo_params *params,
                            rs_dist_v2_tube *loop_distort, rs_master_compressor_targets compress,
                            double tempo, float *left, float *right, size_t count) {
    if (!count)
        return;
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
    if (params->clear_gate) {
        if (!state->clear_held) {
            rs_master_echo_reset(state);
            rs_dist_v2_tube_reset(loop_distort);
            state->clear_held = true;
        }
        for (size_t i = 0; i < count; ++i) {
            left[i] *= dry_gain;
            right[i] *= dry_gain;
        }
        return;
    }
    state->clear_held = false;
    begin_throw(state, params, loop_distort);
    const float sample_seconds = 1 / rate;
    rs_noise_comp_params duck = rs_noise_comp_defaults();
    duck.enable = params->duck > 0;
    duck.threshold = params->duck;
    rs_noise_comp_set(&state->duck, &duck);
    const float ping = fabsf(params->ping);
    const float steer_left = fmaxf(0, -params->ping);
    const float steer_right = fmaxf(0, params->ping);
    const float pitch_ratio = params->grains > 0 ? exp2f(params->pitch / 12) : 1;
    const unsigned voices = 1 + (unsigned)(9 * params->grains);
    const unsigned interval = (unsigned)fmaxf(1, rate * (.01f + .02f * params->grains));
    const float drift_depth = .005f * rate * params->flux * params->flux;
    for (size_t i = 0; i < count; ++i) {
        state->delay[0] += (target[0] - state->delay[0]) * delay_feed;
        state->delay[1] += (target[1] - state->delay[1]) * delay_feed;
        float tap[2] = {state->delay[0], state->delay[1]};
        if (drift_depth > 0) {
            const float drift = rs_noisegen_get_value(&state->drift) * drift_depth;
            for (unsigned c = 0; c < 2; ++c)
                tap[c] = fminf(8 * rate, fmaxf(1, tap[c] + drift));
        }
        float echo_l = delayed(state, 0, tap[0]);
        float echo_r = delayed(state, 1, tap[1]);
        const bool had_grains = state->grain_mix > 0;
        state->grain_mix = slew(state->grain_mix, params->grains, .02f, rate);
        if (state->grain_mix > 0)
            read_grains(state, params, pitch_ratio, rs_relation_from_to(state->grain_mix, 0, 1, 0, 1, .7f),
                        voices, interval, tap, &echo_l, &echo_r);
        else if (had_grains)
            clear_grains(state);
        const float input_l = left[i], input_r = right[i];
        if (state->throw_hold > 0) {
            state->throw_hold -= sample_seconds;
            if (state->throw_hold <= 0 && !params->throw_gate) {
                const float round_trip = fmaxf(state->delay[0], state->delay[1]) / rate;
                state->throw_release = fmaxf(.3f, fminf(16, 1.6f * round_trip));
            }
        }
        const bool active_throw = params->throw_gate || state->throw_hold > 0 || state->throw_release > 0;
        const bool held_send = params->throw_gate || state->throw_hold > 0;
        const bool throw_returning = state->throw_only && state->throw_return > 0;
        const float send_target = held_send ? 2 : active_throw || throw_returning ? 0 : 1;
        state->throw_send = slew(state->throw_send, send_target,
                                 send_target > state->throw_send ? .002f : .015f, rate);
        state->throw_duck = slew(state->throw_duck, active_throw && !state->throw_only ? .75f : 0,
                                 active_throw ? .02f : .5f, rate);
        state->throw_return = slew(state->throw_return, active_throw && state->throw_only ? 1 : 0,
                                   active_throw ? .03f : 1.5f, rate);
        state->throw_release = fmaxf(0, state->throw_release - sample_seconds);
        const float feedback = active_throw && state->throw_mute <= 0 ?
            fmaxf(.7f, params->feedback) : params->feedback;
        state->throw_mute = fmaxf(0, state->throw_mute - sample_seconds);
        float send[] = {
            (input_l * (1 - steer_right) + input_r * steer_left) * state->throw_send +
                feedback * (echo_l + (echo_r - echo_l) * ping) * (1 - state->throw_duck),
            (input_r * (1 - steer_left) + input_l * steer_right) * state->throw_send +
                feedback * (echo_r + (echo_l - echo_r) * ping) * (1 - state->throw_duck),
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
            const float wide = delayed(state, 1, tap[1] + offset + 1);
            if (state->grain_mix == 0)
                echo_r = wide;
            else
                echo_r += (1 - state->grain_mix) * (wide - delayed(state, 1, tap[1] + 1));
        }
        rs_noise_comp_process(&state->duck, &echo_l, &echo_r, &input_l, &input_r, 1);
        const float level = wet_gain * (active_throw && !state->throw_only ? 1.6f : 1) +
                            .5011872f * state->throw_return;
        left[i] = input_l * dry_gain + echo_l * level;
        right[i] = input_r * dry_gain + echo_r * level;
    }
}
