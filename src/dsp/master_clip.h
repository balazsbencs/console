#ifndef RS_MASTER_CLIP_H
#define RS_MASTER_CLIP_H

#include "dist_oversampling.h"
#include <stdbool.h>

typedef struct {
    rs_dist_oversampling oversampling;
    rs_dist_delay dry;
    float target, amount, slew, slew_limit;
    float drive, output_gain, ramp_start, ramp_end, ramp_delta;
    unsigned remaining;
    bool initial;
} rs_master_clip;

void rs_master_clip_prepare(rs_master_clip *state, float rate, unsigned factor);
void rs_master_clip_reset(rs_master_clip *state);
void rs_master_clip_process(rs_master_clip *state, bool enabled, float *left, float *right, size_t frames);

#endif
