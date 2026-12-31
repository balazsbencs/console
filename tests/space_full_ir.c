#include "space.h"
#include <assert.h>
#include <math.h>
#include <stdlib.h>
#include <string.h>

int main(void) {
    enum { LENGTH = 10003, FRAMES = 12001 };
    float *ir = calloc(LENGTH, sizeof(float));
    float *left = calloc(FRAMES, sizeof(float)), *right = calloc(FRAMES, sizeof(float));
    float *split_left = calloc(FRAMES, sizeof(float)), *split_right = calloc(FRAMES, sizeof(float));
    assert(ir && left && right && split_left && split_right);
    ir[8193] = .25f; ir[LENGTH - 1] = -.125f;
    retro_space *s = retro_space_create(); assert(s);
    retro_space_params p = retro_space_defaults(); p.decay = 1; p.level = 1; p.pre_delay_ms = 0;
    assert(retro_space_set(s, &p));
    assert(retro_space_prepare(s, 48000)); assert(retro_space_prepare_convolution(s));
    assert(!retro_space_prepare_full_ir(s, 0, ir, ir, LENGTH, 48000));
    assert(!retro_space_prepare_full_ir(s, 1, ir, ir, LENGTH, 44100));
    assert(retro_space_prepare_full_ir(s, 1, ir, ir, LENGTH, 48000));
    assert(retro_space_full_ir_length(s, 1) == LENGTH);
    assert(!retro_space_full_ir_length(s, 2));
    float invalid = NAN;
    assert(!retro_space_prepare_full_ir(s, 1, &invalid, &invalid, 1, 48000));
    assert(retro_space_full_ir_length(s, 1) == LENGTH);
    assert(retro_space_set_type(s, 1));
    assert(!retro_space_set_stretch(s, .5f));
    p.decay = .5f; assert(!retro_space_set(s, &p)); p.decay = 1;
    left[0] = right[0] = split_left[0] = split_right[0] = 1;
    retro_space_process(s, left, right, FRAMES);
    double tail_energy = 0;
    for (size_t i = 8192; i < FRAMES; ++i) {
        assert(isfinite(left[i]) && isfinite(right[i])); tail_energy += left[i] * left[i];
    }
    assert(tail_energy > .001);
    retro_space_reset(s);
    for (size_t at = 0; at < FRAMES;) {
        size_t n = at % 171 + 1; if (n > FRAMES - at) n = FRAMES - at;
        retro_space_process(s, split_left + at, split_right + at, n); at += n;
    }
    assert(!memcmp(left, split_left, FRAMES * sizeof(float)));
    assert(!memcmp(right, split_right, FRAMES * sizeof(float)));
    assert(retro_space_prepare(s, 44100));
    assert(!retro_space_full_ir_length(s, 1));
    assert(retro_space_set_stretch(s, .5f)); assert(retro_space_set(s, &p));
    retro_space_clear_full_ir(s);
    assert(retro_space_set_stretch(s, 1));
    p.decay = .3f; assert(retro_space_set(s, &p));
    assert(!retro_space_prepare_full_ir(s, 1, ir, ir, LENGTH, 44100));
    assert(retro_space_prepare_full_ir(s, 4, ir, ir, LENGTH, 44100));
    assert(retro_space_set_type(s, 4));
    p.decay = .7f; assert(retro_space_set(s, &p));
    retro_space_clear_full_ir(s);
    assert(retro_space_prepare(s, 48000));
    p.decay = .5f; assert(retro_space_set(s, &p));
    assert(retro_space_set_stretch(s, 2));
    ir[0] = 1;
    assert(retro_space_prepare_native_ir(s, 1, ir, ir, LENGTH));
    size_t shortened = (size_t)((float)LENGTH * (.04f + .96f * .5f));
    assert(retro_space_full_ir_length(s, 1) == shortened * 2);
    assert(retro_space_set_type(s, 1));
    assert(!retro_space_set_stretch(s, 1));
    p.decay = .4f; assert(!retro_space_set(s, &p));
    retro_space_clear_full_ir(s); retro_space_destroy(s);
    free(ir); free(left); free(right); free(split_left); free(split_right);
    return 0;
}
