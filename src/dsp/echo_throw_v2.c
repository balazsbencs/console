#include "echo_throw_v2.h"

static float max_f32(float a, float b) {
    return a >= b ? a : b;
}

void rs_echo_throw_v2_tick(
    rs_echo_throw_v2 *state,
    const rs_echo_throw_controls_v2 *controls,
    float round_trip_sec,
    int gate) {
    int rising_edge = 0;
    state->entered = 0;

    if (!gate) {
        state->gate = 0;
        if (state->stage == 1 && state->hold <= 0.0f) {
            state->stage = 2;
            float release_sec = round_trip_sec * controls->release_scale;
            state->release = release_sec < 0.3f
                ? 0.3f
                : (release_sec <= 16.0f ? release_sec : 16.0f);
        }
    } else {
        rising_edge = !state->gate;
        if (rising_edge) {
            if (state->stage == 0) {
                state->entered = 1;
                state->mute = max_f32(round_trip_sec + -0.015f, 0.0f);
            }
            state->stage = 1;
            state->hold = controls->hold_seconds;
        }
        state->gate = 1;
    }

    if (state->stage == 2 && state->release <= 0.0f) {
        state->stage = 0;
    }

    state->hold = max_f32(state->hold - state->dt, 0.0f);
    state->release = max_f32(state->release - state->dt, 0.0f);
    state->mute = state->stage ? max_f32(state->mute - state->dt, 0.0f) : 0.0f;

    int was_active = state->active;
    int is_active = (rising_edge || was_active) && controls->throw_only;
    state->active = (uint8_t)is_active;
    state->rising = (uint8_t)(!was_active && is_active);

    if (state->rising) {
        state->send = 0.0f;
        state->send_target = 0.0f;
        state->send_step = 0.0f;
    }

    float base_send = is_active ? 0.0f : controls->base_send;
    if (state->stage == 0) {
        state->send_target = base_send;
        state->send_step = 1.0f / ((state->send < base_send ? 0.15f : 0.015f) * state->rate);
    } else if (state->stage == 1) {
        state->send_target = max_f32(controls->throw_send, base_send);
        state->send_step = 1.0f / ((state->send < state->send_target ? 0.002f : 0.015f) * state->rate);
    } else if (state->stage == 2) {
        state->send_target = 0.0f;
        state->send_step = 1.0f / ((state->send < 0.0f ? 0.002f : 0.015f) * state->rate);
    }

    float ret_target = state->stage ? (controls->throw_only ? 1.0f : controls->return_gain) : 1.0f;
    state->ret_target = ret_target;
    state->ret_step = 1.0f / (state->rate * (state->ret < ret_target ? 0.02f : 0.5f));

    if (!is_active) {
        state->duck = 0.0f;
        state->duck_target = 0.0f;
        state->duck_step = 0.0f;
        return;
    }

    state->duck_target = state->stage ? 1.0f : 0.0f;
    float duck_release = controls->duck_release > 0.0f ? controls->duck_release : state->dt;
    float duck_time = state->duck < state->duck_target ? 0.03f : duck_release;
    state->duck_step = 1.0f / (duck_time * (1.0f / state->dt));

    float next_duck = state->duck < state->duck_target
        ? state->duck + state->duck_step
        : state->duck - state->duck_step;
    if (state->duck < state->duck_target) {
        if (next_duck >= state->duck_target) {
            next_duck = state->duck_target;
        }
    } else if (next_duck <= state->duck_target) {
        next_duck = state->duck_target;
    }

    state->duck = next_duck;
    state->active = next_duck > 0.0f;
}

void rs_echo_throw_v2_prepare(rs_echo_throw_v2 *state, float sample_rate) {
    if (!state || !(sample_rate > 0.0f)) {
        return;
    }
    *state = (rs_echo_throw_v2){
        .rate = sample_rate,
        .dt = 64.0f / sample_rate,
        .send = 1.0f,
        .send_target = 1.0f,
        .ret = 1.0f,
        .ret_target = 1.0f
    };
}

void rs_echo_throw_v2_control(
    rs_echo_throw_v2 *state,
    float round_trip_sec,
    int gate,
    int *previous_gate,
    int throw_only,
    float throw_gain,
    float repeats_scale,
    float return_level,
    float duck_release) {
    rs_echo_throw_controls_v2 controls = {
        .base_send = 1.0f,
        .throw_send = throw_gain,
        .return_gain = return_level,
        .release_scale = repeats_scale,
        .hold_seconds = 0.08f,
        .throw_only = (uint8_t)throw_only,
        .duck_release = duck_release
    };
    int filtered_gate = gate && *previous_gate;
    *previous_gate = !!gate;
    rs_echo_throw_v2_tick(state, &controls, round_trip_sec, filtered_gate);
}

static float step_toward(float current, float target, float step) {
    if (target > current) {
        current = current + step;
        return target > current ? current : target;
    }
    current = current - step;
    return current > target ? current : target;
}

void rs_echo_throw_v2_audio_tick(rs_echo_throw_v2 *state) {
    state->send = step_toward(state->send, state->send_target, state->send_step);
    state->ret = step_toward(state->ret, state->ret_target, state->ret_step);
}
