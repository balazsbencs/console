#include "full_convolution.h"
#include <assert.h>
#include <math.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#ifdef RS_TEST_NO_AUDIO_ALLOCATION
static int processing;
void *__real_malloc(size_t);
void *__real_calloc(size_t, size_t);
void *__real_realloc(void *, size_t);
void __real_free(void *);
void *__wrap_malloc(size_t n) { assert(!processing); return __real_malloc(n); }
void *__wrap_calloc(size_t n, size_t width) { assert(!processing); return __real_calloc(n, width); }
void *__wrap_realloc(void *p, size_t n) { assert(!processing); return __real_realloc(p, n); }
void __wrap_free(void *p) { assert(!processing); __real_free(p); }
#define PROCESSING(value) (processing = (value))
#else
#define PROCESSING(value) ((void)0)
#endif

static uint32_t random_state = 7431;
static float random_value(void) {
    random_state = random_state * 1664525u + 1013904223u;
    return (float)(random_state >> 8) * 0x1p-23f - 1;
}
static void check(size_t length, size_t frames, int impulse) {
    float *ir = calloc(2 * length, sizeof(float));
    float *input = calloc(2 * frames, sizeof(float));
    float *output = calloc(2 * frames, sizeof(float));
    float *split = calloc(2 * frames, sizeof(float));
    assert(ir && input && output && split);
    for (size_t i = 0; i < 2 * length; ++i) ir[i] = random_value() * .025f;
    for (size_t i = 0; i < 2 * frames; ++i) input[i] = impulse ? 0 : random_value() * .4f;
    if (impulse) input[0] = input[frames] = 1;
    rs_full_convolution *s = rs_full_convolution_create(ir, ir + length, length);
    assert(s && rs_full_convolution_length(s) == length);
    PROCESSING(1);
    rs_full_convolution_process(s, input, input + frames, output, output + frames, frames);
    PROCESSING(0);
    for (unsigned c = 0; c < 2; ++c) for (size_t i = 0; i < frames; ++i) {
        double expected = 0;
        if (impulse) expected = i < length ? ir[c * length + i] : 0;
        else for (size_t j = 0; j < length && j <= i; ++j)
            expected += (double)ir[c * length + j] * input[c * frames + i - j];
        assert(fabs((double)output[c * frames + i] - expected) < 5e-5 * (1 + fabs(expected)));
    }
    rs_full_convolution_reset(s); memcpy(split, input, 2 * frames * sizeof(float));
    const size_t blocks[] = {1, 7, 63, 512, 64, 4095, 1024};
    PROCESSING(1);
    for (size_t at = 0, index = 0; at < frames; ++index) {
        size_t n = blocks[index % (sizeof(blocks) / sizeof(*blocks))]; if (n > frames - at) n = frames - at;
        rs_full_convolution_process(s, split + at, split + frames + at,
            split + at, split + frames + at, n); at += n;
    }
    PROCESSING(0);
    assert(memcmp(output, split, 2 * frames * sizeof(float)) == 0);
    rs_full_convolution_destroy(s); free(ir); free(input); free(output); free(split);
}
int main(void) {
    const size_t lengths[] = {1, 63, 64, 65, 1023, 1024, 1025, 8191, 8192, 8193, 12001};
    for (size_t i = 0; i < sizeof(lengths) / sizeof(*lengths); ++i) {
        check(lengths[i], lengths[i] + 137, 1);
        check(lengths[i], lengths[i] + 137, 0);
    }
    check(200003, 200141, 1);
    float invalid = NAN, one = 1;
    assert(!rs_full_convolution_create(0, &one, 1));
    assert(!rs_full_convolution_create(&one, &one, 0));
    assert(!rs_full_convolution_create(&invalid, &one, 1));
    rs_full_convolution_destroy(0); rs_full_convolution_reset(0); return 0;
}
