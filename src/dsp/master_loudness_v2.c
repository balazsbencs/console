#include "master_loudness_v2.h"
#include "noise_biquad.h"
#include "noise_follow_filter.h"
#include "noise_tone_coeff.h"
#include <math.h>
#include <stddef.h>
#include <string.h>

_Static_assert(offsetof(rs_master_loudness_v2, energy) == 0x148, "Native meter layout");

void rs_master_loudness_v2_reset(rs_master_loudness_v2 *state) {
    if (!state) {
        return;
    }
    memset(state->history, 0, sizeof(state->history));
    state->energy = 1e-25f;
    state->peak = 0.0f;
}

int rs_master_loudness_v2_prepare(
    rs_master_loudness_v2 *state,
    float sample_rate,
    int channels,
    float integration_seconds,
    float shelf_db) {
    if (!state || !isfinite(sample_rate) || sample_rate < 1000.0f || sample_rate > 1536000.0f ||
        channels < 0 || channels > 8 ||
        !isfinite(integration_seconds) || integration_seconds < 0.0f ||
        !isfinite(shelf_db)) {
        return 0;
    }

    *state = (rs_master_loudness_v2){
        .rate = sample_rate,
        .channels = channels
    };
    rs_high_pass_coeff(sample_rate, 50.0f, 0.7071067690849304f, state->coefficient[0]);
    rs_high_shelf_coeff(sample_rate, 1500.0f, 0.7071067690849304f, shelf_db, state->coefficient[1]);
    state->integration_frames = fmaxf(integration_seconds * sample_rate, 1.0f);
    state->feedback = expf(-1.0f / state->integration_frames);
    rs_master_loudness_v2_reset(state);
    return 1;
}

void rs_master_loudness_v2_process(
    rs_master_loudness_v2 *state,
    const float *const *channels,
    size_t frames,
    float gain) {
    if (!state) {
        return;
    }

    for (size_t i = 0; i < frames; ++i) {
        float frame_energy = 0.0f;
        for (int ch = 0; ch < state->channels; ++ch) {
            float sample = channels ? channels[ch][i] * gain : 0.0f;
            sample = rs_noise_biquad_sample(state->coefficient[0], state->history[0][ch], sample);
            sample = rs_noise_biquad_sample(state->coefficient[1], state->history[1][ch], sample);
            frame_energy += sample * sample;
        }
        state->energy = state->feedback * state->energy + frame_energy;
        state->peak = fmaxf(state->energy, state->peak);
    }

    if (!isfinite(state->energy)) {
        rs_master_loudness_v2_reset(state);
    }
}

void rs_master_loudness_v2_drain(rs_master_loudness_v2 *state, size_t frames) {
    if (!state) {
        return;
    }
    rs_master_loudness_v2_process(state, NULL, frames, 0.0f);
    if (state->energy < 1e-30f) {
        state->energy = 0.0f;
    }
}

float rs_master_loudness_v2_read(const rs_master_loudness_v2 *state, int read_peak) {
    if (!state) {
        return -300.0f;
    }
    float raw_energy = read_peak ? state->peak : state->energy;
    float mean_square = (raw_energy + raw_energy) /
                        ((float)state->channels * state->integration_frames);
    float log_energy = log10f(fmaxf(1e-30f, mean_square));
    return fmaxf(log_energy * 10.0f + -0.6909999847412109f, -300.0f);
}

float rs_master_loudness_v2_block(
    rs_master_loudness_v2 *state,
    float *const *channels,
    float *activity,
    float integration_seconds) {
    if (!state || !activity || !isfinite(integration_seconds) || integration_seconds < 0.0f) {
        return -70.0f;
    }
    if (state->channels > 0) {
        if (!channels) {
            return -70.0f;
        }
        for (int ch = 0; ch < state->channels; ++ch) {
            if (!channels[ch]) {
                return -70.0f;
            }
        }
    }

    float target_frames = fmaxf(integration_seconds * state->rate, 1.0f);
    if (target_frames != state->integration_frames) {
        state->integration_frames = target_frames;
        state->feedback = expf(-1.0f / target_frames);
    }

    if (*activity == 0.0f) {
        if (rs_master_loudness_v2_read(state, 0) > -70.0f) {
            for (int ch = 0; ch < state->channels; ++ch) {
                memset(channels[ch], 0, 64 * sizeof(float));
            }
            *activity = 1.0f;
            rs_master_loudness_v2_drain(state, 64);
        }
    } else {
        rs_master_loudness_v2_process(state, (const float *const *)channels, 64, *activity);
    }

    return fmaxf(-70.0f, rs_master_loudness_v2_read(state, 0));
}
