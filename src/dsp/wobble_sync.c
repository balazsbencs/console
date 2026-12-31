#include "wobble_sync.h"
#include "wobble_wave.h"
#include <math.h>

static float sample(unsigned shape, float phase, float warp, float morph) {
    phase -= floorf(phase);
    phase = retro_wobble_wave_warp(phase, warp);
    return retro_wobble_wave_sample(shape, phase, morph);
}
static float filter(float value, float previous, float input, float step, float pole) {
    float delta = (input - previous) / step;
    return ((value - previous) + delta) * pole + (input - delta);
}
int retro_wobble_sync_offset(unsigned shape, float warp, float morph, float filter_ratio, float *output) {
    if (!output || shape > 11 || !isfinite(warp) || warp < .01f || warp > .99f ||
        !isfinite(morph) || morph < 0 || morph > 1 || !isfinite(filter_ratio) || filter_ratio <= 0) return 0;
    float angular = filter_ratio * 6.2831854820251465f;
    float step = .00390625f * angular;
    if (!isfinite(angular) || step == 0) return 0;
    float raw[257], filtered[257];
    for (unsigned i = 0; i <= 256; ++i)
        raw[i] = sample(shape, (float)i * .00390625f, warp, morph);
    float pole = expf(-.00390625f * angular);
    float value = 0;
    for (unsigned i = 1; i <= 256; ++i)
        value = filter(value, raw[i - 1], raw[i], step, pole);
    float denominator = 1 - expf(0 - angular);
    if (denominator == 0) return 0;
    value /= denominator;
    filtered[0] = value;
    unsigned best = 0;
    for (unsigned i = 0; i < 256; ++i) {
        float difference = value - raw[i];
        value = filter(value, raw[i], raw[i + 1], step, pole);
        filtered[i + 1] = value;
        if (filtered[best] - raw[best] < difference) best = i;
    }
    float warm_float = ceilf(8 / step);
    int warm = warm_float < 32 ? (int)warm_float : 32;
    int anchor = (int)best - 4;
    float origin = (float)anchor * .00390625f;
    float start = origin - (float)warm * .00390625f;
    value = filtered[(unsigned)(anchor - warm) & 255];
    float previous = sample(shape, start, warp, morph);
    pole = expf(-.000244140625f * angular);
    float fine_step = .000244140625f * angular;
    for (int i = 1; i <= warm * 16; ++i) {
        float input = sample(shape, (float)i * .000244140625f + start, warp, morph);
        value = filter(value, previous, input, fine_step, pole);
        previous = input;
    }
    float spacing = .00390625f;
    unsigned selected = 0;
    for (unsigned pass = 0; pass < 3; ++pass) {
        spacing = (spacing + spacing) * .03125f;
        pole = expf(spacing * (0 - angular));
        previous = sample(shape, origin, warp, morph);
        float maximum = value - previous;
        float values[129]; values[0] = value;
        unsigned count = pass == 0 ? 128 : 32;
        selected = 0;
        for (unsigned i = 1; i <= count; ++i) {
            float input = sample(shape, (float)i * spacing + origin, warp, morph);
            value = filter(value, previous, input, angular * spacing, pole);
            values[i] = value;
            float difference = value - input;
            if (difference > maximum) selected = i;
            maximum = fmaxf(difference, maximum);
            previous = input;
        }
        unsigned before = selected > 1 ? selected - 1 : 0;
        if (pass == 2) break;
        origin = (float)before * spacing + origin;
        value = values[before];
    }
    float phase = origin + spacing * (float)selected;
    phase -= floorf(phase);
    if (!isfinite(phase)) return 0;
    *output = phase;
    return 1;
}
int retro_wobble_sync_correct_position(double position, double numerator,
    float sample_duration, float latency_samples, double *output) {
    if (!output || !isfinite(position) || !isfinite(numerator) ||
        !isfinite(sample_duration) || sample_duration <= 0 ||
        !isfinite(latency_samples) || latency_samples < 0) return 0;
    double seconds = (double)sample_duration * (double)latency_samples;
    double corrected = position - numerator * seconds;
    if (!isfinite(corrected)) return 0;
    *output = corrected;
    return 1;
}
