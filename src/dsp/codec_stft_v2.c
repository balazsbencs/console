#include "codec_stft_v2.h"
#include <math.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

typedef struct {
    float real;
    float imag;
} complex_f32;

struct rs_codec_stft_v2 {
    unsigned fft_size;
    unsigned write_pos;
    unsigned hop_fill;
    unsigned initial_wait;
    uint64_t frame_count;
    float *history;
    float *output_ring;
    float *window;
    float *spectrum;
    complex_f32 *work;
    complex_f32 *twiddle;
    rs_codec_spectrum_v2_fn processor;
    void *context;
};

void rs_codec_stft_v2_destroy(rs_codec_stft_v2 *state) {
    if (!state) {
        return;
    }
    free(state->history);
    free(state->output_ring);
    free(state->window);
    free(state->work);
    free(state->twiddle);
    free(state->spectrum);
    free(state);
}

rs_codec_stft_v2 *rs_codec_stft_v2_create(unsigned fft_size) {
    if (fft_size < 64 || fft_size > 8192 || (fft_size & (fft_size - 1))) {
        return NULL;
    }

    rs_codec_stft_v2 *state = calloc(1, sizeof(*state));
    if (!state) {
        return NULL;
    }
    state->fft_size = fft_size;
    state->history = calloc(fft_size, sizeof(float));
    state->output_ring = calloc(4 * fft_size, sizeof(float));
    state->window = calloc(fft_size, sizeof(float));
    state->work = calloc(fft_size, sizeof(complex_f32));
    state->spectrum = calloc(fft_size, sizeof(float));
    state->twiddle = malloc((fft_size - 1) * sizeof(complex_f32));

    if (!state->history || !state->output_ring || !state->window ||
        !state->work || !state->spectrum || !state->twiddle) {
        rs_codec_stft_v2_destroy(state);
        return NULL;
    }

    for (unsigned i = 0; i < fft_size; ++i) {
        state->window[i] = (float)sqrt(
            0.5 - 0.5 * cos(6.2831853071795864769 * (double)i / (fft_size - 1)));
    }
    for (unsigned len = 2; len <= fft_size; len *= 2) {
        for (unsigned j = 0; j < len / 2; ++j) {
            double angle = 6.2831853071795864769 * (double)j / len;
            state->twiddle[len / 2 - 1 + j] = (complex_f32){
                (float)cos(angle),
                (float)sin(angle)
            };
        }
    }
    return state;
}

void rs_codec_stft_v2_set_processor(
    rs_codec_stft_v2 *state,
    rs_codec_spectrum_v2_fn processor,
    void *context) {
    if (!state) {
        return;
    }
    state->processor = processor;
    state->context = context;
}

void rs_codec_stft_v2_reset(rs_codec_stft_v2 *state) {
    if (!state) {
        return;
    }
    state->write_pos = 0;
    state->hop_fill = 0;
    state->initial_wait = 0;
    state->frame_count = 0;
    memset(state->history, 0, state->fft_size * sizeof(float));
    memset(state->output_ring, 0, 4 * state->fft_size * sizeof(float));
}

int rs_codec_stft_v2_prime(rs_codec_stft_v2 *state, unsigned offset) {
    if (!state || state->frame_count || offset >= state->fft_size / 4) {
        return 0;
    }
    state->initial_wait = offset;
    return 1;
}

static void run_fft(complex_f32 *bins, unsigned fft_size,
                    const complex_f32 *twiddle, int inverse) {
    for (unsigned i = 1, j = 0; i < fft_size; ++i) {
        unsigned bit = fft_size >> 1;
        for (; j & bit; bit >>= 1) {
            j ^= bit;
        }
        j ^= bit;
        if (i < j) {
            complex_f32 temp = bins[i];
            bins[i] = bins[j];
            bins[j] = temp;
        }
    }

    for (unsigned len = 2; len <= fft_size; len *= 2) {
        unsigned half = len / 2;
        for (unsigned start = 0; start < fft_size; start += len) {
            for (unsigned j = 0; j < half; ++j) {
                complex_f32 tw = twiddle[half - 1 + j];
                float tw_re = tw.real;
                float tw_im = inverse ? tw.imag : -tw.imag;
                complex_f32 even = bins[start + j];
                complex_f32 odd = bins[start + j + half];
                float prod_re = odd.real * tw_re - odd.imag * tw_im;
                float prod_im = odd.real * tw_im + odd.imag * tw_re;
                bins[start + j] = (complex_f32){even.real + prod_re, even.imag + prod_im};
                bins[start + j + half] = (complex_f32){even.real - prod_re, even.imag - prod_im};
            }
        }
    }

    if (inverse) {
        for (unsigned i = 0; i < fft_size; ++i) {
            bins[i].real /= fft_size;
            bins[i].imag /= fft_size;
        }
    }
}

void rs_codec_stft_v2_process(rs_codec_stft_v2 *state, float *audio, size_t frames) {
    if (!state || !audio) {
        return;
    }

    unsigned fft_size = state->fft_size;
    unsigned history_mask = fft_size - 1;
    unsigned ring_mask = 4 * fft_size - 1;
    unsigned hop_size = fft_size / 4;

    for (size_t i = 0; i < frames; ++i) {
        float input_sample = audio[i];
        unsigned out_idx = (unsigned)(state->frame_count & ring_mask);
        audio[i] = state->output_ring[out_idx];
        state->output_ring[out_idx] = 0.0f;

        state->history[state->write_pos] = input_sample;
        state->write_pos = (state->write_pos + 1) & history_mask;
        ++state->frame_count;

        if (state->initial_wait) {
            --state->initial_wait;
            continue;
        }

        if (++state->hop_fill == hop_size) {
            state->hop_fill = 0;
            for (unsigned j = 0; j < fft_size; ++j) {
                float windowed = state->history[(state->write_pos + j) & history_mask] *
                                 state->window[j];
                state->work[j] = (complex_f32){windowed, 0.0f};
            }

            run_fft(state->work, fft_size, state->twiddle, 0);

            if (state->processor) {
                unsigned half = fft_size / 2;
                state->spectrum[0] = state->work[0].real;
                state->spectrum[half] = state->work[half].real;
                for (unsigned k = 1; k < half; ++k) {
                    state->spectrum[k] = state->work[k].real;
                    state->spectrum[half + k] = -state->work[k].imag;
                }

                state->processor(state->context, state->spectrum, fft_size);

                state->work[0] = (complex_f32){state->spectrum[0], 0.0f};
                state->work[half] = (complex_f32){state->spectrum[half], 0.0f};
                for (unsigned k = 1; k < half; ++k) {
                    state->work[k] = (complex_f32){state->spectrum[k], -state->spectrum[half + k]};
                    state->work[fft_size - k] = (complex_f32){state->spectrum[k], state->spectrum[half + k]};
                }
            }

            run_fft(state->work, fft_size, state->twiddle, 1);

            for (unsigned j = 0; j < fft_size; ++j) {
                unsigned dst = (unsigned)((state->frame_count + j) & ring_mask);
                state->output_ring[dst] += state->work[j].real * state->window[j] * 0.5f;
            }
        }
    }
}
