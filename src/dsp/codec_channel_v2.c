#include "codec_channel_v2.h"
#include "codec_formant_v2.h"
#include "codec_stft_v2.h"
#include <math.h>
#include <stdlib.h>
#include <string.h>

struct rs_codec_channel_v2 {
    rs_codec_stft_v2 *stft;
    rs_codec_formant_v2 *formant;
    rs_codec_channel_params_v2 params;
    rs_codec_band_v2 bands[256];
    rs_codec_mask_range_v2 ranges[256];
    rs_codec_mask_v2 *masks;
    float *base_phase;
    size_t band_count;
    size_t mask_count;
    unsigned initial_rng;
    float *residual;
    float previous_input;
    float previous_hp;
    float previous_lp;
    float hp_feedback;
    float hp_gain;
    float lp_feedback;
    unsigned delay_cursor;
    unsigned fft_size;
    unsigned kept_bins;
    unsigned freeze_interval;
    unsigned freeze_rng;
    unsigned freeze_seed;
    unsigned freeze_counter;
    int frozen;
    float *freeze_mag;
    float *freeze_phase;
    float *freeze_delta;
    float *last_phase;
    float *reduced_scratch;
};

static void process_spectrum(void *context, float *spectrum, unsigned fft_size) {
    rs_codec_channel_v2 *state = context;
    unsigned half = fft_size / 2;
    int capture_freeze = 0;

    if (state->kept_bins < half) {
        float down_scale = (float)(2 * state->kept_bins) / (float)fft_size;
        for (unsigned k = 0; k <= state->kept_bins; ++k) {
            spectrum[k] *= down_scale;
        }
        for (unsigned k = 1; k <= state->kept_bins; ++k) {
            spectrum[half + k] *= down_scale;
        }
    }

    state->freeze_counter += fft_size / 4;
    if (state->freeze_counter >= state->freeze_interval) {
        state->freeze_counter = 0;
        if (state->params.freeze_enable && state->params.freeze_probability > 0.0f) {
            float exit_prob = fminf(1.0f, 1.0f / (state->params.freeze_length * -15.9f + 16.0f));
            unsigned rng = state->freeze_rng ? state->freeze_rng : 0x6d2b79f5u;
            rng ^= rng << 13;
            rng ^= rng >> 17;
            rng ^= rng << 5;
            state->freeze_rng = rng;
            float unit = (float)rng * 0x1p-32f;

            if (state->frozen) {
                if (unit < exit_prob) {
                    state->frozen = 0;
                }
            } else {
                float enter_prob = state->params.freeze_probability >= 1.0f
                    ? 1.0f
                    : fminf(1.0f,
                            exit_prob * state->params.freeze_probability /
                            (1.0f - state->params.freeze_probability));
                if (unit < enter_prob) {
                    state->frozen = 1;
                    capture_freeze = 1;
                }
            }
        } else {
            state->frozen = 0;
        }
    }

    if (state->frozen && !capture_freeze) {
        for (unsigned k = 0; k < state->kept_bins; ++k) {
            float phase = state->freeze_phase[k] + state->freeze_delta[k];
            phase -= floorf((phase + 3.1415927f) / 6.2831855f) * 6.2831855f;
            state->freeze_phase[k] = phase;
            spectrum[k] = cosf(phase) * state->freeze_mag[k];
            spectrum[k + half] = sinf(phase) * state->freeze_mag[k];
        }
    } else {
        float *reduced = state->reduced_scratch;
        float *formant_spectrum = spectrum;

        if (state->kept_bins < half) {
            /* Envelope FFT spans the retained band, while the audio FFT remains fft_size. */
            memcpy(reduced, spectrum, (state->kept_bins + 1) * sizeof(float));
            float edge_re = spectrum[state->kept_bins];
            float edge_im = spectrum[half + state->kept_bins];
            reduced[state->kept_bins] = sqrtf(edge_re * edge_re + edge_im * edge_im);
            memcpy(reduced + state->kept_bins + 1, spectrum + half + 1,
                   (state->kept_bins - 1) * sizeof(float));
            formant_spectrum = reduced;
        }

        rs_codec_formant_v2_process(
            state->formant, formant_spectrum, state->params.envelope_smoothing,
            state->params.formant_factor, state->params.formant_exponent, NULL);

        if (state->kept_bins < half) {
            memcpy(spectrum, reduced, state->kept_bins * sizeof(float));
            memcpy(spectrum + half + 1, reduced + state->kept_bins + 1,
                   (state->kept_bins - 1) * sizeof(float));
        }

        if (state->params.lossy_enable) {
            rs_codec_lossy_v2_process(
                spectrum, fft_size, state->bands, state->band_count,
                state->ranges, state->masks, state->mask_count,
                state->base_phase, &state->params.lossy);
        }

        for (unsigned k = 0; k < state->kept_bins; ++k) {
            float phase = atan2f(spectrum[k + half], spectrum[k]);
            if (capture_freeze) {
                float expected = (float)k * (6.2831855f / (float)fft_size) * (float)(fft_size / 4);
                float diff = (phase - state->last_phase[k]) - expected;
                diff -= floorf((diff + 3.1415927f) / 6.2831855f) * 6.2831855f;
                state->freeze_mag[k] = sqrtf(
                    spectrum[k + half] * spectrum[k + half] + spectrum[k] * spectrum[k]);
                state->freeze_phase[k] = phase;
                state->freeze_delta[k] = diff + expected;
            }
            state->last_phase[k] = phase;
        }
    }

    if (state->kept_bins < half) {
        float up_scale = (float)fft_size / (float)(2 * state->kept_bins);
        for (unsigned k = 0; k < state->kept_bins; ++k) {
            spectrum[k] *= up_scale;
        }
        for (unsigned k = 1; k < state->kept_bins; ++k) {
            spectrum[half + k] *= up_scale;
        }
        memset(spectrum + state->kept_bins, 0, (half + 1 - state->kept_bins) * sizeof(float));
        memset(spectrum + half + state->kept_bins, 0, (half - state->kept_bins) * sizeof(float));
    }
}

void rs_codec_channel_v2_destroy(rs_codec_channel_v2 *state) {
    if (!state) {
        return;
    }
    rs_codec_stft_v2_destroy(state->stft);
    rs_codec_formant_v2_destroy(state->formant);
    free(state->masks);
    free(state->base_phase);
    free(state->residual);
    free(state->freeze_mag);
    free(state->freeze_phase);
    free(state->freeze_delta);
    free(state->last_phase);
    free(state->reduced_scratch);
    free(state);
}

static rs_codec_channel_v2 *create_channel(unsigned fft_size, unsigned kept_bins,
                                           float sample_rate, unsigned seed) {
    if (fft_size < 64 || fft_size > 8192 || (fft_size & (fft_size - 1)) ||
        !isfinite(sample_rate) || sample_rate <= 0.0f) {
        return NULL;
    }

    rs_codec_channel_v2 *state = calloc(1, sizeof(*state));
    if (!state) {
        return NULL;
    }

    state->fft_size = fft_size;
    state->kept_bins = kept_bins;
    state->freeze_interval = (fft_size / (2 * kept_bins)) * 1024;
    state->freeze_rng = seed;
    state->freeze_seed = seed;

    state->freeze_mag = calloc(fft_size / 2, sizeof(float));
    state->freeze_phase = calloc(fft_size / 2, sizeof(float));
    state->freeze_delta = calloc(fft_size / 2, sizeof(float));
    state->last_phase = calloc(fft_size / 2, sizeof(float));
    state->residual = calloc(fft_size, sizeof(float));
    state->stft = rs_codec_stft_v2_create(fft_size);
    state->formant = rs_codec_formant_v2_create(2 * kept_bins);
    state->base_phase = calloc(fft_size / 2, sizeof(float));
    state->masks = calloc(65536, sizeof(*state->masks));
    state->reduced_scratch = calloc(2 * kept_bins, sizeof(float));

    if (!state->freeze_mag || !state->freeze_phase || !state->freeze_delta ||
        !state->last_phase || !state->residual || !state->stft || !state->formant ||
        !state->base_phase || !state->masks || !state->reduced_scratch ||
        !rs_codec_lossy_v2_tables(sample_rate, fft_size, kept_bins, state->bands, 256,
                                  &state->band_count, state->ranges, state->masks, 65536,
                                  &state->mask_count)) {
        rs_codec_channel_v2_destroy(state);
        return NULL;
    }

    unsigned rng = seed ? seed : 0x6d2b79f5u;
    for (unsigned i = 0; i < kept_bins; ++i) {
        rng ^= rng << 13;
        rng ^= rng >> 17;
        rng ^= rng << 5;
        float unit = (float)rng * 0x1p-32f;
        state->base_phase[i] = (unit + unit - 1.0f) * 3.1415927f;
    }

    state->initial_rng = rng;
    state->params.formant_factor = 1.0f;
    state->params.formant_exponent = 1.0f;
    state->params.lossy.rate = sample_rate;
    state->params.lossy.rng = rng;
    rs_codec_stft_v2_set_processor(state->stft, process_spectrum, state);
    return state;
}

rs_codec_channel_v2 *rs_codec_channel_v2_create(unsigned fft_size, float sample_rate,
                                                unsigned seed) {
    return create_channel(fft_size, fft_size / 2, sample_rate, seed);
}

unsigned rs_codec_v2_fft_size(float sample_rate) {
    if (!isfinite(sample_rate) || sample_rate < 1000.0f || sample_rate > 1536000.0f) {
        return 0;
    }
    long shift = lroundf(log2f(sample_rate / 48000.0f));
    return 1024u << (shift > 0 ? shift : 0);
}

rs_codec_channel_v2 *rs_codec_channel_v2_create_prepared(float sample_rate, unsigned seed) {
    unsigned fft_size = rs_codec_v2_fft_size(sample_rate);
    return fft_size && fft_size <= 8192 ? create_channel(fft_size, 512, sample_rate, seed) : NULL;
}

int rs_codec_channel_v2_prime(rs_codec_channel_v2 *state, unsigned phase, uint32_t timestamp) {
    if (!state || state->fft_size < 256) {
        return 0;
    }
    unsigned batches = state->fft_size / 256;
    unsigned origin = ((state->fft_size - state->fft_size / 4) / 64 + (timestamp >> 6) - 1) % batches;
    unsigned offset = ((phase % batches + batches - origin) % batches) * 64;
    return rs_codec_stft_v2_prime(state->stft, offset);
}

int rs_codec_channel_v2_valid(const rs_codec_channel_v2 *state,
                              const rs_codec_channel_params_v2 *params) {
    if (!state || !params ||
        !isfinite(params->envelope_smoothing) || params->envelope_smoothing < 0.0f ||
        params->envelope_smoothing > 1.0f ||
        !isfinite(params->formant_factor) || params->formant_factor <= 0.0f ||
        !isfinite(params->formant_exponent) || params->formant_exponent <= 0.0f ||
        params->lossy.rate != state->params.lossy.rate) {
        return 0;
    }
    if (!isfinite(params->freeze_probability) || params->freeze_probability < 0.0f ||
        params->freeze_probability > 1.0f ||
        !isfinite(params->freeze_length) || params->freeze_length < 0.0f ||
        params->freeze_length > 1.0f) {
        return 0;
    }
    if (!isfinite(params->soft_max_normalized) || params->soft_max_normalized < 0.0f ||
        params->soft_max_normalized > 0.5f ||
        !isfinite(params->lossy.threshold_db) || !isfinite(params->lossy.tilt_db) ||
        !isfinite(params->lossy.phase_random) || !isfinite(params->lossy.phase_motion) ||
        !isfinite(params->lossy.low_hz) || !isfinite(params->lossy.high_hz) ||
        params->lossy.phase_random < 0.0f || params->lossy.phase_random > 1.0f ||
        params->lossy.phase_motion < 0.0f || params->lossy.phase_motion > 1.0f ||
        params->lossy.quantize_levels < 0) {
        return 0;
    }
    return 1;
}

int rs_codec_channel_v2_set(rs_codec_channel_v2 *state,
                            const rs_codec_channel_params_v2 *params) {
    if (!rs_codec_channel_v2_valid(state, params)) {
        return 0;
    }
    unsigned preserved_rng = state->params.lossy.rng;
    state->params = *params;
    state->params.lossy.rng = preserved_rng;

    if (params->soft_filter) {
        float hp_cut = fminf(params->soft_max_normalized,
                             fmaxf(0.0f, params->lossy.low_hz / params->lossy.rate));
        float lp_cut = fminf(params->soft_max_normalized,
                             fmaxf(0.0f, params->lossy.high_hz / params->lossy.rate));
        state->hp_feedback = expf(hp_cut * -6.2831855f);
        state->lp_feedback = expf(lp_cut * -6.2831855f);
        state->hp_gain = (state->hp_feedback + 1.0f) * 0.5f;
    }
    return 1;
}

void rs_codec_channel_v2_reset(rs_codec_channel_v2 *state) {
    if (!state) {
        return;
    }
    rs_codec_stft_v2_reset(state->stft);
    state->freeze_counter = 0;
    state->frozen = 0;
    memset(state->freeze_mag, 0, state->fft_size / 2 * sizeof(float));
    memset(state->freeze_phase, 0, state->fft_size / 2 * sizeof(float));
    memset(state->freeze_delta, 0, state->fft_size / 2 * sizeof(float));
    memset(state->last_phase, 0, state->fft_size / 2 * sizeof(float));
    state->previous_input = 0.0f;
    state->previous_hp = 0.0f;
    state->previous_lp = 0.0f;
    state->delay_cursor = 0;
    memset(state->residual, 0, state->fft_size * sizeof(float));
}

void rs_codec_channel_v2_process(rs_codec_channel_v2 *state, float *audio, size_t frames) {
    if (!state || !audio) {
        return;
    }
    float hp_fb = state->hp_feedback;
    float lp_fb = state->lp_feedback;
    float hp_gain = state->hp_gain;
    unsigned mask = state->fft_size - 1;

    for (size_t i = 0; i < frames; ++i) {
        float input = isfinite(audio[i]) ? audio[i] : 0.0f;
        float filtered = input;
        if (state->params.soft_filter) {
            filtered = (input - state->previous_input) * hp_gain +
                       state->previous_hp * hp_fb + 1e-4f - 1e-4f;
            state->previous_input = input;
            state->previous_hp = filtered;
            filtered = filtered * (1.0f - lp_fb) +
                       state->previous_lp * lp_fb + 1e-4f - 1e-4f;
            state->previous_lp = filtered;
        }

        float remainder = state->residual[state->delay_cursor];
        state->residual[state->delay_cursor] = input - filtered;
        state->delay_cursor = (state->delay_cursor + 1) & mask;

        rs_codec_stft_v2_process(state->stft, &filtered, 1);
        audio[i] = filtered + remainder;
    }
}

unsigned rs_codec_channel_v2_rng(const rs_codec_channel_v2 *state, int freeze_rng) {
    if (!state) {
        return 0;
    }
    return freeze_rng ? state->freeze_rng : state->params.lossy.rng;
}
