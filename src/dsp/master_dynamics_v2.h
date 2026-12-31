#ifndef RS_MASTER_DYNAMICS_V2_H
#define RS_MASTER_DYNAMICS_V2_H

#include "master_compressor_v2.h"
#include "master_maximizer_v2.h"
#include <stddef.h>

typedef struct {
    rs_master_compressor_v2 comp;
    rs_master_compressor_v2_params comp_params;
    rs_master_maximizer_v2 limiter;
    rs_master_maximizer_v2_params limiter_params;
    float rate;
    float amount;
    float wet;
    float makeup;
    int active;
} rs_master_dynamics_v2;

int rs_master_dynamics_v2_prepare(rs_master_dynamics_v2 *s, float rate);
void rs_master_dynamics_v2_reset(rs_master_dynamics_v2 *s);
void rs_master_dynamics_v2_set(rs_master_dynamics_v2 *s, float amount);
void rs_master_dynamics_v2_process1(rs_master_dynamics_v2 *s, float *left, float *right);
void rs_master_dynamics_v2_process64(rs_master_dynamics_v2 *s, float left[64], float right[64]);

#endif
