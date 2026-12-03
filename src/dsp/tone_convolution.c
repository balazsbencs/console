#include "tone_convolution.h"

#include <math.h>
#include <stdlib.h>

#ifdef RS_REFERENCE_TONE
#include "reference_tone_ir.h"
#endif

bool rs_tone_convolution_prepare(rs_tone_convolution *state, float rate) {
#ifdef RS_REFERENCE_TONE
    const size_t source_length = sizeof(reference_impulses[0][0]) / sizeof(float);
    const size_t length = (size_t)ceil((double)source_length * rate / 48000);
#else
    const size_t length = (size_t)ceilf(rate * .003f);
    const float passband[2][2] = {{450, 4700}, {220, 2900}};
#endif
    float *storage = realloc(state->storage, 8 * length * sizeof(float));
    if (!storage)
        return false;
    state->storage = storage;
    state->length = length;
    for (unsigned slot = 0; slot < 2; ++slot) {
        for (unsigned channel = 0; channel < 2; ++channel) {
            float *coefficients = storage + (2 * slot + channel) * length;
            for (size_t i = 0; i < length; ++i) {
#ifdef RS_REFERENCE_TONE
                const double position = (double)i * 48000 / rate;
                const size_t index = (size_t)position;
                const float a = reference_impulses[slot][channel][index];
                const float b = index + 1 < source_length ? reference_impulses[slot][channel][index + 1] : 0;
                coefficients[i] = (a + (b - a) * (float)(position - index)) * (48000 / rate);
#else
                const float lo = fminf(.45f, passband[slot][0] / rate);
                const float hi = fminf(.49f, passband[slot][1] / rate);
                const float u = (float)i;
                const float low_pole = expf(-6.2831855f * lo);
                const float high_pole = expf(-6.2831855f * hi);
                coefficients[i] = (1 - high_pole) * powf(high_pole, u) -
                                  (1 - low_pole) * powf(low_pole, u);
#endif
            }
        }
    }
    rs_tone_convolution_reset(state);
    return true;
}

void rs_tone_convolution_reset(rs_tone_convolution *state) {
    state->cursor = state->valid[0] = state->valid[1] = 0;
    state->written[0] = state->written[1] = 0;
}

void rs_tone_convolution_process(rs_tone_convolution *state, unsigned mode, float tone,
                                 float *left, float *right, size_t count) {
    const size_t n = state->length;
    float *channels[] = {left, right};
    for (size_t i = 0; i < count; ++i) {
        float wet[2] = {0, 0};
        for (unsigned slot = 0; slot < 2; ++slot) {
            const bool active = mode == slot + 2;
            if (active)
                state->valid[slot] = n;
            if (!state->valid[slot])
                continue;
            if (state->written[slot] < n)
                ++state->written[slot];
            for (unsigned channel = 0; channel < 2; ++channel) {
                const size_t lane = (2 * slot + channel) * n;
                const float *coefficients = state->storage + lane;
                float *history = state->storage + 4 * n + lane;
                history[state->cursor] = active ? channels[channel][i] : 0;
                if (mode >= 2 && tone != 0) {
                    float sum = 0;
                    size_t tap = 0;
                    for (size_t read = state->cursor + 1; read > 0 && tap < state->written[slot];)
                        sum += coefficients[tap++] * history[--read];
                    for (size_t read = n; read > state->cursor + 1 && tap < state->written[slot];)
                        sum += coefficients[tap++] * history[--read];
                    wet[channel] += sum;
                }
            }
            if (!active && !--state->valid[slot])
                state->written[slot] = 0;
        }
        if (mode >= 2 && tone != 0) {
            const float dry = 1 - fmaxf(0, tone);
            left[i] = dry * left[i] + tone * wet[0];
            right[i] = dry * right[i] + tone * wet[1];
        }
        if (++state->cursor == n)
            state->cursor = 0;
    }
}
