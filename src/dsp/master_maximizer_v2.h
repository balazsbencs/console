#ifndef RS_MASTER_MAXIMIZER_V2_H
#define RS_MASTER_MAXIMIZER_V2_H

#include <stddef.h>

typedef struct {
    float pre[4][2][4];
    float post[4][2][4];
    float dc[4][2][2];
    float reduction[4][2];
} rs_master_maximizer_v2;

typedef struct {
    float pre[7];
    float post[7];
    float input_gain;
    float correction;
    float drive;
    float shape_gain;
    float shape_mix;
    float shape;
    float shape_ceiling;
    float ceiling;
    float release;
    float output_gain;
    float wet;
    float dc_feed;
    float dc_feedback;
    unsigned stages;
    unsigned channels;
} rs_master_maximizer_v2_params;

/* Prepare native complementary shelves/correction and 10 Hz DC coefficients.
 * sample_rate is the effective (possibly oversampled) processing rate. */
int rs_master_maximizer_v2_plan(
    rs_master_maximizer_v2_params *params,
    float sample_rate,
    float cutoff_hz,
    float tilt_db);

void rs_master_maximizer_v2_reset(rs_master_maximizer_v2 *state);

/* Native 0x534ab0 complete pre-filter/waveshaper/post-filter core. Coefficients
 * are prepared outside audio; histories select one of 4 layers and 2 channels. */
float rs_master_maximizer_v2_shape(
    rs_master_maximizer_v2 *state,
    const rs_master_maximizer_v2_params *params,
    unsigned stage,
    unsigned channel,
    float input);

/* Process already upsampled audio. Caller supplies native coefficient/control
 * plans and handles oversampling, 64-frame control latching and publication. */
void rs_master_maximizer_v2_process(
    rs_master_maximizer_v2 *state,
    const rs_master_maximizer_v2_params *params,
    float *left,
    float *right,
    size_t frames);

#endif
