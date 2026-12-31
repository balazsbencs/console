#include "wobble_rate.h"
#include "curves.h"
#include <math.h>

int retro_wobble_rate_prepare(retro_wobble_rate *s, float sample_rate) {
    if (!s || !isfinite(sample_rate) || sample_rate <= 0) return 0;
    float inverse = 1 / sample_rate;
    if (!isfinite(inverse)) return 0;
    for (unsigned c = 0; c < 2; ++c)
        for (unsigned l = 0; l < 2; ++l) s->scale[c][l] = inverse;
    return 1;
}
int retro_wobble_rate_apply(retro_wobble_rate *s, const float hz[2], unsigned layers) {
    if (!s || !hz || layers > 3) return 0;
    float rates[2] = {hz[0], hz[1]};
    for (unsigned l = 0; l < 2; ++l)
        if ((layers & (1u << l)) && (!isfinite(rates[l]) || rates[l] < 0)) return 0;
    for (unsigned c = 0; c < 2; ++c)
        for (unsigned l = 0; l < 2; ++l)
            if ((layers & (1u << l)) &&
                (!isfinite(s->scale[c][l]) || s->scale[c][l] < 0 ||
                 !isfinite(s->scale[c][l] * rates[l]))) return 0;
    for (unsigned l = 0; l < 2; ++l)
        if (layers & (1u << l))
            for (unsigned c = 0; c < 2; ++c) {
                s->hz[c][l] = rates[l];
                s->increment[c][l] = s->scale[c][l] * rates[l];
            }
    return 1;
}
int retro_wobble_rate_from_normalized(const float normalized[2], float hz[2]) {
    if (!normalized || !hz) return 0;
    float a = normalized[0], b = normalized[1];
    if (!isfinite(a) || a < 0 || a > 1 || !isfinite(b) || b < 0 || b > 1) return 0;
    hz[0] = retro_scale_fit3(a, .1f, 4, 1);
    hz[1] = retro_scale_fit3(b, 6, 20, 10);
    return 1;
}

int retro_wobble_sync_calculate(unsigned layer, float note_period,
    double position, double rate_numerator, retro_wobble_sync *output) {
    if (!output || layer > 1 || !isfinite(note_period) ||
        !isfinite(position) || !isfinite(rate_numerator) || rate_numerator < 0) return 0;
    float low = layer ? .01171875f : .0625f;
    float high = layer ? .125f : 6;
    float period = note_period < low ? low : note_period > high ? high : note_period;
    double quotient = position / (double)period;
    double rate = rate_numerator / (double)period;
    if (!isfinite(quotient) || !isfinite(rate)) return 0;
    *output = (retro_wobble_sync){.rate = rate,
        .cycle = quotient - floor(quotient), .period = period};
    return 1;
}
