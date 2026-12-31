#ifndef RS_MASTER_ECHO_H
#define RS_MASTER_ECHO_H

#include "dist_v2_tube.h"
#include "master_dynamics.h"
#include "master_dynamics_v2.h"
#include "noise_comp.h"
#include "noisegen.h"
#include "echo_grain_v2.h"
#include "echo_throw_v2.h"
#include "echo_delay_v2.h"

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
    /* Optional complete ordered loop; default preserves the legacy Distort then callback path. */
    bool replace_loop;
    /* Opt-in native scheduler arithmetic; set before prepare. */
    bool native_grain_mode;
    unsigned extra_loop_latency;
    rs_echo_scheduler_v2 native_grains;
    rs_echo_throw_v2 native_throw;
    rs_echo_delay_v2 native_delay[2];
    unsigned native_throw_remaining;
    int native_throw_gate;
    float native_throw_return, native_width;
    float *line;
    size_t capacity, head, filled, return_filled;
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
    rs_master_dynamics_v2 compressor_v2;
    float compress_amount;
    double throw_hold, throw_release;
    float throw_send, throw_return, throw_duck, throw_mute;
    unsigned throw_window[2][4]; /* total, cursor, attack, release */
    bool initial, throw_only, throwing, clear_held;
} rs_master_echo;

bool rs_master_echo_prepare(rs_master_echo *state, float rate);
void rs_master_echo_reset(rs_master_echo *state);
/* Prepared native return stage; caller supplies Space-processed wet samples. */
void rs_master_echo_native_return(rs_master_echo *state,float width,float *left,float *right);
void rs_master_echo_process(rs_master_echo *state, const rs_master_echo_params *params,
                            rs_dist_v2_tube *loop_distort, rs_master_compressor_targets compress,
                            double tempo, float *left, float *right, size_t count);
#endif
