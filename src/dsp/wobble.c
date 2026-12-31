#include "wobble.h"
#include "curves.h"
#include "wobble_sync.h"
#include "wobble_rate.h"
#include "wobble_smooth.h"
#include <stdint.h>
#include <math.h>
#include <stdbool.h>
#include <stdlib.h>
#include <string.h>

typedef struct { float value; bool initial; } smoother;
struct retro_wobble {
    retro_wobble_params p;
    retro_wobble_wave_params wave, rendered_wave;
    retro_wobble_shape_smooth wave_smooth;
    bool wave_enabled, transport_enabled, v2_controls;
    retro_wobble_transport transport;
    uint64_t transport_frames;
    struct { unsigned shape; float warp, morph, hz, offset; bool valid; } sync_cache[2];
    float sample_rate, inverse_rate, pole, feed, max_step, smooth_feed;
    unsigned length, capacity, mask, position[2], remaining;
    float *ring[2], phase[2][2], filtered_delay[2];
    smoother smooth[6];
    bool started, depth_active, enable_changed, skip;
    bool input_silent, draining, zero_input;
    int silence_remaining;
    int fade, fade_length, disable_count;
    float v2_stereo_offset;
    float old_stereo, old_noise, old_bias, old_mix, old_gain;
    float depth, depth2, rate[2], scale, noise, bias, noise_delta, bias_delta;
    float mix, gain, mix_delta, gain_delta;
    int block_disable, v2_enable_before, v2_enable_after;
};
static float clamp(float x, float lo, float hi) { return x < lo ? lo : x > hi ? hi : x; }
static float wrap(float x) {
    while (x >= 1) x += -1.0f;
    while (x < 0) x += 1.0f;
    return x;
}
/* cLFO::Sine 0x135330: preserve the polynomial and quadrant operation order. */
static float sine(float phase) {
    float x; bool negative = phase >= 0.5f;
    if (phase < 0.5f) x = phase < 0.25f ? 0.25f - phase : phase + -0.25f;
    else x = phase < 0.75f ? 0.75f - phase : phase + -0.75f;
    x *= x;
    float y = (57.34150695800781f * x + -19.564743041992188f) * x + 0.9988061785697937f;
    return y * (negative ? -1.0011951923370361f : 1.0011951923370361f);
}
static float smooth_value(retro_wobble *s, unsigned i, float target) {
    smoother *v = &s->smooth[i];
    target *= 16384.0f;
    if (v->initial) { v->initial = false; v->value = target; }
    else if (v->value != target) {
        float delta = (target - v->value) * s->smooth_feed;
        float sign = delta < 0 ? -1.0f : 1.0f;
        float distance = delta * sign;
        v->value = distance < 0.016383999958634377f ? target :
            v->value + sign * fminf(s->max_step, distance);
    }
    return v->value * 6.103515625e-05f;
}

retro_wobble_params retro_wobble_defaults(void) {
    return (retro_wobble_params){.wow_depth = 0.5f, .flutter_depth = 0.5f,
        .wow_rate = 0.2f, .flutter_rate = 0.294f, .mix = 1, .enable = 1};
}
retro_wobble *retro_wobble_create(void) {
    retro_wobble *s = calloc(1, sizeof(*s));
    if (s) s->p = retro_wobble_defaults();
    return s;
}
void retro_wobble_destroy(retro_wobble *s) {
    if (s) { free(s->ring[0]); free(s->ring[1]); free(s); }
}
int retro_wobble_set(retro_wobble *s, const retro_wobble_params *p) {
    if (!s || !p) return 0;
    const float normalized[] = {p->wow_depth, p->flutter_depth, p->wow_rate,
        p->flutter_rate, p->mix, p->noise_scale};
    for (unsigned i = 0; i < sizeof(normalized) / sizeof(*normalized); ++i)
        if (!isfinite(normalized[i]) || normalized[i] < 0 || normalized[i] > 1) return 0;
    if (!isfinite(p->stereo_phase) || p->stereo_phase < 0 || p->stereo_phase > 0.4f ||
        !isfinite(p->lfo_noise) || p->lfo_noise < -1 || p->lfo_noise > 1 ||
        (p->enable != 0 && p->enable != 1)) return 0;
    if (memcmp(&s->p, p, sizeof(*p))) {
        if (s->p.enable != p->enable) s->enable_changed = true;
        s->p = *p; s->remaining = 0;
    }
    return 1;
}
int retro_wobble_set_v2_controls(retro_wobble *s, int enabled) {
    if (!s || (enabled != 0 && enabled != 1)) return 0;
    if (s->v2_controls != (enabled != 0)) { s->v2_controls = enabled != 0; s->disable_count = enabled ? 10 : 0; s->enable_changed = true; s->remaining = 0; }
    return 1;
}
int retro_wobble_set_input_activity(retro_wobble *s, int active) {
    if (!s || (active != 0 && active != 1)) return 0;
    if (s->input_silent != (active == 0)) {
        s->input_silent = active == 0;
        s->remaining = 0;
    }
    return 1;
}
static bool smooth_waveforms(const retro_wobble *s) {
    return s->v2_controls || (s->transport_enabled && s->transport.layers);
}
int retro_wobble_set_waveform(retro_wobble *s, const retro_wobble_wave_params *p) {
    if (!s) return 0;
    if (!p) {
        if (s->wave_enabled && smooth_waveforms(s)) s->remaining = 0;
        s->wave_enabled = false; return 1;
    }
    for (unsigned layer = 0; layer < 2; ++layer) {
        if (p->shape[layer] > 11) return 0;
        for (unsigned c = 0; c < 2; ++c)
            if (!isfinite(p->warp[c][layer]) || p->warp[c][layer] < .01f || p->warp[c][layer] > .99f ||
                !isfinite(p->morph[c][layer]) || p->morph[c][layer] < 0 || p->morph[c][layer] > 1) return 0;
    }
    if (smooth_waveforms(s) &&
        (!s->wave_enabled || memcmp(&s->wave, p, sizeof(*p)))) s->remaining = 0;
    s->wave = *p; s->wave_enabled = true;
    return 1;
}
int retro_wobble_set_transport(retro_wobble *s, const retro_wobble_transport *p) {
    if (!s) return 0;
    if (!p) { if (s->transport_enabled) s->remaining = 0; s->transport_enabled = false; return 1; }
    if (p->layers > 3 || !isfinite(p->position) || !isfinite(p->numerator) ||
        p->numerator < .1 || p->numerator > 16 ||
        !isfinite(p->latency_samples) || p->latency_samples < 0 || p->latency_samples > 1e7f)
        return 0;
    for (unsigned l = 0; l < 2; ++l)
        if (!isfinite(p->note_period[l])) return 0;
    double expected = s->transport.position + (double)s->transport_frames *
        (s->transport.numerator * (double)s->inverse_rate);
    if (s->transport_enabled && s->transport.layers == p->layers &&
        s->transport.note_period[0] == p->note_period[0] &&
        s->transport.note_period[1] == p->note_period[1] &&
        s->transport.latency_samples == p->latency_samples &&
        s->transport.numerator == p->numerator && fabs(expected - p->position) < 1e-7)
        return 1;
    s->transport = *p; s->transport_frames = 0;
    s->transport_enabled = true; s->remaining = 0;
    return 1;
}
static const retro_wobble_wave_params *active_wave(const retro_wobble *s) {
    return smooth_waveforms(s) ? &s->rendered_wave : &s->wave;
}
static void waveform_controls(retro_wobble *s) {
    if (!s->wave_enabled || !smooth_waveforms(s)) return;
    s->rendered_wave.shape[0] = s->wave.shape[0];
    s->rendered_wave.shape[1] = s->wave.shape[1];
    for (unsigned c = 0; c < 2; ++c)
        for (unsigned l = 0; l < 2; ++l) {
            /* The public API already supplies physical Warp; native Model
             * inversion happens upstream of this target. */
            s->rendered_wave.warp[c][l] = retro_wobble_smooth_tick(&s->wave_smooth.warp[c][l], s->wave.warp[c][l]);
            s->rendered_wave.morph[c][l] = retro_wobble_smooth_tick(&s->wave_smooth.morph[c][l], s->wave.morph[c][l]);
        }
}
static void sync_controls(retro_wobble *s) {
    if (!s->transport_enabled) return;
    double position = s->transport.position + (double)s->transport_frames *
        (s->transport.numerator * (double)s->inverse_rate);
    double corrected;
    if (!retro_wobble_sync_correct_position(position, s->transport.numerator,
        s->inverse_rate, s->transport.latency_samples, &corrected)) return;
    for (unsigned l = 0; l < 2; ++l) {
        if (!(s->transport.layers & (1u << l))) continue;
        retro_wobble_sync sync;
        if (!retro_wobble_sync_calculate(l, s->transport.note_period[l], corrected,
            s->transport.numerator, &sync)) continue;
        float hz = (float)sync.rate;
        const retro_wobble_wave_params *wave = active_wave(s);
        unsigned shape = s->wave_enabled ? wave->shape[l] : 0;
        float warp = s->wave_enabled ? wave->warp[0][l] : .5f;
        float morph = s->wave_enabled ? wave->morph[0][l] : 0;
        if (!s->sync_cache[l].valid || s->sync_cache[l].shape != shape ||
            s->sync_cache[l].warp != warp || s->sync_cache[l].morph != morph ||
            s->sync_cache[l].hz != hz) {
            float offset;
            if (!retro_wobble_sync_offset(shape, warp, morph, 10.0f / hz, &offset)) continue;
            s->sync_cache[l].shape = shape; s->sync_cache[l].warp = warp;
            s->sync_cache[l].morph = morph; s->sync_cache[l].hz = hz;
            s->sync_cache[l].offset = offset; s->sync_cache[l].valid = true;
        }
        float phase = wrap(s->sync_cache[l].offset + (float)sync.cycle);
        s->phase[0][l] = s->phase[1][l] = phase;
        s->rate[l] = s->inverse_rate * hz;
    }
}
static float wave_sample(retro_wobble *s, unsigned channel, unsigned layer) {
    float phase = s->phase[channel][layer];
    if (!s->wave_enabled) return sine(s->v2_controls && channel == 1 && layer == 0 ?
        wrap(phase + s->v2_stereo_offset) : phase);
    const retro_wobble_wave_params *wave = active_wave(s);
    phase = retro_wobble_wave_warp(phase, wave->warp[channel][layer]);
    if (s->v2_controls && channel == 1 && layer == 0) phase = wrap(phase + s->v2_stereo_offset);
    return retro_wobble_wave_sample(wave->shape[layer], phase, wave->morph[channel][layer]);
}

void retro_wobble_reset_phase(retro_wobble *s) {
    if (!s) return;
    for (unsigned c = 0; c < 2; ++c) {
        s->phase[c][0] = s->phase[c][1] = 0.75f;
        s->filtered_delay[c] = 0;
    }
    if (s->v2_controls) {
        s->v2_stereo_offset = s->p.stereo_phase;
        s->old_stereo = s->p.stereo_phase;
        s->smooth[2].initial = true;
    } else s->phase[1][0] = wrap(s->phase[1][0] + s->p.stereo_phase);
}
void retro_wobble_reset_smoothing(retro_wobble *s) {
    if (s && s->started) {
        for (unsigned i = 0; i < 6; ++i) s->smooth[i].initial = true;
        retro_wobble_shape_smooth_reset(&s->wave_smooth);
    }
}
void retro_wobble_reset(retro_wobble *s) {
    if (!s) return;
    for (unsigned c = 0; c < 2; ++c) {
        if (s->ring[c]) memset(s->ring[c], 0, s->capacity * sizeof(float));
        s->position[c] = 0;
    }
    for (unsigned i = 0; i < 6; ++i) s->smooth[i] = (smoother){.initial = true};
    retro_wobble_shape_smooth_reset(&s->wave_smooth);
    s->transport_frames = 0;
    s->started = s->depth_active = s->skip = false;
    s->silence_remaining = -1; s->draining = s->zero_input = false;
    s->enable_changed = true;
    s->fade = 0; s->disable_count = s->v2_controls ? 10 : 0; s->remaining = 0;
    s->old_stereo = s->old_noise = s->old_bias = s->old_mix = s->old_gain = 0;
    retro_wobble_reset_phase(s);
}
int retro_wobble_prepare(retro_wobble *s, float sample_rate) {
    if (!s || !isfinite(sample_rate) || sample_rate < 1000 || sample_rate > 1536000) return 0;
    unsigned length = 2 * (unsigned)(sample_rate * 0.02f) + 1;
    unsigned capacity = 2;
    while (capacity < length + 4) capacity *= 2;
    float *left = calloc(capacity, sizeof(float)), *right = calloc(capacity, sizeof(float));
    if (!left || !right) { free(left); free(right); return 0; }
    free(s->ring[0]); free(s->ring[1]); s->ring[0] = left; s->ring[1] = right;
    s->sample_rate = sample_rate; s->inverse_rate = 1.0f / sample_rate;
    s->length = length; s->capacity = capacity; s->mask = capacity - 1;
    s->pole = expf((10.0f / sample_rate) * -6.2831855f); s->feed = 1.0f - s->pole;
    s->max_step = ((sample_rate * 4.999999873689376e-06f) * 0.015625f) * 16384.0f;
    s->smooth_feed = 1.0f - expf((-3.1415927f * s->max_step) / 0.001f);
    s->fade_length = (int)((sample_rate * 0.5f) * 0.015625f);
    retro_wobble_shape_smooth_prepare(&s->wave_smooth, sample_rate);
    retro_wobble_reset(s);
    return 1;
}
static void restart_fade(retro_wobble *s) {
    s->fade = (s->depth != 0 ? -1 : 1) * s->fade_length;
    if (s->depth != 0) s->old_noise = s->old_bias = 0;
}
static void controls(retro_wobble *s) {
    if (s->enable_changed) {
        if (!s->v2_controls) s->disable_count = s->p.enable < 0.5f ? 10 : 0;
        s->enable_changed = false;
    }
    s->remaining = 64; s->zero_input = false;
    s->skip = s->p.enable < 0.5f && s->disable_count < 1;
    if (s->skip) { s->started = false; return; }
    if (s->v2_controls) {
        s->v2_enable_before = s->disable_count;
        if (s->p.enable < .5f) --s->disable_count;
        else if (s->disable_count < 10) ++s->disable_count;
        s->v2_enable_after = s->disable_count;
    }
    waveform_controls(s);
    s->depth = smooth_value(s, 0, retro_scale_fit3(s->p.wow_depth, 0, s->v2_controls ? .6f : .8f, s->v2_controls ? .12f : .4f));
    s->depth2 = smooth_value(s, 1, retro_scale_fit3(s->p.flutter_depth, 0, s->v2_controls ? .15f : .2f, s->v2_controls ? .03f : .1f));
    s->scale = smooth_value(s, 3, s->p.noise_scale);
    if (!s->started) {
        s->started = true;
        if (s->v2_controls) retro_wobble_reset_smoothing(s);
        retro_wobble_reset_phase(s);
        restart_fade(s);
    }
    if ((s->depth != 0) != s->depth_active && s->fade == 0) restart_fade(s);
    /* Native context activity is supplied explicitly; this does not infer a
     * silence threshold or buffer-dependent detector from sample values. */
    if (s->v2_controls) {
        if (!s->input_silent) {
            if (s->draining) {
                retro_wobble_reset_smoothing(s);
                restart_fade(s);
            }
            s->silence_remaining = -1; s->draining = false;
        } else {
            if (s->silence_remaining < 0)
                s->silence_remaining = s->depth == 0 ? 0 : (int)s->length;
            if (!s->silence_remaining) { s->skip = true; return; }
            s->silence_remaining = s->silence_remaining > 64 ? s->silence_remaining - 64 : 0;
            s->draining = s->zero_input = true;
        }
    }
    s->rate[0] = s->inverse_rate * retro_scale_fit3(s->p.wow_rate, 0.1f, 4, 1);
    s->rate[1] = s->inverse_rate * retro_scale_fit3(s->p.flutter_rate, 6, 20, 10);
    sync_controls(s);
    float stereo = smooth_value(s, 2, s->p.stereo_phase);
    if (stereo != s->old_stereo) {
        if (s->v2_controls) s->v2_stereo_offset = wrap(stereo);
        else s->phase[1][0] = wrap(stereo == 0 ? s->phase[0][0] :
            (stereo - s->old_stereo) * 0.5f + s->phase[1][0]);
        s->old_stereo = stereo;
    }
    float noise = s->p.lfo_noise * s->scale, ramp = 1;
    if (s->fade) {
        int numerator;
        if (s->fade > 0) numerator = --s->fade;
        else { numerator = s->fade + s->fade_length; ++s->fade; }
        ramp = (float)numerator / (float)s->fade_length;
        noise *= ramp;
    }
    float maximum_depth = s->v2_controls ? .6f : .8f;
    float bias = ((maximum_depth - s->depth) * 0.5f) * ramp * s->scale;
    s->mix = smooth_value(s, 4, s->p.mix);
    float activity = smooth_value(s, 5, s->depth + s->depth2 > 0 ? 1 : 0);
    /* Native scales the fixed-point boost cell after applying the 3 dB factor. */
    float gain_db, gain_base;
    if (s->mix >= 0.5f) {
        gain_base = s->v2_controls ? 3.0f * activity :
            (3.0f * s->smooth[5].value) * 6.103515625e-05f;
        gain_db = (s->mix + s->mix + -1.0f) * (0.0f - gain_base);
    } else {
        gain_db = s->v2_controls ? (s->mix + s->mix) * (3.0f * activity) + 0 :
            (((s->mix + s->mix) * 3.0f) * s->smooth[5].value) * 6.103515625e-05f;
        gain_base = 0;
    }
    s->gain = (float)pow(10.0, (double)(gain_base + gain_db) / 20.0);
    s->noise = noise; s->bias = bias;
    s->noise_delta = (s->old_noise - noise) * 0.015625f;
    s->bias_delta = (s->old_bias - bias) * 0.015625f;
    s->mix_delta = (s->old_mix - s->mix) * 0.015625f;
    s->gain_delta = (s->old_gain - s->gain) * 0.015625f;
    s->block_disable = s->disable_count;
    if (!s->v2_controls && s->disable_count > 0) --s->disable_count;
    s->old_noise = noise; s->old_bias = bias; s->old_mix = s->mix; s->old_gain = s->gain;
    s->depth_active = s->depth != 0;
}
static float interpolate(retro_wobble *s, unsigned c, float delay, bool linear) {
    unsigned integer = (unsigned)delay, at = s->position[c] - integer;
    float t = delay - (float)integer;
    float b = s->ring[c][at & s->mask], d = s->ring[c][(at - 1) & s->mask];
    if (linear || delay < 1) return t * (d - b) + b;
    float a = s->ring[c][(at + 1) & s->mask], e = s->ring[c][(at - 2) & s->mask];
    float q = ((b * -5.0f + (a + a)) + d * 4.0f) - e;
    float p = ((e - d * 3.0f) + b * 3.0f) - a;
    float y = (p * t + q) * t + (d - a);
    return y * (t * 0.5f) + b;
}
void retro_wobble_process(retro_wobble *s, const float *left, const float *right,
                          float *out_left, float *out_right, size_t frames) {
    if (!s || !s->ring[0] || !left || !right || !out_left || !out_right) return;
    for (size_t i = 0; i < frames; ++i) {
        if (!s->remaining) controls(s);
        float input[2] = {isfinite(left[i]) ? left[i] : 0, isfinite(right[i]) ? right[i] : 0};
        float output[2];
        if (s->zero_input) input[0] = input[1] = 0;
        if (s->skip) { output[0] = input[0]; output[1] = input[1]; }
        else {
            float reverse = (float)(s->remaining - 1);
            float maximum_depth = s->v2_controls ? .6f : .8f;
            float noise = 0, bias = 0;
            if ((s->scale != 0 && s->depth != 0) || s->fade != 0) {
                noise = s->noise_delta * reverse + s->noise;
                bias = reverse * s->bias_delta + s->bias + (s->depth + maximum_depth) * noise;
            }
            float mix = reverse * s->mix_delta + s->mix;
            float gain = reverse * s->gain_delta + s->gain;
            for (unsigned c = 0; c < 2; ++c) {
                float wow = wave_sample(s, c, 0);
                s->phase[c][0] = wrap(s->rate[0] + s->phase[c][0]);
                float flutter = wave_sample(s, c, 1);
                s->phase[c][1] = wrap(s->rate[1] + s->phase[c][1]);
                float unipolar = clamp((wow + 1.0f) * 0.5f * s->depth + bias, 0, maximum_depth);
                unipolar = clamp((flutter + 1.0f) * 0.5f * s->depth2 + unipolar, 0, 1);
                float target = unipolar * (float)s->length + ((s->depth != 0 || s->depth2 != 0) ? 1 : 0);
                volatile float rounded = s->pole * s->filtered_delay[c] + target * s->feed + 0.0001f;
                float delay = rounded + -0.0001f;
                s->filtered_delay[c] = delay;
                s->position[c] = (s->position[c] + 1) & s->mask;
                s->ring[c][s->position[c]] = input[c];
                if (s->v2_controls && s->v2_enable_before != s->v2_enable_after) {
                    float gate = ((float)(s->v2_enable_before - s->v2_enable_after) / 10.0f) *
                        0.015625f * reverse + (float)s->v2_enable_after / 10.0f;
                    float blend = mix * gate;
                    float level = (gain - 1.0f) * gate + 1.0f;
                    output[c] = (interpolate(s, c, delay, true) * blend + input[c] * (1.0f - blend)) * level;
                } else if (!s->v2_controls && s->block_disable > 0) {
                    float low = (float)(s->block_disable - 1) / 10.0f;
                    float high = (float)s->block_disable / 10.0f;
                    float blend = ((high - low) * (float)s->remaining * 0.015625f + low) *
                        (s->mix_delta * 64.0f + s->mix);
                    output[c] = (interpolate(s, c, delay, true) * blend + input[c] * (1.0f - blend)) * gain;
                } else if (s->mix_delta != 0) {
                    output[c] = (interpolate(s, c, delay, false) * mix + input[c] * (1.0f - mix)) * gain;
                } else {
                    output[c] = (interpolate(s, c, delay, false) * s->mix + input[c] * (1.0f - s->mix)) * s->gain;
                }
            }
        }
        out_left[i] = output[0]; out_right[i] = output[1]; --s->remaining;
        if (s->transport_enabled) ++s->transport_frames;
    }
}
