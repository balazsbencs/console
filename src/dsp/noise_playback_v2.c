#include "noise_playback_v2.h"
#include <math.h>
#include <limits.h>
void rs_noise_level_v2_reset(rs_noise_level_v2 *s) {
    if (!s) return;
    s->start = s->target = s->current = s->step = 0;
    s->count = 0; s->position = -1;
}
int rs_noise_level_v2_prepare(rs_noise_level_v2 *s, float rate) {
    if (!s || !isfinite(rate) || rate < 1000 || rate > 1536000) return 0;
    *s = (rs_noise_level_v2){.max_step = 2205.0f / rate, .min_step = .0001f,
        .batches = (int)((rate * .03f) * .015625f)};
    rs_noise_level_v2_reset(s); return 1;
}
float rs_noise_level_v2_tick(rs_noise_level_v2 *s, float target) {
    if (!s || !isfinite(target) || target < 0 || target > 1 || s->max_step <= 0) return 0;
    if (s->position < 0) {
        s->start = s->target = target; s->position = s->count = 0;
    } else if (s->target != target) {
        s->start = s->current; s->target = target;
        float delta = target - s->current;
        s->count = s->position = 0;
        if (delta != 0) {
            s->count = s->batches; s->step = delta / (float)(s->batches + 1);
            float step = fabsf(s->step);
            if (step > s->max_step) {
                s->step = copysignf(s->max_step, s->step);
                s->count = (int)floorf(delta / s->step); step = s->max_step;
            }
            if (step < s->min_step) s->count = 0;
        }
    }
    if (s->position < s->count) target = (float)++s->position * s->step + s->start;
    s->current = target; return target;
}
uint32_t rs_noise_seek_v2(int32_t seed, uint32_t frames) {
    if (!frames || frames > INT32_MAX) return 0;
    uint64_t state[158];
    state[0] = (uint64_t)((int64_t)seed * 12345);
    for (unsigned i = 1; i < 158; ++i)
        state[i] = UINT64_C(6364136223846793005) * (state[i-1] ^ (state[i-1] >> 62)) + i;
    uint64_t x = (state[1] & UINT64_C(0xffffffff80000000)) | (state[2] & UINT64_C(0x7fffffff));
    x = state[157] ^ (x >> 1) ^ ((x & 1) ? UINT64_C(0xb5026f5aa96619e9) : 0);
    x ^= (x >> 29) & UINT64_C(0x5555555555555555);
    x ^= (x << 17) & UINT64_C(0x71d67fffeda60000);
    x ^= (x << 37) & UINT64_C(0xfff7eee000000000);
    x ^= x >> 43;
    double value = (double)(uint32_t)(x >> 32) * 4294967296.0 + (double)(uint32_t)x;
    value = value * (double)frames;
    value = value * 0x1p-64;
    value = value * .015625;
    return (uint32_t)(int)value << 6;
}
