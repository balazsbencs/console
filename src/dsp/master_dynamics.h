#ifndef RS_MASTER_DYNAMICS_H
#define RS_MASTER_DYNAMICS_H

#include <stdbool.h>
#include <stddef.h>

typedef struct {
    float envelope, limiter;
    float attack, release, limiter_release;
} rs_master_compressor;

typedef struct {
    float wet, ratio, makeup, ceiling, limiter_mix;
} rs_master_compressor_targets;

typedef struct {
    double input_energy, output_energy;
    float presence, rate;
    float weight[2][5], history[2][2][2][4];
    float energy_feed, presence_release, output_db;
    size_t quiet, holdoff, measured;
    bool gated, ready;
} rs_loudness_match;

rs_master_compressor_targets rs_master_compressor_map(float amount);
void rs_master_compressor_prepare(rs_master_compressor *state, float rate);
void rs_master_compressor_process(rs_master_compressor *state, rs_master_compressor_targets targets,
                                  float *left, float *right, size_t count);
void rs_loudness_prepare(rs_loudness_match *state, float rate);
void rs_loudness_process(rs_loudness_match *state, float input_left, float input_right,
                         float output_left, float output_right);
bool rs_loudness_target(const rs_loudness_match *state, float magnitude, float output_db, float *new_db);

#endif
