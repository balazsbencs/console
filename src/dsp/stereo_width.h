#ifndef RS_STEREO_WIDTH_H
#define RS_STEREO_WIDTH_H

#include <stdbool.h>
#include <stddef.h>

typedef struct {
    float target, width, previous_width;
    float slew, slew_limit;
    float mid, side, mid_step, side_step;
    unsigned remaining;
    bool initial, transparent;
} rs_stereo_width;

void rs_stereo_width_prepare(rs_stereo_width *state, float sample_rate);
void rs_stereo_width_reset(rs_stereo_width *state);
void rs_stereo_width_process(rs_stereo_width *state, float *left, float *right, size_t frames);

#endif
