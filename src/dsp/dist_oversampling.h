#ifndef RS_DIST_OVERSAMPLING_H
#define RS_DIST_OVERSAMPLING_H

#include <stddef.h>

enum { RS_DIST_BLOCK = 64, RS_DIST_MAX_FACTOR = 4, RS_DIST_MAX_LATENCY = 6 };

typedef struct {
    float up[2][7], down[2][7], odd[2];
} rs_dist_resample_stage;

typedef struct {
    rs_dist_resample_stage stage[2];
    float previous_input[2], previous_output[2];
    float correction, alpha;
    unsigned stages, latency;
} rs_dist_oversampling;

typedef struct {
    float samples[2][2 * RS_DIST_MAX_LATENCY];
    unsigned cursor;
} rs_dist_delay;

unsigned rs_dist_oversampling_factor(float rate);
void rs_dist_oversampling_prepare(rs_dist_oversampling *state, unsigned factor);
void rs_dist_oversampling_reset(rs_dist_oversampling *state);
void rs_dist_oversampling_finish_batch(rs_dist_oversampling *state);
/* Call with an active factor and at most 64 host frames. */
void rs_dist_oversampling_up(rs_dist_oversampling *state, const float *left, const float *right,
                             float output[2][RS_DIST_BLOCK * RS_DIST_MAX_FACTOR], size_t count);
void rs_dist_oversampling_down(rs_dist_oversampling *state,
                               float input[2][RS_DIST_BLOCK * RS_DIST_MAX_FACTOR],
                               float *left, float *right, size_t count);
void rs_dist_delay_process(rs_dist_delay *state, unsigned latency, float *left, float *right, size_t count);

#endif
