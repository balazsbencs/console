#include "tone_convolution.h"
#include "space_ir_v2.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>

#ifdef RS_REFERENCE_TONE
#include "reference_tone_ir.h"
#endif

bool rs_tone_convolution_prepare(rs_tone_convolution *state, float rate) {
    if (!state || !isfinite(rate) || rate < 1000.0f || rate > 1536000.0f)
        return false;
#ifdef RS_REFERENCE_TONE
    const size_t source_length = sizeof(reference_impulses[0][0]) / sizeof(float);
    const size_t length = (size_t)ceil((double)source_length * rate / 48000);
#else
    const size_t length = (size_t)ceilf(rate * .003f);
    const float passband[2][2] = {{450, 4700}, {220, 2900}};
#endif
    rs_tone_convolution next = {0};
    for (unsigned slot = 0; slot < 2; ++slot) {
        rs_tone_convolution_slot *s = &next.slots[slot];
        float *storage = calloc(4 * length, sizeof(float));
        if (!storage) {
            rs_tone_convolution_clear(&next);
            return false;
        }
        *s = (rs_tone_convolution_slot){.storage = storage, .length = length, .gain = 1};
        for (unsigned channel = 0; channel < 2; ++channel) {
            float *coefficients = storage + channel * length;
            for (size_t i = 0; i < length; ++i) {
#ifdef RS_REFERENCE_TONE
                const double position = (double)i * 48000 / rate;
                const size_t index = (size_t)position;
                const float a = index < source_length ? reference_impulses[slot][channel][index] : 0;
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
    rs_tone_convolution_clear(state);
    *state = next;
    rs_tone_convolution_reset(state);
    return true;
}

bool rs_tone_convolution_prepare_captures(rs_tone_convolution *state, float rate,
    const float *const captures[2], const size_t frames[2], const float gain_db[2]) {
    if (!state || !captures || !frames || !gain_db ||
        !isfinite(rate) || rate < 1000.0f || rate > 1536000.0f ||
        !isfinite(gain_db[0]) || !isfinite(gain_db[1])) return false;
    rs_tone_convolution next = {0};
    for (unsigned slot = 0; slot < 2; ++slot) {
        rs_space_ir_v2 prepared = {0};
        if (frames[slot] && (!captures[slot] ||
            !rs_space_ir_v2_prepare(&prepared, captures[slot], captures[slot] + frames[slot],
                                    frames[slot], rate, 1, 1, 1))) {
            rs_tone_convolution_clear(&next);
            return false;
        }
        size_t length = prepared.frames ? prepared.frames : 1;
        float *storage = calloc(4 * length, sizeof(float));
        if (!storage) {
            rs_space_ir_v2_clear(&prepared);
            rs_tone_convolution_clear(&next);
            return false;
        }
        if (prepared.frames)
            memcpy(storage, prepared.pcm, 2 * length * sizeof(float));
        rs_space_ir_v2_clear(&prepared);
        next.slots[slot] = (rs_tone_convolution_slot){.storage = storage, .length = length,
            .gain = powf(10, gain_db[slot] * .05f)};
        next.fade_start[slot] = 1;
    }
    rs_tone_convolution_clear(state);
    *state = next;
    return true;
}

bool rs_tone_convolution_prepare_native(rs_tone_convolution *state, float rate,
    const float *const captures[2], const size_t frames[2]) {
    const float default_gain_db[] = {11.1f, 14.3f};
    return captures && captures[0] && captures[1] && frames && frames[0] && frames[1] &&
        rs_tone_convolution_prepare_captures(state, rate, captures, frames, default_gain_db);
}

void rs_tone_convolution_clear(rs_tone_convolution *state) {
    if (!state)
        return;
    for (unsigned slot = 0; slot < 2; ++slot)
        free(state->slots[slot].storage);
    *state = (rs_tone_convolution){0};
}

void rs_tone_convolution_reset(rs_tone_convolution *state) {
    if (!state)
        return;
    for (unsigned slot = 0; slot < 2; ++slot) {
        rs_tone_convolution_slot *s = &state->slots[slot];
        s->cursor = s->valid = s->written = 0;
        state->fade_start[slot] = 1;
        state->fade_step[slot] = 0;
    }
}

void rs_tone_convolution_process(rs_tone_convolution *state, unsigned mode, float tone,
                                 float *left, float *right, size_t count) {
    if (!state || !left || !right)
        return;
    float *channels[] = {left, right};
    for (size_t i = 0; i < count; ++i) {
        float wet[2] = {0, 0};
        for (unsigned slot = 0; slot < 2; ++slot) {
            rs_tone_convolution_slot *s = &state->slots[slot];
            const size_t n = s->length;
            if (!n || !s->storage)
                continue;
            const bool active = mode == slot + 2;
            if (active)
                s->valid = n;
            if (!s->valid)
                continue;
            if (s->written < n)
                ++s->written;
            for (unsigned channel = 0; channel < 2; ++channel) {
                const size_t lane = channel * n;
                const float *coefficients = s->storage + lane;
                float *history = s->storage + 2 * n + lane;
                history[s->cursor] = active ? channels[channel][i] : 0;
                if (mode >= 2 && tone != 0) {
                    float sum = 0;
                    size_t tap = 0;
                    for (size_t read = s->cursor + 1; read > 0 && tap < s->written;)
                        sum += coefficients[tap++] * history[--read];
                    for (size_t read = n; read > s->cursor + 1 && tap < s->written;)
                        sum += coefficients[tap++] * history[--read];
                    float fade = fminf(1.0f, fmaxf(0.0f, state->fade_start[slot] + (float)(i + 1) * state->fade_step[slot]));
                    wet[channel] += (sum * s->gain) * fade;
                }
            }
            if (!active && !--s->valid)
                s->written = 0;
            if (++s->cursor == n)
                s->cursor = 0;
        }
        if (mode >= 2 && tone != 0) {
            const float dry = 1 - fmaxf(0, tone);
            left[i] = dry * left[i] + tone * wet[0];
            right[i] = dry * right[i] + tone * wet[1];
        }
    }
    for (unsigned slot = 0; slot < 2; ++slot) {
        if (state->fade_step[slot] != 0.0f) {
            state->fade_start[slot] = fminf(1.0f, fmaxf(0.0f,
                state->fade_start[slot] + (float)count * state->fade_step[slot]));
        }
    }
}
