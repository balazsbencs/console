#include "wobble_smooth.h"
#include <math.h>

void retro_wobble_smooth_prepare(retro_wobble_smooth *s, float sample_rate) {
    if (!s || !isfinite(sample_rate) || sample_rate <= 0.0f) return;
    s->max_step = ((4.999999873689376e-06f * sample_rate) * .015625f) * 16384;
    s->feed = 1 - expf((-3.1415927410125732f * s->max_step) / .0010000000474974513f);
    s->threshold = .016383999958634377f;
}
void retro_wobble_smooth_reset(retro_wobble_smooth *s) { if (s) s->initial = 1; }
float retro_wobble_smooth_tick(retro_wobble_smooth *s, float target) {
    if (!s) return target;
    target *= 16384;
    if (s->initial) { s->initial = 0; s->value = target; }
    else if (s->value != target) {
        float delta = (target - s->value) * s->feed;
        float sign = delta < 0 ? -1 : 1;
        float distance = delta * sign;
        s->value = distance < s->threshold ? target :
            s->value + sign * fminf(distance, s->max_step);
    }
    return s->value * 6.103515625e-05f;
}

void retro_wobble_shape_smooth_prepare(retro_wobble_shape_smooth *s, float rate) {
    if (!s) return;
    for (unsigned c = 0; c < 2; ++c)
        for (unsigned l = 0; l < 2; ++l) {
            retro_wobble_smooth_prepare(&s->warp[c][l], rate);
            retro_wobble_smooth_prepare(&s->morph[c][l], rate);
        }
}
void retro_wobble_shape_smooth_reset(retro_wobble_shape_smooth *s) {
    if (!s) return;
    for (unsigned c = 0; c < 2; ++c)
        for (unsigned l = 0; l < 2; ++l) {
            retro_wobble_smooth_reset(&s->warp[c][l]);
            retro_wobble_smooth_reset(&s->morph[c][l]);
        }
}
int retro_wobble_shape_smooth_tick(retro_wobble_shape_smooth *s,
    const float warp[2][2], const float morph[2][2], float stereo_flux,
    retro_wobble_wave_params *output) {
    if (!s || !warp || !morph || !output || !isfinite(stereo_flux) ||
        stereo_flux < 0 || stereo_flux > 1) return 0;
    for (unsigned c = 0; c < 2; ++c)
        for (unsigned l = 0; l < 2; ++l)
            if (!isfinite(warp[c][l]) || warp[c][l] < 0 || warp[c][l] > 1 ||
                !isfinite(morph[c][l]) || morph[c][l] < 0 || morph[c][l] > 1) return 0;
    for (unsigned c = 0; c < 2; ++c) {
        unsigned source = c && stereo_flux >= .5f ? 1 : 0;
        for (unsigned l = 0; l < 2; ++l) {
            output->warp[c][l] = retro_wobble_smooth_tick(&s->warp[c][l], 1 - warp[source][l]);
            output->morph[c][l] = retro_wobble_smooth_tick(&s->morph[c][l], morph[source][l]);
        }
    }
    return 1;
}

void retro_wobble_level_smooth_prepare(retro_wobble_level_smooth *s, float rate) {
    if (!s) return;
    retro_wobble_smooth_prepare(&s->depth[0], rate);
    retro_wobble_smooth_prepare(&s->depth[1], rate);
    retro_wobble_smooth_prepare(&s->noise_scale, rate);
}
void retro_wobble_level_smooth_reset(retro_wobble_level_smooth *s) {
    if (!s) return;
    retro_wobble_smooth_reset(&s->depth[0]);
    retro_wobble_smooth_reset(&s->depth[1]);
    retro_wobble_smooth_reset(&s->noise_scale);
}
int retro_wobble_level_smooth_tick(retro_wobble_level_smooth *s,
    const float targets[3], float output[3]) {
    if (!s || !targets || !output) return 0;
    for (unsigned i = 0; i < 3; ++i)
        if (!isfinite(targets[i]) || targets[i] < 0 || targets[i] > 1) return 0;
    /* Snapshot targets so in-place output also works. */
    float a = targets[0], b = targets[1], noise_scale = targets[2];
    output[0] = retro_wobble_smooth_tick(&s->depth[0], a);
    output[1] = retro_wobble_smooth_tick(&s->depth[1], b);
    output[2] = retro_wobble_smooth_tick(&s->noise_scale, noise_scale);
    return 1;
}

void retro_wobble_aux_smooth_prepare(retro_wobble_aux_smooth *s, float rate) {
    if (!s) return;
    retro_wobble_smooth_prepare(&s->stereo, rate);
    retro_wobble_smooth_prepare(&s->mix, rate);
    retro_wobble_smooth_prepare(&s->activity, rate);
}
void retro_wobble_aux_smooth_reset(retro_wobble_aux_smooth *s) {
    if (!s) return;
    retro_wobble_smooth_reset(&s->stereo);
    retro_wobble_smooth_reset(&s->mix);
    retro_wobble_smooth_reset(&s->activity);
}
int retro_wobble_aux_smooth_tick(retro_wobble_aux_smooth *s, float stereo,
    float mix, float depth, float depth2, float compensation, float output[4]) {
    if (!s || !output || !isfinite(stereo) || stereo < -1 || stereo > 1 ||
        !isfinite(mix) || mix < 0 || mix > 1 ||
        !isfinite(depth) || depth < 0 || depth > 1 ||
        !isfinite(depth2) || depth2 < 0 || depth2 > 1 ||
        !isfinite(compensation) || compensation < 0 || compensation > 24) return 0;
    output[0] = retro_wobble_smooth_tick(&s->stereo, stereo);
    mix = retro_wobble_smooth_tick(&s->mix, mix);
    float activity = retro_wobble_smooth_tick(&s->activity, depth + depth2 > 0 ? 1 : 0);
    float base = compensation * activity;
    float gain_db;
    if (mix >= .5f) gain_db = (mix + mix + -1) * (0 - base) + base;
    else gain_db = (mix + mix) * base + 0;
    output[1] = mix; output[2] = activity; output[3] = gain_db;
    return 1;
}
