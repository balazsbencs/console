#ifndef RS_MASTER_EQ_H
#define RS_MASTER_EQ_H

#include "gain.h"
#include "peak_eq.h"
#include "tone_convolution.h"
#include <stdbool.h>

typedef struct {
    float low_hz, high_hz, tone, mid_hz, mid_q, magnitude;
    bool enabled, low_hard, high_hard;
    unsigned mode;
} rs_master_eq_params;

typedef struct {
    float coefficients[5], history[2][4];
} rs_master_biquad;

typedef struct {
    rs_master_eq_params params;
    rs_master_biquad cut[3], tilt;
    rs_peak_eq mid;
    float rate, low_feed, high_feed, one_pole[2][2];
    rs_gain makeup;
    rs_tone_convolution convolution;
    bool low_active, high_active, tilt_active;
} rs_master_eq;

bool rs_master_eq_prepare(rs_master_eq *state, float rate);
void rs_master_eq_set(rs_master_eq *state, const rs_master_eq_params *params);
void rs_master_eq_reset(rs_master_eq *state);
void rs_master_eq_process(rs_master_eq *state, float *left, float *right, size_t frames);

#endif
