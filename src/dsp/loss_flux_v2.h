#ifndef RETRO_LOSS_FLUX_V2_H
#define RETRO_LOSS_FLUX_V2_H
#include "noisegen.h"
/* Four Magnetic streams: depth steer, dropout steer, wear gain, wear pan.
 * This evaluates settled v2 Lua relations; it does not schedule observers. */
typedef struct {
    rs_noisegen generator[4];
    float output[4];
} rs_loss_flux_v2;
typedef struct {
    float magnitude, flux, amount, balance, dropouts;
    int module_enabled, magnetic_mode, feedback_gate;
} rs_loss_flux_v2_controls;
typedef struct { float gain[4], smooth[4]; } rs_loss_flux_v2_settings;
typedef struct {
    float depth, wear_depth, depth_steer, dropout_steer, wear_gain, wear_pan;
    float dropout_amount, dropout_min, dropout_max;
    int dsp_enabled;
} rs_loss_flux_v2_targets;
/* Main seed offset 0; feedback offset 100. Reset preserves coefficient caches. */
int rs_loss_flux_v2_reset(rs_loss_flux_v2 *s, int32_t seed_offset);
/* Controls are normalized finite [0,1], flags 0/1. feedback_gate is 1 for main,
 * Echo enable for feedback; magnetic_mode is 1 only when Loss Mode selects Magnetic. */
int rs_loss_flux_v2_configure(const rs_loss_flux_v2_controls *p, rs_loss_flux_v2_settings *out);
/* Called once per 64 audio samples. Sample rate [1000,1536000], all settings
 * finite [0,1]. Invalid calls leave all destination state unchanged. */
int rs_loss_flux_v2_tick(rs_loss_flux_v2 *s, float sample_rate, const rs_loss_flux_v2_settings *settings);
int rs_loss_flux_v2_apply(const rs_loss_flux_v2 *s,
    const rs_loss_flux_v2_controls *p, rs_loss_flux_v2_targets *out);
#endif
