#ifndef RS_TONE_CONVOLUTION_H
#define RS_TONE_CONVOLUTION_H

#include <stdbool.h>
#include <stddef.h>

typedef struct {
    float *storage;
    size_t length, cursor, valid[2], written[2];
} rs_tone_convolution;

bool rs_tone_convolution_prepare(rs_tone_convolution *state, float rate);
void rs_tone_convolution_reset(rs_tone_convolution *state);
void rs_tone_convolution_process(rs_tone_convolution *state, unsigned mode, float tone,
                                 float *left, float *right, size_t count);
#endif
