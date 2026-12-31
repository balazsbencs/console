#ifndef RS_MAGNETIC_V2_H
#define RS_MAGNETIC_V2_H
#include <stddef.h>
typedef struct rs_magnetic_v2 rs_magnetic_v2;
/* Physical settled model values. The control adapter owns normalized metadata,
 * macro/Flux, surrounding Focus and original graph scheduling. */
typedef struct {
    float depth, depth_steer, rate_hz, stereo_phase;
    float wear_gain, wear_pan, wear_stereo, wear_depth;
    float dropout_steer, dropout_amount, dropout_min, dropout_max, enabled;
    unsigned shape;
    float warp, morph, filter_xfade, min_hz, q;
} rs_magnetic_v2_params;
typedef struct {
    int sync;
    float note_period, latency_samples;
    double position, rate_numerator;
} rs_magnetic_v2_transport;
rs_magnetic_v2_params rs_magnetic_v2_defaults(void);
rs_magnetic_v2 *rs_magnetic_v2_create(void);
void rs_magnetic_v2_destroy(rs_magnetic_v2 *s);
int rs_magnetic_v2_prepare(rs_magnetic_v2 *s, float rate);
void rs_magnetic_v2_reset(rs_magnetic_v2 *s);
void rs_magnetic_v2_reset_smoothing(rs_magnetic_v2 *s);
int rs_magnetic_v2_set(rs_magnetic_v2 *s, const rs_magnetic_v2_params *p);
int rs_magnetic_v2_set_transport(rs_magnetic_v2 *s, const rs_magnetic_v2_transport *t);
/* Stereo in-place processing, no allocation. Controls latch every64frames.
 * activity is explicitly supplied0/1; silence classification belongs to graph. */
int rs_magnetic_v2_process(rs_magnetic_v2 *s, float *left, float *right, size_t frames, int activity);
#endif
