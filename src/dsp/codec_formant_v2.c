#include "codec_formant_v2.h"
#include <math.h>
#include <stdlib.h>
#include <string.h>

typedef struct {
    float real;
    float imag;
} complex_f32;

struct rs_codec_formant_v2 {
    unsigned fft_size;
    complex_f32 *work;
    complex_f32 *twiddle;
    float *envelope;
};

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
}

void rs_codec_formant_v2_destroy(rs_codec_formant_v2 *state) {
    if (!state) {
        return;
    }
    free(state->work);
    free(state->twiddle);
    free(state->envelope);
    free(state);
}

rs_codec_formant_v2 *rs_codec_formant_v2_create(unsigned fft_size) {
    if (fft_size < 64 || fft_size > 8192 || (fft_size & (fft_size - 1))) {
        return NULL;
    }

    rs_codec_formant_v2 *state = calloc(1, sizeof(*state));
    if (!state) {
        return NULL;
    }
    state->fft_size = fft_size;
    state->work = calloc(fft_size, sizeof(complex_f32));
    state->envelope = calloc(fft_size, sizeof(float));
    state->twiddle = malloc((fft_size - 1) * sizeof(complex_f32));

    if (!state->work || !state->envelope || !state->twiddle) {
        rs_codec_formant_v2_destroy(state);
        return NULL;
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

int rs_codec_formant_v2_process(
    rs_codec_formant_v2 *state,
    float *spectrum,
    float smoothing,
    float factor,
    float exponent,
    float *out_envelope) {
    if (!state || !spectrum ||
        !isfinite(smoothing) || smoothing < 0.0f || smoothing > 1.0f ||
        !isfinite(factor) || factor <= 0.0f ||
        !isfinite(exponent) || exponent <= 0.0f) {
        return 0;
    }

    unsigned fft_size = state->fft_size;
    unsigned half = fft_size / 2;
    complex_f32 *work = state->work;

    work[0] = (complex_f32){log10f(fabsf(spectrum[0]) + 1e-5f) * 20.0f, 0.0f};
    work[half] = (complex_f32){log10f(fabsf(spectrum[half]) + 1e-5f) * 20.0f, 0.0f};
    for (unsigned k = 1; k < half; ++k) {
        float re = spectrum[k];
        float im = spectrum[k + half];
        float log_mag = log10f(sqrtf(im * im + re * re) + 1e-5f) * 20.0f;
        work[k] = (complex_f32){log_mag, 0.0f};
        work[fft_size - k] = work[k];
    }

    run_fft(work, fft_size, state->twiddle, 1);

    unsigned cepstrum_cutoff = (unsigned)((float)half * (1.0f - smoothing));
    float inv_size = 1.0f / (float)fft_size;
    work[0] = (complex_f32){work[0].real * inv_size, 0.0f};
    for (unsigned k = 1; k < fft_size; ++k) {
        float lifted = k < cepstrum_cutoff
            ? work[k].real * (inv_size + inv_size)
            : (k == cepstrum_cutoff ? work[k].real * inv_size : 0.0f);
        work[k] = (complex_f32){lifted, 0.0f};
    }

    run_fft(work, fft_size, state->twiddle, 0);

    for (unsigned k = 0; k < fft_size; ++k) {
        state->envelope[k] = work[k].real;
    }
    if (out_envelope) {
        memcpy(out_envelope, state->envelope, half * sizeof(float));
    }

    for (unsigned k = 0; k < half - 1; ++k) {
        float position = powf((float)k / factor, 1.0f / exponent);
        if (position > (float)(half - 2)) {
            position = (float)(half - 2);
        }
        unsigned idx = (unsigned)position;
        float mapped = (state->envelope[idx + 1] - state->envelope[idx]) *
                       (position - (float)idx) + state->envelope[idx];
        float gain = expf(((mapped - state->envelope[k]) * 0.05f) * 2.3025851f);
        if (gain > 5.0f) {
            gain = 5.0f;
        }
        spectrum[k] *= gain;
        spectrum[k + half] *= gain;
    }
    return 1;
}
