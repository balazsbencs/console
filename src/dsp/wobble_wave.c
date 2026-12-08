#include "wobble_wave.h"
#include <math.h>

static float sine(float phase) {
    float x; int negative = phase >= .5f;
    if (phase < .5f) x = phase < .25f ? .25f - phase : phase + -.25f;
    else x = phase < .75f ? .75f - phase : phase + -.75f;
    x *= x;
    float y = (57.34150695800781f * x + -19.564743041992188f) * x + .9988061785697937f;
    return y * (negative ? -1.0011951923370361f : 1.0011951923370361f);
}
static float curve(float x, float k) {
    float denominator = (k + k + -1) * x;
    denominator = denominator + 1;
    denominator = denominator - k;
    return (x * k) / denominator;
}
float retro_wobble_wave_warp(float phase, float warp) {
    if (phase == 0 || phase == 1 || warp == .5f) return phase;
    float k = fabsf(warp + -.5f) + .5f;
    if (phase <= warp) return curve(phase / warp, k) * warp;
    float width = 1 - warp;
    return curve((phase - warp) / width, 1 - k) * width + warp;
}
float retro_wobble_wave_sample(unsigned shape, float phase, float morph) {
    switch (shape) {
    case 1:
        if (morph <= 0) return sine(phase);
        if (morph >= 1) return phase < .5f ? 1 : -1;
        {
            float k = (morph + 1) * .5f;
            float doubled = phase + phase;
            float folded = doubled - floorf(doubled);
            folded = folded + folded + -1;
            float bend = curve(1 - fabsf(folded), k);
            float x = (1 - bend) * .25f;
            x *= x;
            float y = (57.34150695800781f * x + -19.564743041992188f) * x + .9988061785697937f;
            return copysignf(fabsf(y * 1.0011951923370361f), .5f - phase);
        }
    case 2:
        if (phase >= .25f) phase = phase < .75f ? .5f - phase : phase + -1;
        return phase * 4;
    case 3: return phase < .5f ? 1 : -1;
    case 4: return (phase + -.5f) + (phase + -.5f);
    case 5: return ( .5f - phase) + (.5f - phase);
    case 6: return phase < .333f ? -1 : phase < .667f ? 0 : 1;
    case 7: return phase < .333f ? 1 : phase < .667f ? 0 : -1;
    case 8: return phase < .25f ? -1 : phase < .5f ? -.33f : phase < .75f ? .33f : 1;
    case 9: return phase < .25f ? 1 : phase < .5f ? .33f : phase < .75f ? -.33f : -1;
    case 10: return phase < .167f ? -1 : phase < .333f ? -.6f : phase < .5f ? -.2f : phase < .667f ? .2f : phase < .833f ? .6f : 1;
    case 11: return phase < .167f ? 1 : phase < .333f ? .6f : phase < .5f ? .2f : phase < .667f ? -.2f : phase < .833f ? -.6f : -1;
    default: return sine(phase);
    }
}
