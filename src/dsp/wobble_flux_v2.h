#ifndef RETRO_WOBBLE_FLUX_V2_H
#define RETRO_WOBBLE_FLUX_V2_H
#include "noisegen.h"
/* Order: LFO noise, left Warp, left Morph, Flutter depth, right Warp,
 * right Morph. Gain inputs are settled gated gains, not the Flux knob. */
enum { RS_WOBBLE_V2_GENERATORS = 6 };
typedef struct {
    rs_noisegen generator[RS_WOBBLE_V2_GENERATORS];
    float output[RS_WOBBLE_V2_GENERATORS];
} rs_wobble_flux_v2;
/* Caller uses offset 0 for main, 100 for feedback; range [0, INT32_MAX-20]. */
int rs_wobble_flux_v2_reset(rs_wobble_flux_v2 *s, int32_t seed_offset);
/* Tick at the recovered audio/64 cadence. All gains must be finite [0,1],
 * sample rate finite in [1000,1536000] Hz. Invalid arguments leave the entire bank intact. */
int rs_wobble_flux_v2_tick(rs_wobble_flux_v2 *s, float sample_rate, const float gains[6]);
typedef struct {
    float magnitude, flux, amount, balance, warp, morph;
    int module_enabled, stereo, feedback_gate;
} rs_wobble_flux_v2_controls;
typedef struct {
    float depth_normalized[2], depth_physical[2];
    float lfo_noise, noise_scale, warp[2], morph[2], stereo_phase;
    int dsp_enabled;
} rs_wobble_flux_v2_targets;
/* feedback_gate is 1 for main, and Echo enable for a feedback copy. */
int rs_wobble_flux_v2_gains(const rs_wobble_flux_v2_controls *p, float gains[6]);
/* Evaluate targets from the bank's currently published outputs. No tick or
 * original observer scheduling is implied. Warp output is physical, including
 * the native inversion; each channel's targets feed both Wow and Flutter. */
int rs_wobble_flux_v2_apply(const rs_wobble_flux_v2 *s,
    const rs_wobble_flux_v2_controls *p, rs_wobble_flux_v2_targets *out);
#endif
