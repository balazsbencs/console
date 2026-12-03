#include "master_dynamics.h"

#include "curves.h"
#include "relations.h"
#include "noise_biquad.h"
#include "noise_follow_filter.h"
#include "noise_tone_coeff.h"
#include <string.h>
#include <math.h>

rs_master_compressor_targets rs_master_compressor_map(float amount) {
    return (rs_master_compressor_targets){
        .wet = rs_relation_from_to(amount, 0, .01f, 0, 1, .5f),
        .ratio = 1 / (1 + amount) - 1,
        .makeup = retro_scale_fit3(amount, 0, 24, 16),
        .ceiling = powf(10, retro_scale_fit3(1 - amount, -5, 0, -4) * .05f),
        .limiter_mix = rs_relation_from_to(amount, 0, 1, 0, 1, .9f),
    };
}

void rs_master_compressor_prepare(rs_master_compressor *state, float rate) {
    *state = (rs_master_compressor){
        .limiter = 1,
        .attack = 1 - expf(-1 / (.005f * rate)),
        .release = 1 - expf(-1 / (.1f * rate)),
        .limiter_release = 1 - expf(-1 / (.002f * rate)),
    };
}

void rs_master_compressor_process(rs_master_compressor *state, rs_master_compressor_targets targets,
                                  float *left, float *right, size_t count) {
    if (targets.wet == 0) {
        state->envelope = 0;
        state->limiter = 1;
        return;
    }
    for (size_t i = 0; i < count; ++i) {
        const float peak = fmaxf(fabsf(left[i]), fabsf(right[i]));
        const float delta = peak - state->envelope;
        state->envelope += delta * (delta > 0 ? state->attack : state->release);
        const float above = 20 * log10f(fmaxf(1e-9f, state->envelope)) + 60;
        const float knee = fminf(30, fmaxf(0, above + 15));
        const float reduction = above >= 15 ? above : knee * knee / 60;
        const float gain = powf(10, (reduction * targets.ratio + targets.makeup) * .05f);
        const float target_limit = fminf(1, targets.ceiling / fmaxf(1e-9f, peak * gain));
        state->limiter = fminf(target_limit, state->limiter + (1 - state->limiter) * state->limiter_release);
        const float limited = 1 + targets.limiter_mix * (state->limiter - 1);
        const float mixed = 1 + targets.wet * (gain * limited - 1);
        left[i] *= mixed;
        right[i] *= mixed;
    }
}

void rs_loudness_prepare(rs_loudness_match *state, float rate) {
    *state = (rs_loudness_match){
        .rate = rate, .gated = true,
        .energy_feed = 1 - expf(-1 / (3 * rate)),
        .presence_release = expf(-1 / (.5f * rate)),
    };
    rs_high_pass_coeff(rate, 50, .70710677f, state->weight[0]);
    rs_high_shelf_coeff(rate, 1500, .70710677f, 4, state->weight[1]);
}

static double weighted_energy(rs_loudness_match *state, unsigned stream, float left, float right) {
    float samples[] = {left, right};
    double energy = 0;
    for (unsigned c = 0; c < 2; ++c) {
        float filtered = rs_noise_biquad_sample(state->weight[0], state->history[stream][c][0], samples[c]);
        filtered = rs_noise_biquad_sample(state->weight[1], state->history[stream][c][1], filtered);
        energy += (double)filtered * filtered;
    }
    return energy * .5;
}

void rs_loudness_process(rs_loudness_match *state, float in_l, float in_r, float out_l, float out_r) {
    state->presence = fmaxf((fabsf(in_l) + fabsf(in_r)) * .5f, state->presence * state->presence_release);
    const bool gated = state->presence < (state->gated ? .04466836f : .03162278f);
    if (state->holdoff)
        --state->holdoff;
    if (gated) {
        if (state->quiet < (size_t)state->rate)
            ++state->quiet;
        state->gated = true;
        return;
    }
    if (state->quiet >= (size_t)state->rate) {
        state->measured = 0;
        state->input_energy = state->output_energy = 0;
        memset(state->history, 0, sizeof(state->history));
        state->ready = false;
    }
    state->quiet = 0;
    state->gated = false;
    const double input = weighted_energy(state, 0, in_l, in_r);
    const double output = weighted_energy(state, 1, out_l, out_r);
    state->input_energy += state->energy_feed * (input - state->input_energy);
    state->output_energy += state->energy_feed * (output - state->output_energy);
    if (state->measured < 256)
        ++state->measured;
    if (!state->holdoff && state->measured == 256)
        state->ready = true;
}

bool rs_loudness_target(const rs_loudness_match *state, float magnitude, float output_db, float *new_db) {
    if (!state->ready)
        return false;
    const float weight = fmaxf(.1f, magnitude);
    const float diff = (float)(10 * log10((state->output_energy + 1e-20) /
                                         (state->input_energy + 1e-20)));
    const float corrected = diff + (state->gated ? (output_db - state->output_db) * magnitude : 0);
    *new_db = fminf(18, fmaxf(-18, output_db - fminf(12, fmaxf(-12, corrected)) / weight));
    return true;
}
