#ifndef RS_TONE_CONVOLUTION_H
#define RS_TONE_CONVOLUTION_H

#include <stdbool.h>
#include <stddef.h>

typedef struct {
    float *storage;
    size_t length, cursor, valid, written;
    float gain;
} rs_tone_convolution_slot;

typedef struct {
    rs_tone_convolution_slot slots[2];
    float fade_start[2], fade_step[2];
} rs_tone_convolution;

bool rs_tone_convolution_prepare(rs_tone_convolution *state, float rate);
bool rs_tone_convolution_prepare_native(rs_tone_convolution *state, float rate,
    const float *const captures[2], const size_t frames[2]);
/* Load the two cConvolution slots with the native no-fade plan. A zero frame
 * count denotes an empty slot. */
bool rs_tone_convolution_prepare_captures(rs_tone_convolution *state, float rate,
    const float *const captures[2], const size_t frames[2], const float gain_db[2]);
void rs_tone_convolution_clear(rs_tone_convolution *state);
void rs_tone_convolution_reset(rs_tone_convolution *state);
void rs_tone_convolution_process(rs_tone_convolution *state, unsigned mode, float tone,
                                 float *left, float *right, size_t count);
#endif
