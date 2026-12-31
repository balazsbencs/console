#include "codec_glitch_v2.h"
#include <math.h>
#include <stdlib.h>
#include <string.h>

static float next_unit_random(rs_codec_glitch_decision_v2 *decision) {
    uint32_t rng = decision->rng ? decision->rng : 0x6d2b79f5u;
    rng ^= rng << 13;
    rng ^= rng >> 17;
    rng ^= rng << 5;
    decision->rng = rng;
    return (float)rng * 0x1p-32f;
}

int rs_codec_glitch_decide_v2(
    rs_codec_glitch_decision_v2 *decision,
    float amount,
    float transient,
    float packet_control,
    float variance,
    size_t packet_frames,
    size_t capacity) {
    if (!decision || !capacity || !isfinite(amount) || !isfinite(transient) ||
        !isfinite(packet_control) || !isfinite(variance)) {
        return 0;
    }

    float denom = packet_control * -1.9f + 2.0f;
    float leave_prob = denom > 0.0f ? fminf(1.0f, fmaxf(0.0f, 1.0f / denom)) : 1.0f;
    float draw = next_unit_random(decision);

    if (decision->active) {
        if (draw < leave_prob) {
            decision->active = 0;
        }
    } else {
        float enter_prob = amount >= 1.0f
            ? 1.0f
            : fminf(1.0f, fmaxf(0.0f, (leave_prob * amount) / (1.0f - amount) + transient));
        if (enter_prob > draw) {
            decision->active = 1;
            float spread = next_unit_random(decision);
            float exponent = variance * (spread + spread - 1.0f);
            exponent += exponent;
            float length = exp2f(fminf(30.0f, fmaxf(-30.0f, exponent))) * (float)packet_frames;
            size_t repeat_len = length >= (float)capacity
                ? capacity
                : (size_t)floorf(fmaxf(1.0f, length) + 0.5f);
            if (repeat_len > capacity) {
                repeat_len = capacity;
            }
            if (!repeat_len) {
                repeat_len = 1;
            }
            decision->repeat_length = repeat_len;
        }
    }
    return decision->active;
}

struct rs_codec_glitch_audio_v2 {
    size_t capacity;
    size_t cursor[2];
    size_t fade_remaining[2];
    float fast_env[2];
    float slow_env[2];
    float previous[2];
    float *saved[2];
    float *recording[2];
    int active[2];
    rs_codec_glitch_decision_v2 decision[2];
    rs_codec_glitch_params_v2 params;
};

void rs_codec_glitch_audio_v2_destroy(rs_codec_glitch_audio_v2 *state) {
    if (!state) {
        return;
    }
    for (unsigned ch = 0; ch < 2; ++ch) {
        free(state->saved[ch]);
        free(state->recording[ch]);
    }
    free(state);
}

rs_codec_glitch_audio_v2 *rs_codec_glitch_audio_v2_create(
    size_t capacity, uint32_t left_seed, uint32_t right_seed) {
    if (!capacity || capacity > (1u << 24)) {
        return NULL;
    }
    rs_codec_glitch_audio_v2 *state = calloc(1, sizeof(*state));
    if (!state) {
        return NULL;
    }
    state->capacity = capacity;
    state->decision[0].rng = left_seed;
    state->decision[1].rng = right_seed;

    for (unsigned ch = 0; ch < 2; ++ch) {
        state->saved[ch] = calloc(capacity, sizeof(float));
        state->recording[ch] = calloc(capacity, sizeof(float));
        if (!state->saved[ch] || !state->recording[ch]) {
            rs_codec_glitch_audio_v2_destroy(state);
            return NULL;
        }
    }
    return state;
}

int rs_codec_glitch_audio_v2_set(
    rs_codec_glitch_audio_v2 *state,
    const rs_codec_glitch_params_v2 *params) {
    if (!state || !params || !params->packet_frames ||
        params->packet_frames > state->capacity) {
        return 0;
    }
    size_t max_fade = params->packet_frames < 2 ? 1 : params->packet_frames / 2;
    if (params->crossfade_frames > max_fade ||
        !isfinite(params->amount) || !isfinite(params->mix) ||
        !isfinite(params->packet_control) || !isfinite(params->variance) ||
        !isfinite(params->transient_scale) ||
        !isfinite(params->fast_feed) || !isfinite(params->fast_feedback) ||
        !isfinite(params->slow_feed) || !isfinite(params->slow_feedback)) {
        return 0;
    }
    state->params = *params;
    for (unsigned ch = 0; ch < 2; ++ch) {
        if (state->fade_remaining[ch] > params->crossfade_frames) {
            state->fade_remaining[ch] = params->crossfade_frames;
        }
    }
    return 1;
}

void rs_codec_glitch_audio_v2_reset(rs_codec_glitch_audio_v2 *state) {
    if (!state) {
        return;
    }
    for (unsigned ch = 0; ch < 2; ++ch) {
        state->cursor[ch] = 0;
        state->fade_remaining[ch] = 0;
        state->fast_env[ch] = 0.0f;
        state->slow_env[ch] = 0.0f;
        state->previous[ch] = 0.0f;
        state->active[ch] = 0;
        state->decision[ch].active = 0;
        state->decision[ch].repeat_length = state->params.packet_frames;
        memset(state->saved[ch], 0, state->capacity * sizeof(float));
        memset(state->recording[ch], 0, state->capacity * sizeof(float));
    }
}

void rs_codec_glitch_audio_v2_process(
    rs_codec_glitch_audio_v2 *state,
    float *left,
    float *right,
    size_t frames) {
    if (!state || !left || !right || !state->params.packet_frames) {
        return;
    }

    rs_codec_glitch_params_v2 *params = &state->params;
    if (params->amount <= 0.0f || params->mix <= 0.0f) {
        for (unsigned ch = 0; ch < 2; ++ch) {
            state->active[ch] = 0;
            state->decision[ch].active = 0;
            state->cursor[ch] = 0;
            state->fade_remaining[ch] = 0;
        }
        return;
    }

    for (unsigned ch = 0; ch < 2; ++ch) {
        float *audio = ch ? right : left;
        for (size_t i = 0; i < frames; ++i) {
            float input = isfinite(audio[i]) ? audio[i] : 0.0f;
            float abs_input = fabsf(input);
            state->fast_env[ch] = state->fast_env[ch] * params->fast_feedback +
                                  params->fast_feed * abs_input + 1e-4f - 1e-4f;
            state->slow_env[ch] = state->slow_env[ch] * params->slow_feedback +
                                  abs_input * params->slow_feed + 1e-4f - 1e-4f;

            if (!state->cursor[ch]) {
                float transient = fmaxf(0.0f, state->fast_env[ch] - state->slow_env[ch]) *
                                  params->transient_scale;
                int next_active = rs_codec_glitch_decide_v2(
                    &state->decision[ch], params->amount, transient,
                    params->packet_control, params->variance,
                    params->packet_frames, state->capacity);
                if (next_active != state->active[ch]) {
                    state->fade_remaining[ch] = params->crossfade_frames;
                }
                state->active[ch] = next_active;
            }

            size_t segment_len = params->packet_frames;
            float sample = input;
            if (state->active[ch]) {
                sample = state->saved[ch][state->cursor[ch] % params->packet_frames];
                segment_len = state->decision[ch].repeat_length;
            }

            if (state->fade_remaining[ch] && params->crossfade_frames > 0) {
                float blend = 1.0f - (float)state->fade_remaining[ch] /
                                     (float)params->crossfade_frames;
                sample = (sample - state->previous[ch]) * blend + state->previous[ch];
                --state->fade_remaining[ch];
            } else {
                state->fade_remaining[ch] = 0;
            }

            if (!state->active[ch]) {
                state->recording[ch][state->cursor[ch]] = input;
            }
            audio[i] = (sample - input) * params->mix + input;
            state->previous[ch] = sample;

            if (++state->cursor[ch] >= segment_len) {
                if (!state->active[ch]) {
                    float *swap = state->saved[ch];
                    state->saved[ch] = state->recording[ch];
                    state->recording[ch] = swap;
                    for (size_t k = 0; k < params->crossfade_frames; ++k) {
                        size_t tail = params->packet_frames - params->crossfade_frames + k;
                        float old = state->saved[ch][tail];
                        float ratio = (float)(k + 1) / (float)params->crossfade_frames;
                        state->saved[ch][tail] = (state->saved[ch][k] - old) * ratio + old;
                    }
                }
                state->cursor[ch] = 0;
            }
        }
    }
}

int rs_codec_glitch_prepare_v2(
    rs_codec_glitch_params_v2 *params,
    float sample_rate,
    float packet_ms,
    size_t capacity) {
    if (!params || !isfinite(sample_rate) || sample_rate <= 0.0f ||
        !isfinite(packet_ms) || packet_ms < 0.0f || !capacity) {
        return 0;
    }

    float raw_frames = floorf((packet_ms * 0.001f) * sample_rate + 0.5f);
    size_t packet_frames = raw_frames >= (float)capacity
        ? capacity
        : (raw_frames < 1.0f ? 1 : (size_t)raw_frames);

    float raw_fade = floorf(sample_rate * 0.003f + 0.5f);
    size_t max_fade = packet_frames < 2 ? 1 : packet_frames / 2;
    size_t fade_frames = raw_fade >= (float)max_fade
        ? max_fade
        : (raw_fade < 1.0f ? 1 : (size_t)raw_fade);

    params->packet_frames = packet_frames;
    params->crossfade_frames = fade_frames;
    params->fast_feedback = expf(fminf(0.49f, 300.0f / sample_rate) * -6.2831855f);
    params->fast_feed = 1.0f - params->fast_feedback;
    params->slow_feedback = expf(fminf(0.49f, 15.0f / sample_rate) * -6.2831855f);
    params->slow_feed = 1.0f - params->slow_feedback;
    return 1;
}

uint32_t rs_codec_glitch_seed_v2(int seed) {
    uint32_t s = ((uint32_t)seed + 1u) * 0x9e3779b9u;
    return s ? s : 0x9e3779b9u;
}
