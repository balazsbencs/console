#ifndef RS_DIST_V2_TUBE_H
#define RS_DIST_V2_TUBE_H

#include <stdbool.h>
#include <stddef.h>
#include "dist_v2.h"

typedef struct rs_dist_v2_tube rs_dist_v2_tube;
typedef struct {
    float amount, mix, magnitude, low_hz, high_hz;
    bool enabled, cut;
} rs_dist_v2_tube_params;

/* The original Tube Pair entry point now hosts all nine characters. */

rs_dist_v2_tube *rs_dist_v2_tube_create(void);
void rs_dist_v2_tube_destroy(rs_dist_v2_tube *state);
bool rs_dist_v2_tube_set(rs_dist_v2_tube *state, const rs_dist_v2_tube_params *parameters);
bool rs_dist_v2_tube_set_model(rs_dist_v2_tube *state, rs_dist_v2_type character, float flux);
bool rs_dist_v2_tube_set_overload(rs_dist_v2_tube *state, float overload);
bool rs_dist_v2_tube_prepare(rs_dist_v2_tube *state, float rate);
bool rs_dist_v2_tube_prepare_oversampling(rs_dist_v2_tube *state, float rate, bool oversampling);
unsigned rs_dist_v2_tube_latency(const rs_dist_v2_tube *state);
void rs_dist_v2_tube_reset(rs_dist_v2_tube *state);
void rs_dist_v2_tube_bypass(rs_dist_v2_tube *state, float *left, float *right, size_t frames);
void rs_dist_v2_tube_process(rs_dist_v2_tube *state, float *left, float *right, size_t frames);
#endif
