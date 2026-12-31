#include "echo_delay_v2.h"
#include <math.h>

void rs_echo_delay_v2_prepare(
    rs_echo_delay_v2 *state,
    float sample_rate,
    float seconds,
    float latency_samples) {
    state->rate = sample_rate;
    state->feedback = expf((-6.2831854820251465f) * (3.0f / sample_rate));
    state->feed = 1.0f - state->feedback;
    float initial = seconds - latency_samples / sample_rate;
    state->pole[0] = initial;
    state->pole[1] = initial;
}

float rs_echo_delay_v2_tick(
    rs_echo_delay_v2 *state,
    float seconds,
    float latency_samples) {
    float target = seconds - latency_samples / state->rate;
    float stage1 = state->pole[0] * state->feedback + target * state->feed + 1e-4f;
    state->pole[0] = stage1 - 1e-4f;
    float stage2 = state->feedback * state->pole[1] + state->pole[0] * state->feed + 1e-4f;
    state->pole[1] = stage2 - 1e-4f;
    return state->pole[1];
}
