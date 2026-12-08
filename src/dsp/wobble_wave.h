#ifndef RETRO_WOBBLE_WAVE_H
#define RETRO_WOBBLE_WAVE_H
/* Native v2 shape IDs: 0 Sine, 1 SineSquare, 2 Triangle, 3 Square,
 * 4/5 Saw up/down, 6/7 Steps3, 8/9 Steps4, 10/11 Steps6.
 * Sample helpers assume phase [0,1], warp [.01,.99], morph [0,1]. */
float retro_wobble_wave_warp(float phase, float warp);
float retro_wobble_wave_sample(unsigned shape, float phase, float morph);
/* Array order is channel, then layer (Wow=0, Flutter=1). */
typedef struct {
    unsigned shape[2];
    float warp[2][2], morph[2][2];
} retro_wobble_wave_params;
#endif
