#include "full_convolution.h"
#include <math.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

typedef struct { float re, im; } complex_value;
typedef struct {
    size_t block, fft, parts, fill, write, valid, offset;
    float *input;
    complex_value *filters, *history, *work, *twiddle;
    unsigned *reverse;
} tier;
enum { HEAD = 64, OUTPUT_RING = 16384, TIERS = 3 };
struct rs_full_convolution {
    size_t length, head_position;
    uint64_t frame;
    float head[2][HEAD], history[2][HEAD], output[2][OUTPUT_RING];
    tier tail[TIERS];
};
static void release_tier(tier *t) {
    free(t->input); free(t->filters); free(t->history);
    free(t->work); free(t->twiddle); free(t->reverse);
    memset(t, 0, sizeof(*t));
}
void rs_full_convolution_destroy(rs_full_convolution *s) {
    if (!s) return;
    for (unsigned i = 0; i < TIERS; ++i) release_tier(&s->tail[i]);
    free(s);
}
static void fft(tier *t, complex_value *data, int inverse) {
    const size_t n = t->fft;
    for (size_t i = 0; i < n; ++i) if (t->reverse[i] > i) {
        complex_value old = data[i]; data[i] = data[t->reverse[i]]; data[t->reverse[i]] = old;
    }
    for (size_t length = 2; length <= n; length *= 2) {
        const size_t half = length / 2, step = n / length;
        for (size_t at = 0; at < n; at += length) for (size_t j = 0; j < half; ++j) {
            complex_value w = t->twiddle[j * step], a = data[at + j], b = data[at + j + half];
            if (inverse) w.im = -w.im;
            const float re = b.re * w.re - b.im * w.im;
            const float im = b.re * w.im + b.im * w.re;
            data[at + j] = (complex_value){a.re + re, a.im + im};
            data[at + j + half] = (complex_value){a.re - re, a.im - im};
        }
    }
    if (inverse) for (size_t i = 0; i < n; ++i) {
        data[i].re /= (float)n; data[i].im /= (float)n;
    }
}
static int create_tier(tier *t, const float *left, const float *right,
                       size_t frames, size_t offset, size_t block, size_t limit) {
    if (frames <= offset) return 1;
    size_t length = frames - offset;
    if (length > limit) length = limit;
    t->block = block; t->fft = 2 * block; t->offset = offset;
    t->parts = (length + block - 1) / block;
    if (t->parts > SIZE_MAX / (2 * t->fft * sizeof(complex_value))) return 0;
    size_t spectral_count = 2 * t->parts * t->fft;
    t->input = calloc(2 * block, sizeof(float));
    t->filters = calloc(spectral_count, sizeof(complex_value));
    t->history = calloc(spectral_count, sizeof(complex_value));
    t->work = calloc(t->fft, sizeof(complex_value));
    t->twiddle = calloc(t->fft / 2, sizeof(complex_value));
    t->reverse = calloc(t->fft, sizeof(unsigned));
    if (!t->input || !t->filters || !t->history || !t->work || !t->twiddle || !t->reverse) return 0;
    unsigned bits = 0;
    for (size_t n = t->fft; n > 1; n /= 2) ++bits;
    for (size_t i = 0; i < t->fft; ++i) {
        unsigned value = (unsigned)i, reversed = 0;
        for (unsigned bit = 0; bit < bits; ++bit) { reversed = reversed * 2 + (value & 1); value >>= 1; }
        t->reverse[i] = reversed;
    }
    for (size_t i = 0; i < t->fft / 2; ++i) {
        double angle = -6.2831853071795864769 * (double)i / (double)t->fft;
        t->twiddle[i] = (complex_value){(float)cos(angle), (float)sin(angle)};
    }
    const float *ir[] = {left, right};
    for (unsigned c = 0; c < 2; ++c) for (size_t p = 0; p < t->parts; ++p) {
        complex_value *spectrum = t->filters + (c * t->parts + p) * t->fft;
        for (size_t j = 0; j < block; ++j) {
            size_t index = p * block + j;
            if (index < length) spectrum[j].re = ir[c][offset + index];
        }
        fft(t, spectrum, 0);
    }
    return 1;
}
rs_full_convolution *rs_full_convolution_create(const float *left, const float *right, size_t frames) {
    if (!left || !right || !frames || frames > (1u << 24)) return NULL;
    for (size_t i = 0; i < frames; ++i) if (!isfinite(left[i]) || !isfinite(right[i])) return NULL;
    rs_full_convolution *s = calloc(1, sizeof(*s)); if (!s) return NULL;
    s->length = frames;
    for (size_t i = 0; i < frames && i < HEAD; ++i) { s->head[0][i] = left[i]; s->head[1][i] = right[i]; }
    if (!create_tier(&s->tail[0], left, right, frames, 64, 64, 960) ||
        !create_tier(&s->tail[1], left, right, frames, 1024, 512, 7168) ||
        !create_tier(&s->tail[2], left, right, frames, 8192, 4096, frames)) {
        rs_full_convolution_destroy(s); return NULL;
    }
    return s;
}
void rs_full_convolution_reset(rs_full_convolution *s) {
    if (!s) return;
    s->head_position = 0; s->frame = 0;
    memset(s->history, 0, sizeof(s->history)); memset(s->output, 0, sizeof(s->output));
    for (unsigned i = 0; i < TIERS; ++i) {
        tier *t = &s->tail[i]; t->fill = t->write = t->valid = 0;
        if (t->parts) {
            memset(t->history, 0, 2 * t->parts * t->fft * sizeof(complex_value));
            memset(t->input, 0, 2 * t->block * sizeof(float));
        }
    }
}
static void run_tier(rs_full_convolution *s, tier *t) {
    size_t available = t->valid < t->parts ? t->valid + 1 : t->parts;
    for (unsigned c = 0; c < 2; ++c) {
        memset(t->work, 0, t->fft * sizeof(complex_value));
        for (size_t j = 0; j < t->block; ++j) t->work[j].re = t->input[c * t->block + j];
        fft(t, t->work, 0);
        memcpy(t->history + (c * t->parts + t->write) * t->fft, t->work, t->fft * sizeof(complex_value));
        memset(t->work, 0, t->fft * sizeof(complex_value));
        for (size_t p = 0; p < available; ++p) {
            size_t back = (t->write + t->parts - p) % t->parts;
            const complex_value *x = t->history + (c * t->parts + back) * t->fft;
            const complex_value *h = t->filters + (c * t->parts + p) * t->fft;
            for (size_t j = 0; j < t->fft; ++j) {
                t->work[j].re += x[j].re * h[j].re - x[j].im * h[j].im;
                t->work[j].im += x[j].re * h[j].im + x[j].im * h[j].re;
            }
        }
        fft(t, t->work, 1);
        uint64_t start = s->frame + 1 - t->block + t->offset;
        for (size_t j = 0; j < t->fft - 1; ++j)
            s->output[c][(start + j) & (OUTPUT_RING - 1)] += t->work[j].re;
    }
    t->valid = available; t->write = (t->write + 1) % t->parts; t->fill = 0;
}
void rs_full_convolution_process(rs_full_convolution *s, const float *left, const float *right,
                                  float *out_left, float *out_right, size_t frames) {
    if (!s || !left || !right || !out_left || !out_right) return;
    for (size_t i = 0; i < frames; ++i) {
        float input[] = {isfinite(left[i]) ? left[i] : 0, isfinite(right[i]) ? right[i] : 0};
        size_t at = s->head_position, output_at = (size_t)s->frame & (OUTPUT_RING - 1);
        float out[2];
        for (unsigned c = 0; c < 2; ++c) {
            s->history[c][at] = input[c]; out[c] = s->output[c][output_at]; s->output[c][output_at] = 0;
            for (size_t j = 0; j < HEAD; ++j) out[c] += s->head[c][j] * s->history[c][(at + HEAD - j) & (HEAD - 1)];
        }
        for (unsigned k = 0; k < TIERS; ++k) {
            tier *t = &s->tail[k]; if (!t->parts) continue;
            for (unsigned c = 0; c < 2; ++c) t->input[c * t->block + t->fill] = input[c];
            if (++t->fill == t->block) run_tier(s, t);
        }
        out_left[i] = out[0]; out_right[i] = out[1];
        s->head_position = (at + 1) & (HEAD - 1); ++s->frame;
    }
}
size_t rs_full_convolution_length(const rs_full_convolution *s) { return s ? s->length : 0; }
