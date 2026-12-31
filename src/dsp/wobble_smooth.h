#ifndef RETRO_WOBBLE_SMOOTH_H
#define RETRO_WOBBLE_SMOOTH_H
#include "wobble_wave.h"
/* Isolated v2 control smoother. Call once per control tick, not per sample.
 * Internal value is scaled by 16384, as in the original block. */
typedef struct {
    float threshold, value, feed, max_step;
    unsigned char initial;
} retro_wobble_smooth;
/* Caller supplies a finite positive sample rate and finite targets. */
void retro_wobble_smooth_prepare(retro_wobble_smooth *s, float sample_rate);
void retro_wobble_smooth_reset(retro_wobble_smooth *s);
float retro_wobble_smooth_tick(retro_wobble_smooth *s, float target);
/* v2 model inputs, indexed channel then layer (Wow, Flutter). */
typedef struct {
    retro_wobble_smooth warp[2][2], morph[2][2];
} retro_wobble_shape_smooth;
void retro_wobble_shape_smooth_prepare(retro_wobble_shape_smooth *s, float rate);
void retro_wobble_shape_smooth_reset(retro_wobble_shape_smooth *s);
/* Output uses physical Warp and Morph values. Inputs must be finite and in
 * [0,1]. Invalid inputs leave both histories and output untouched. Shapes
 * in the output are preserved. StereoFlux >= .5 selects right model inputs. */
int retro_wobble_shape_smooth_tick(retro_wobble_shape_smooth *s,
    const float warp[2][2], const float morph[2][2], float stereo_flux,
    retro_wobble_wave_params *output);
/* Settled physical Wow depth, Flutter depth and LfoNoiseScaler histories. */
typedef struct { retro_wobble_smooth depth[2], noise_scale; } retro_wobble_level_smooth;
void retro_wobble_level_smooth_prepare(retro_wobble_level_smooth *s, float rate);
void retro_wobble_level_smooth_reset(retro_wobble_level_smooth *s);
/* All three targets must be finite and in [0,1]. Atomic on invalid input. */
int retro_wobble_level_smooth_tick(retro_wobble_level_smooth *s,
    const float targets[3], float output[3]);
typedef struct { retro_wobble_smooth stereo, mix, activity; } retro_wobble_aux_smooth;
void retro_wobble_aux_smooth_prepare(retro_wobble_aux_smooth *s, float rate);
void retro_wobble_aux_smooth_reset(retro_wobble_aux_smooth *s);
/* Settled stereo [-1,1], Mix [0,1], nonnegative smoothed depths and dB
 * compensation. Outputs: smoothed stereo, Mix, activity and gain in dB. */
int retro_wobble_aux_smooth_tick(retro_wobble_aux_smooth *s, float stereo,
    float mix, float depth, float depth2, float compensation, float output[4]);
#endif
