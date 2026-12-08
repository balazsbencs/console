#ifndef RS_MASTER_ECHO_H
#define RS_MASTER_ECHO_H

#include "dist_v2_tube.h"
#include "master_dynamics.h"
#include "noise_comp.h"
#include "noisegen.h"

typedef struct {
    float amount, feedback, time_l, time_r, width, ping, duck, smooth, low, high, scrub;
    float flux_scale, grains, pitch;
    bool reverse, invert;
    bool enabled, sync, sync_r, link, solo, throw_gate, clear_gate;
} rs_master_echo_params;

enum { RS_ECHO_GRAIN_VOICES = 10, RS_ECHO_RANDOM_WORDS = 624 };
typedef struct {
    float offset, phase, phase_step, pan;
    bool invert;
} rs_echo_grain;

typedef struct {
    void (*process_return)(void *context, float *left, float *right);
    void *return_context;
    void (*process_loop)(void *context, float *left, float *right);
    void (*reset_loop)(void *context);
    void *loop_context;
    float *line;
    size_t capacity, head, filled;
    float rate, cut[2][2], smooth_peak[2], delay[2];
    rs_echo_grain grains[RS_ECHO_GRAIN_VOICES];
    float grain_elapsed;
    uint32_t grain_random[RS_ECHO_RANDOM_WORDS];
    unsigned grain_index, flux_remaining;
    rs_noisegen drift[2];
    float scrub_target[2], scrub_smooth[2][2];
    float grain_mix;
    rs_noise_comp duck;
    rs_master_compressor compressor;
    double throw_hold, throw_release;
    float throw_send, throw_return, throw_duck, throw_mute;
    bool initial, throw_only, throwing, clear_held;
} rs_master_echo;

bool rs_master_echo_prepare(rs_master_echo *state, float rate);
void rs_master_echo_reset(rs_master_echo *state);
void rs_master_echo_process(rs_master_echo *state, const rs_master_echo_params *params,
                            rs_dist_v2_tube *loop_distort, rs_master_compressor_targets compress,
                            double tempo, float *left, float *right, size_t count);
#endif
