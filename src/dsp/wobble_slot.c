#include "wobble_slot.h"
#include "audio_activity.h"
#include <limits.h>
#include <math.h>
#include <stdlib.h>

rs_wobble_slot_params rs_wobble_slot_defaults(void) {
    return (rs_wobble_slot_params){
        .controls = {.magnitude = 1, .balance = .5f, .warp = .5f,
            .module_enabled = 1, .feedback_gate = 1},
        .mix = 1, .rate = {.2f, .294f}, .low_hz = 20, .high_hz = 20000,
        .shape = {1, 1}, .waveform = 1,
    };
}
rs_wobble_slot *rs_wobble_slot_create(void) {
    rs_wobble_slot *s = calloc(1, sizeof(*s));
    if (!s) return NULL;
    s->dsp = retro_wobble_create();
    if (!s->dsp) { free(s); return NULL; }
    s->params = rs_wobble_slot_defaults();
    (void)retro_wobble_set_v2_controls(s->dsp, 1);
    return s;
}
void rs_wobble_slot_destroy(rs_wobble_slot *s) {
    if (s) { retro_wobble_destroy(s->dsp); free(s); }
}
static void apply_targets(rs_wobble_slot *s) {
    const rs_wobble_slot_params *p = &s->params;
    rs_wobble_flux_v2_targets target;
    (void)rs_wobble_flux_v2_apply(&s->bank, &p->controls, &target);
    retro_wobble_params params = {
        .wow_depth = target.depth_normalized[0], .flutter_depth = target.depth_normalized[1],
        .wow_rate = p->rate[0], .flutter_rate = p->rate[1], .stereo_phase = target.stereo_phase,
        .mix = p->mix, .lfo_noise = target.lfo_noise, .noise_scale = target.noise_scale,
        .enable = (float)target.dsp_enabled,
    };
    (void)retro_wobble_set(s->dsp, &params);
    retro_wobble_wave_params wave = {.shape = {p->shape[0], p->shape[1]}};
    for (unsigned c = 0; c < 2; ++c) for (unsigned i = 0; i < 2; ++i) {
        wave.warp[c][i] = fminf(.99f, fmaxf(.01f, target.warp[c]));
        wave.morph[c][i] = target.morph[c];
    }
    (void)retro_wobble_set_waveform(s->dsp, p->waveform ? &wave : NULL);
}
int rs_wobble_slot_set(rs_wobble_slot *s, const rs_wobble_slot_params *p) {
    float gains[6];
    if (!s || !p || !rs_wobble_flux_v2_gains(&p->controls, gains) ||
        !isfinite(p->mix) || p->mix < 0 || p->mix > 1 ||
        !isfinite(p->rate[0]) || p->rate[0] < 0 || p->rate[0] > 1 ||
        !isfinite(p->rate[1]) || p->rate[1] < 0 || p->rate[1] > 1 ||
        !isfinite(p->low_hz) || p->low_hz < 20 || p->low_hz > 20000 ||
        !isfinite(p->high_hz) || p->high_hz < 20 || p->high_hz > 20000 ||
        p->shape[0] > 11 || p->shape[1] > 11 || (p->waveform != 0 && p->waveform != 1))
        return 0;
    s->params = *p;
    return 1;
}
void rs_wobble_slot_reset(rs_wobble_slot *s) {
    if (!s) return;
    (void)rs_wobble_flux_v2_reset(&s->bank, s->seed_offset);
    if (s->sample_rate) {
        /* A rack full reset supplies deterministic initial filter flags as
         * well as zero history; it is stronger than native SoftResetAudio. */
        (void)retro_wobble_focus_prepare(&s->focus, s->sample_rate);
        (void)retro_wobble_focus_set(&s->focus, s->params.low_hz, s->params.high_hz);
        retro_wobble_focus_reset(&s->focus);
    }
    apply_targets(s);
    (void)retro_wobble_set_input_activity(s->dsp, 1);
    retro_wobble_reset(s->dsp);
    s->remaining = 0;
}
int rs_wobble_slot_prepare(rs_wobble_slot *s, float rate, int32_t offset) {
    if (!s || !isfinite(rate) || rate < 1000 || rate > 1536000 || offset < 0 || offset > INT_MAX - 20)
        return 0;
    if (!retro_wobble_prepare(s->dsp, rate)) return 0;
    s->sample_rate = rate; s->seed_offset = offset;
    rs_wobble_slot_reset(s);
    return 1;
}
int rs_wobble_slot_prime(rs_wobble_slot *s, int enabled) {
    if (!s || !s->sample_rate || s->remaining || (enabled != 0 && enabled != 1)) return 0;
    if (enabled) {
        float gains[6];
        if (!rs_wobble_flux_v2_gains(&s->params.controls, gains) ||
            !rs_wobble_flux_v2_tick(&s->bank, s->sample_rate, gains)) return 0;
    }
    apply_targets(s);
    return 1;
}
static void begin_batch(rs_wobble_slot *s) {
    float gains[6];
    (void)rs_wobble_flux_v2_gains(&s->params.controls, gains);
    (void)rs_wobble_flux_v2_tick(&s->bank, s->sample_rate, gains);
    apply_targets(s);
    (void)retro_wobble_focus_set(&s->focus, s->params.low_hz, s->params.high_hz);
    for (unsigned c = 0; c < 2; ++c) for (unsigned i = 0; i < 4; ++i) {
        retro_wobble_focus_leaf *v = &s->focus.leaf[c][i];
        s->process_leaf[c][i] = 0;
        if (v->bypass) { v->history = 0; continue; }
        v->current = (v->target - v->current) * s->focus.slew_feed + v->current;
        if (i < 2 ? v->current < 9.999999747378752e-06f : v->current > .9998999834060669f)
            v->bypass = 1;
        else s->process_leaf[c][i] = 1;
    }
    s->remaining = 64;
}
void rs_wobble_slot_process(rs_wobble_slot *s, float *left, float *right, size_t frames) {
    if (!s || !s->sample_rate || !left || !right) return;
    for (size_t j = 0; j < frames; ++j) {
        if (!s->remaining) begin_batch(s);
        float input[2] = {isfinite(left[j]) ? left[j] : 0, isfinite(right[j]) ? right[j] : 0};
        float band[2] = {input[0], input[1]};
        for (unsigned c = 0; c < 2; ++c) for (unsigned i = 0; i < 4; ++i)
            if (s->process_leaf[c][i]) {
                retro_wobble_focus_leaf *v = &s->focus.leaf[c][i];
                float x = band[c];
                v->history = (x - v->history) * v->current + v->history;
                band[c] = i < 2 ? x - v->history : v->history;
            }
        float remainder[2] = {input[0] - band[0], input[1] - band[1]};
        retro_wobble_process(s->dsp, band, band + 1, band, band + 1, 1);
        left[j] = band[0] + remainder[0]; right[j] = band[1] + remainder[1];
        if (!--s->remaining)
            for (unsigned c = 0; c < 2; ++c) for (unsigned i = 0; i < 4; ++i)
                if (s->process_leaf[c][i] && fabsf(s->focus.leaf[c][i].history) < 9.999999717180685e-10f)
                    s->focus.leaf[c][i].history = 0;
    }
}
int rs_wobble_slot_process_batch64(rs_wobble_slot *s, float left[64], float right[64], int input_active) {
    if (!s || !s->sample_rate || !left || !right || s->remaining ||
        (input_active != 0 && input_active != 1)) return -1;
    for (unsigned j = 0; j < 64; ++j) {
        if (!isfinite(left[j])) left[j] = 0;
        if (!isfinite(right[j])) right[j] = 0;
    }
    float gains[6];
    (void)rs_wobble_flux_v2_gains(&s->params.controls, gains);
    (void)rs_wobble_flux_v2_tick(&s->bank, s->sample_rate, gains);
    apply_targets(s);
    (void)retro_wobble_focus_set(&s->focus, s->params.low_hz, s->params.high_hz);
    float remainder[2][64];
    int band_active = retro_wobble_focus_process(&s->focus, left, right,
        remainder[0], remainder[1], input_active);
    if (band_active < 0) return -1;
    (void)retro_wobble_set_input_activity(s->dsp, band_active != 0);
    retro_wobble_process(s->dsp, left, right, left, right, 64);
    for (unsigned j = 0; j < 64; ++j) {
        left[j] += remainder[0][j];
        right[j] += remainder[1][j];
    }
    return rs_audio_activity64(left, right) != 0 ? 1 : 0;
}
