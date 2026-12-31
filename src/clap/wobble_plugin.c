#include <clap/clap.h>
#include "wobble.h"
#include "wobble_macro.h"
#include "wobble_flux_v2.h"
#ifndef RETRO_WOBBLE_NATIVE
#define RETRO_WOBBLE_NATIVE 0
#endif
#if RETRO_WOBBLE_NATIVE
#include "audio_activity.h"
#include "wobble_focus.h"
#endif
#include <math.h>
#include <stdatomic.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#if defined(__SSE__)
#include <xmmintrin.h>
#endif

_Static_assert(ATOMIC_INT_LOCK_FREE == 2, "Audio parameter publication requires lock-free integers");
_Static_assert(sizeof(float) == 4, "State format requires 32-bit floats");

enum { WOW_DEPTH, FLUTTER_DEPTH, WOW_RATE, FLUTTER_RATE, STEREO_PHASE, MIX,
       LFO_NOISE, NOISE_SCALE, ENABLE, BYPASS, CONTROL_MODE, AMOUNT, BALANCE,
       MAGNITUDE, FLUX, STEREO, WOW_SEED, FLUTTER_SEED, WAVE_MODE, WOW_SHAPE, FLUTTER_SHAPE, WARP, MORPH, RIGHT_WARP, RIGHT_MORPH, WOW_SYNC, FLUTTER_SYNC, WOW_PERIOD, FLUTTER_PERIOD, LATENCY_BEFORE,
#if RETRO_WOBBLE_NATIVE
       FOCUS_LOW, FOCUS_HIGH,
#endif
       PARAM_COUNT };
typedef struct { const char *name; float low, high, initial; } parameter;
static const parameter parameters[PARAM_COUNT] = {
    {"Wow Depth", 0, 1, 0.5f}, {"Flutter Depth", 0, 1, 0.5f},
    {"Wow Rate", 0, 1, 0.2f}, {"Flutter Rate", 0, 1, 0.294f},
    {"Stereo Phase", 0, 0.4f, 0}, {"Mix", 0, 1, 1},
    {"LFO Noise", -1, 1, 0}, {"Noise Scale", 0, 1, 0},
    {"Enable", 0, 1, 1}, {"Bypass", 0, 1, 0},
    {"Control Mode", 0, 2, RETRO_WOBBLE_NATIVE ? 2 : 0}, {"Amount", 0, 1, 0},
    {"Wow / Flutter Balance", 0, 1, 0.5f}, {"Magnitude", 0, 1, 1},
    {"Flux", 0, 1, 0}, {"Stereo", 0, 1, 0},
    {"Wow Flux Seed", 0, 65535, 0}, {"Flutter Flux Seed", 0, 65535, 1},
    {"Waveform Mode", 0, 1, 0}, {"Wow Shape", 0, 11, 1}, {"Flutter Shape", 0, 11, 1},
    {"Warp L", .01f, .99f, .5f}, {"Morph L", 0, 1, 0},
    {"Warp R", .01f, .99f, .5f}, {"Morph R", 0, 1, 0},
    {"Wow Tempo Sync", 0, 1, 0}, {"Flutter Tempo Sync", 0, 1, 0},
    {"Wow Note Period", .0625f, 6, 1}, {"Flutter Note Period", .01171875f, .125f, .03125f},
    {"Latency Before (samples)", 0, 10000000, 0},
#if RETRO_WOBBLE_NATIVE
    {"Focus Low (Hz)", 20, 20000, 20}, {"Focus High (Hz)", 20, 20000, 20000},
#endif
};
static const char *const shape_names[] = {"Sine", "Sine / Square", "Triangle", "Square",
    "Saw Up", "Saw Down", "3 Steps Up", "3 Steps Down", "4 Steps Up", "4 Steps Down",
    "6 Steps Up", "6 Steps Down"};
static const char *const control_modes[] = {"Direct", "Legacy Macro", "V2 Macro"};
static const char *const wave_modes[] = {"Legacy Sine", "Shapes"};
static const char *const features[] = {CLAP_PLUGIN_FEATURE_AUDIO_EFFECT,
    CLAP_PLUGIN_FEATURE_CHORUS, CLAP_PLUGIN_FEATURE_STEREO, NULL};
static const clap_plugin_descriptor_t descriptor = {
    .clap_version = CLAP_VERSION_INIT, .id = RETRO_WOBBLE_NATIVE ? "local.retro-study.wobble-native" : "local.retro-study.wobble",
    .name = RETRO_WOBBLE_NATIVE ? "Retro Study Wobble Native Batches" : "Retro Study Wobble", .vendor = "Retro Study", .url = "",
    .manual_url = "", .support_url = "", .version = RETRO_WOBBLE_NATIVE ? "0.1.0" : "0.5.1",
    .description = "Recovered Wobble study with opt-in six-generator V2 Macro and tempo sync. Original model/host lifecycle parity pending.",
    .features = features,
};
typedef struct {
    clap_plugin_t plugin;
    const clap_host_t *host;
    const clap_host_params_t *host_params;
    atomic_uint values[PARAM_COUNT];
    float applied[PARAM_COUNT];
    retro_wobble *dsp;
    rs_wobble_macro macro;
    rs_wobble_flux_v2 flux_v2;
    float sample_rate;
    uint32_t macro_remaining;
    bool active, processing;
    uint32_t max_frames;
    bool timeline_valid;
    double timeline_position, timeline_numerator;
    uint32_t timeline_offset;
#if RETRO_WOBBLE_NATIVE
    retro_wobble_focus focus;
    float batch_input[2][64], batch_output[2][64];
    unsigned batch_fill;
    bool batch_transport_valid;
    double batch_position, batch_numerator;
#endif
} instance;

static instance *self(const clap_plugin_t *plugin) { return plugin->plugin_data; }
static unsigned float_bits(float value) { unsigned bits; memcpy(&bits, &value, 4); return bits; }
static float bits_float(unsigned bits) { float value; memcpy(&value, &bits, 4); return value; }
static float value_at(const instance *s, unsigned index) {
    return bits_float(atomic_load_explicit(&s->values[index], memory_order_relaxed));
}
static bool stepped(unsigned i) { return i == BYPASS || i == ENABLE || i == CONTROL_MODE ||
    i == STEREO || i == WOW_SEED || i == FLUTTER_SEED || i == WAVE_MODE || i == WOW_SHAPE || i == FLUTTER_SHAPE || i == WOW_SYNC || i == FLUTTER_SYNC; }
static bool valid_value(unsigned i, double value) {
    return i < PARAM_COUNT && isfinite(value) && value >= parameters[i].low && value <= parameters[i].high
        && (!stepped(i) || value == floor(value));
}
static int index_for(clap_id id) { return id >= 2000 && id < 2000 + PARAM_COUNT ? (int)(id - 2000) : -1; }
static rs_wobble_flux_v2_controls v2_controls(const instance *s) {
    const float *v = s->applied;
    float warp = fminf(1.0f, fmaxf(0.0f, (v[WARP] - .01f) / .98f));
    return (rs_wobble_flux_v2_controls){.magnitude = v[MAGNITUDE], .flux = v[FLUX],
        .amount = v[AMOUNT], .balance = v[BALANCE], .warp = warp,
        .morph = v[MORPH], .module_enabled = (int)v[ENABLE], .stereo = (int)v[STEREO], .feedback_gate = 1};
}
static void apply_dsp_values(instance *s) {
    const float *v = s->applied;
    retro_wobble_params p = {.wow_depth = v[WOW_DEPTH], .flutter_depth = v[FLUTTER_DEPTH],
        .wow_rate = v[WOW_RATE], .flutter_rate = v[FLUTTER_RATE], .stereo_phase = v[STEREO_PHASE],
        .mix = v[MIX], .lfo_noise = v[LFO_NOISE], .noise_scale = v[NOISE_SCALE], .enable = v[ENABLE]};
    bool v2 = v[CONTROL_MODE] == 2;
    rs_wobble_flux_v2_targets target = {0};
    (void)retro_wobble_set_v2_controls(s->dsp, v2);
    if (v2) {
        rs_wobble_flux_v2_controls controls = v2_controls(s);
        (void)rs_wobble_flux_v2_apply(&s->flux_v2, &controls, &target);
        p.wow_depth = target.depth_normalized[0]; p.flutter_depth = target.depth_normalized[1];
        p.lfo_noise = target.lfo_noise; p.noise_scale = target.noise_scale;
        p.stereo_phase = target.stereo_phase; p.enable = (float)target.dsp_enabled;
    } else if (v[CONTROL_MODE] >= 0.5f)
        rs_wobble_macro_apply(&s->macro, v[MAGNITUDE], v[FLUX], v[AMOUNT],
                              v[BALANCE], v[STEREO], &p);
    (void)retro_wobble_set(s->dsp, &p);
    if (v[WAVE_MODE] != 0) {
        retro_wobble_wave_params wave = {.shape={(unsigned)v[WOW_SHAPE], (unsigned)v[FLUTTER_SHAPE]},
            .warp={{v[WARP],v[WARP]},{v[RIGHT_WARP],v[RIGHT_WARP]}},
            .morph={{v[MORPH],v[MORPH]},{v[RIGHT_MORPH],v[RIGHT_MORPH]}}};
        if (v2) for (unsigned c = 0; c < 2; ++c)
            for (unsigned l = 0; l < 2; ++l) {
                wave.warp[c][l] = fminf(.99f, fmaxf(.01f, target.warp[c]));
                wave.morph[c][l] = target.morph[c];
            }
        (void)retro_wobble_set_waveform(s->dsp, &wave);
    } else {
        (void)retro_wobble_set_waveform(s->dsp, NULL);
    }
}
static void reset_macro(instance *s) {
    rs_wobble_macro_reset(&s->macro, (int32_t)s->applied[WOW_SEED], (int32_t)s->applied[FLUTTER_SEED]);
    (void)rs_wobble_flux_v2_reset(&s->flux_v2, 0);
    s->macro_remaining = 0;
}
static void apply_values(instance *s) {
    float v[PARAM_COUNT];
    for (unsigned i = 0; i < PARAM_COUNT; ++i) v[i] = value_at(s, i);
    if (!memcmp(v, s->applied, sizeof(v))) return;
    bool seed_changed = v[WOW_SEED] != s->applied[WOW_SEED] || v[FLUTTER_SEED] != s->applied[FLUTTER_SEED];
    bool v2_changed = (v[CONTROL_MODE] == 2) != (s->applied[CONTROL_MODE] == 2);
    memcpy(s->applied, v, sizeof(v));
    if (v2_changed || (seed_changed && v[CONTROL_MODE] != 2)) reset_macro(s);
    if (v2_changed) retro_wobble_reset(s->dsp);
    apply_dsp_values(s);
}
static bool CLAP_ABI plugin_init(const clap_plugin_t *plugin) {
    instance *s = self(plugin);
    s->host_params = s->host->get_extension(s->host, CLAP_EXT_PARAMS);
    return true;
}
static void CLAP_ABI destroy(const clap_plugin_t *plugin) {
    instance *s = self(plugin); retro_wobble_destroy(s->dsp); free(s);
}
static bool CLAP_ABI activate(const clap_plugin_t *plugin, double rate, uint32_t min_frames, uint32_t max_frames) {
    instance *s = self(plugin);
    if (s->active || !isfinite(rate) || rate < 1000 || rate > 1536000 ||
        min_frames < 1 || min_frames > max_frames || max_frames > INT32_MAX) return false;
    apply_values(s); reset_macro(s); apply_dsp_values(s);
    if (!retro_wobble_prepare(s->dsp, (float)rate)) return false;
    s->sample_rate = (float)rate;
#if RETRO_WOBBLE_NATIVE
    if (!retro_wobble_focus_prepare(&s->focus, (float)rate)) return false;
    (void)retro_wobble_focus_set(&s->focus, s->applied[FOCUS_LOW], s->applied[FOCUS_HIGH]);
    retro_wobble_focus_reset(&s->focus);
    s->batch_fill = 0;
    memset(s->batch_output, 0, sizeof(s->batch_output));
#endif
    s->active = true; s->max_frames = max_frames;
    return true;
}
static void CLAP_ABI deactivate(const clap_plugin_t *plugin) { self(plugin)->active = false; }
static bool CLAP_ABI start(const clap_plugin_t *plugin) {
    instance *s = self(plugin);
    if (!s->active || s->processing) return false;
    s->processing = true; return true;
}
static void CLAP_ABI stop(const clap_plugin_t *plugin) { self(plugin)->processing = false; }
static void CLAP_ABI reset(const clap_plugin_t *plugin) {
    instance *s = self(plugin); apply_values(s); reset_macro(s); apply_dsp_values(s); retro_wobble_reset(s->dsp);
#if RETRO_WOBBLE_NATIVE
    (void)retro_wobble_focus_set(&s->focus, s->applied[FOCUS_LOW], s->applied[FOCUS_HIGH]);
    retro_wobble_focus_reset(&s->focus);
    s->batch_fill = 0;
    memset(s->batch_output, 0, sizeof(s->batch_output));
#endif
}
static void accept_event(instance *s, const clap_event_header_t *header) {
    if (!header || header->space_id != CLAP_CORE_EVENT_SPACE_ID || header->type != CLAP_EVENT_PARAM_VALUE ||
        header->size < sizeof(clap_event_param_value_t)) return;
    const clap_event_param_value_t *event = (const clap_event_param_value_t *)header;
    int i = index_for(event->param_id);
    if (i < 0 || event->note_id != -1 || event->port_index != -1 || event->channel != -1 || event->key != -1 ||
        !valid_value((unsigned)i, event->value)) return;
    atomic_store_explicit(&s->values[i], float_bits((float)event->value), memory_order_relaxed);
}
static void transport_event(instance *s, const clap_event_transport_t *t, uint32_t offset) {
    s->timeline_valid = t && (t->flags & CLAP_TRANSPORT_HAS_TEMPO) &&
        (t->flags & CLAP_TRANSPORT_HAS_BEATS_TIMELINE) &&
        (t->flags & CLAP_TRANSPORT_IS_PLAYING) &&
        isfinite(t->tempo) && t->tempo >= 24 && t->tempo <= 3840 && t->tempo_inc == 0;
    s->timeline_offset = offset;
    if (s->timeline_valid) {
        s->timeline_position = (double)t->song_pos_beats / (double)CLAP_BEATTIME_FACTOR / 4;
        s->timeline_numerator = t->tempo / 240;
    }
}
#if RETRO_WOBBLE_NATIVE
/* The original engine renders a pending full input batch before consuming the
 * next input sample. The output buffer starts zero, giving 64 frames latency. */
static void render_native_batch(instance *s) {
    const float *v = s->applied;
    float raw[2][64], remainder[2][64];
    memcpy(raw, s->batch_input, sizeof(raw));
    int activity = rs_audio_activity64(raw[0], raw[1]) != 0;
    (void)retro_wobble_focus_set(&s->focus, v[FOCUS_LOW], v[FOCUS_HIGH]);
    activity = retro_wobble_focus_process(&s->focus, s->batch_input[0], s->batch_input[1],
        remainder[0], remainder[1], activity);
    if (v[CONTROL_MODE] == 2) {
        rs_wobble_flux_v2_controls controls = v2_controls(s);
        float gains[6];
        if (rs_wobble_flux_v2_gains(&controls, gains))
            (void)rs_wobble_flux_v2_tick(&s->flux_v2, s->sample_rate, gains);
    } else if (v[CONTROL_MODE] == 1)
        rs_wobble_macro_tick(&s->macro, s->sample_rate, v[MAGNITUDE], v[FLUX], v[AMOUNT]);
    apply_dsp_values(s);
    (void)retro_wobble_set_input_activity(s->dsp, activity != 0);
    unsigned layers = (v[WOW_SYNC] != 0 ? 1u : 0u) | (v[FLUTTER_SYNC] != 0 ? 2u : 0u);
    if (layers && s->batch_transport_valid) {
        retro_wobble_transport transport = {.layers = layers,
            .note_period = {v[WOW_PERIOD], v[FLUTTER_PERIOD]}, .latency_samples = v[LATENCY_BEFORE],
            .position = s->batch_position, .numerator = s->batch_numerator};
        (void)retro_wobble_set_transport(s->dsp, &transport);
    } else (void)retro_wobble_set_transport(s->dsp, NULL);
    retro_wobble_process(s->dsp, s->batch_input[0], s->batch_input[1],
        s->batch_output[0], s->batch_output[1], 64);
    for (unsigned c = 0; c < 2; ++c) for (unsigned i = 0; i < 64; ++i)
        s->batch_output[c][i] = v[BYPASS] != 0 ? raw[c][i] : s->batch_output[c][i] + remainder[c][i];
}
static void process_native_range(instance *s, const clap_process_t *p, uint32_t first, uint32_t last) {
    float **in = p->audio_inputs[0].data32, **out = p->audio_outputs[0].data32;
    for (uint32_t i = first; i < last; ++i) {
        if (s->batch_fill == 64) { render_native_batch(s); s->batch_fill = 0; }
        if (!s->batch_fill) {
            s->batch_transport_valid = s->timeline_valid;
            s->batch_numerator = s->timeline_numerator;
            s->batch_position = s->timeline_position + (double)(i - s->timeline_offset) *
                (s->timeline_numerator * (double)(1.0f / s->sample_rate));
        }
        float left = in[0][i], right = in[1][i];
        s->batch_input[0][s->batch_fill] = isfinite(left) ? left : 0;
        s->batch_input[1][s->batch_fill] = isfinite(right) ? right : 0;
        out[0][i] = s->batch_output[0][s->batch_fill];
        out[1][i] = s->batch_output[1][s->batch_fill];
        ++s->batch_fill;
    }
}
#endif
static void process_range(instance *s, const clap_process_t *p, uint32_t first, uint32_t last) {
#if RETRO_WOBBLE_NATIVE
    process_native_range(s, p, first, last);
    return;
#endif
    if (first == last) return;
    float **in = p->audio_inputs[0].data32, **out = p->audio_outputs[0].data32;
    if (s->applied[BYPASS] >= 0.5f) {
        for (unsigned c = 0; c < 2; ++c)
            if (in[c] != out[c]) memmove(out[c] + first, in[c] + first, (last - first) * sizeof(float));
        return;
    }
    unsigned layers = (s->applied[WOW_SYNC] >= .5f ? 1u : 0u) |
        (s->applied[FLUTTER_SYNC] >= .5f ? 2u : 0u);
    if (layers && s->timeline_valid) {
        retro_wobble_transport transport = {.layers = layers,
            .note_period = {s->applied[WOW_PERIOD], s->applied[FLUTTER_PERIOD]},
            .latency_samples = s->applied[LATENCY_BEFORE],
            .numerator = s->timeline_numerator,
            .position = s->timeline_position + (double)(first - s->timeline_offset) *
                (s->timeline_numerator * (double)(1.0f / s->sample_rate))};
        (void)retro_wobble_set_transport(s->dsp, &transport);
    } else (void)retro_wobble_set_transport(s->dsp, NULL);
    bool macro = s->applied[CONTROL_MODE] >= 0.5f;
    while (first < last) {
        uint32_t count = last - first;
        if (macro) {
            if (!s->macro_remaining) {
                if (s->applied[CONTROL_MODE] == 2) {
                    rs_wobble_flux_v2_controls controls = v2_controls(s);
                    float gains[6];
                    if (rs_wobble_flux_v2_gains(&controls, gains))
                        (void)rs_wobble_flux_v2_tick(&s->flux_v2, s->sample_rate, gains);
                } else rs_wobble_macro_tick(&s->macro, s->sample_rate,
                    s->applied[MAGNITUDE], s->applied[FLUX], s->applied[AMOUNT]);
                apply_dsp_values(s); s->macro_remaining = 64;
            }
            if (count > s->macro_remaining) count = s->macro_remaining;
        }
        retro_wobble_process(s->dsp, in[0] + first, in[1] + first,
                             out[0] + first, out[1] + first, count);
        if (macro) s->macro_remaining -= count;
        first += count;
    }
}
static clap_process_status CLAP_ABI process(const clap_plugin_t *plugin, const clap_process_t *p) {
    instance *s = self(plugin);
    if (!s->processing || !p || p->frames_count > s->max_frames || p->audio_inputs_count != 1 ||
        p->audio_outputs_count != 1 || !p->audio_inputs || !p->audio_outputs ||
        p->audio_inputs[0].channel_count != 2 || p->audio_outputs[0].channel_count != 2 ||
        !p->audio_inputs[0].data32 || !p->audio_outputs[0].data32 ||
        !p->audio_inputs[0].data32[0] || !p->audio_inputs[0].data32[1] ||
        !p->audio_outputs[0].data32[0] || !p->audio_outputs[0].data32[1]) return CLAP_PROCESS_ERROR;
    /* Keep subnormal buffers from causing realtime CPU spikes. Restore the
       host's floating-point control state before returning. */
#if defined(__SSE__)
    unsigned previous_mxcsr = _mm_getcsr();
    _mm_setcsr(previous_mxcsr | 0x8040u);
#endif
    transport_event(s, p->transport, 0);
    apply_values(s);
    uint32_t cursor = 0, count = p->in_events ? p->in_events->size(p->in_events) : 0;
    for (uint32_t i = 0; i < count; ++i) {
        const clap_event_header_t *e = p->in_events->get(p->in_events, i);
        if (!e || e->time < cursor || e->time > p->frames_count) continue;
        if (e->time > cursor) {
            apply_values(s); process_range(s, p, cursor, e->time); cursor = e->time;
        }
        if (e->space_id == CLAP_CORE_EVENT_SPACE_ID && e->type == CLAP_EVENT_TRANSPORT &&
            e->size >= sizeof(clap_event_transport_t))
            transport_event(s, (const clap_event_transport_t *)e, e->time);
        else accept_event(s, e);
    }
    apply_values(s);
    process_range(s, p, cursor, p->frames_count);
    p->audio_outputs[0].constant_mask = 0;
#if defined(__SSE__)
    _mm_setcsr(previous_mxcsr);
#endif
    return CLAP_PROCESS_CONTINUE;
}
static uint32_t CLAP_ABI port_count(const clap_plugin_t *p, bool input) { (void)p; (void)input; return 1; }
static bool CLAP_ABI port_info(const clap_plugin_t *p, uint32_t index, bool input, clap_audio_port_info_t *info) {
    (void)p;
    if (index != 0 || !info) return false;
    memset(info, 0, sizeof(*info));
    info->id = 0; info->channel_count = 2; info->flags = CLAP_AUDIO_PORT_IS_MAIN;
    info->port_type = CLAP_PORT_STEREO; info->in_place_pair = 0;
    snprintf(info->name, sizeof(info->name), "%s", input ? "Stereo In" : "Stereo Out");
    return true;
}
static uint32_t CLAP_ABI param_count(const clap_plugin_t *p) { (void)p; return PARAM_COUNT; }
static bool CLAP_ABI param_info(const clap_plugin_t *p, uint32_t index, clap_param_info_t *info) {
    (void)p;
    if (index >= PARAM_COUNT || !info) return false;
    memset(info, 0, sizeof(*info)); info->id = 2000 + index;
    info->flags = CLAP_PARAM_IS_AUTOMATABLE;
    if (stepped(index)) info->flags |= CLAP_PARAM_IS_STEPPED;
    if (index == BYPASS) info->flags |= CLAP_PARAM_IS_BYPASS;
    info->min_value = parameters[index].low; info->max_value = parameters[index].high;
    info->default_value = parameters[index].initial;
    snprintf(info->name, sizeof(info->name), "%s", parameters[index].name);
    snprintf(info->module, sizeof(info->module), "%s", "Wobble");
    return true;
}
static bool CLAP_ABI param_value(const clap_plugin_t *p, clap_id id, double *value) {
    int i = index_for(id); if (i < 0 || !value) return false;
    *value = value_at(self(p), (unsigned)i); return true;
}
static bool CLAP_ABI param_text(const clap_plugin_t *p, clap_id id, double value, char *text, uint32_t capacity) {
    (void)p; int i = index_for(id);
    if (i < 0 || !text || capacity == 0 || !isfinite(value) ||
        value < parameters[i].low || value > parameters[i].high) return false;
    int n;
    if (i == CONTROL_MODE) {
        if (!valid_value((unsigned)i, value)) return false;
        n = snprintf(text, capacity, "%s", control_modes[(unsigned)value]);
    } else if (i == WAVE_MODE || i == WOW_SHAPE || i == FLUTTER_SHAPE) {
        if (!valid_value((unsigned)i, value)) return false;
        const char *name = i == WAVE_MODE ? wave_modes[(unsigned)value] : shape_names[(unsigned)value];
        n = snprintf(text, capacity, "%s", name);
    } else n = snprintf(text, capacity, "%.9g", value);
    return n >= 0 && (uint32_t)n < capacity;
}
static bool CLAP_ABI param_parse(const clap_plugin_t *p, clap_id id, const char *text, double *value) {
    (void)p; int i = index_for(id);
    if (i < 0 || !text || !value) return false;
    if (i == CONTROL_MODE) for (unsigned j = 0; j < 3; ++j)
        if (!strcmp(text, control_modes[j])) { *value = j; return true; }
    if (i == WAVE_MODE || i == WOW_SHAPE || i == FLUTTER_SHAPE) {
        unsigned count = i == WAVE_MODE ? 2 : 12;
        const char *const *names = i == WAVE_MODE ? wave_modes : shape_names;
        for (unsigned j = 0; j < count; ++j)
            if (!strcmp(text, names[j])) { *value = j; return true; }
    }
    char *end; double parsed = strtod(text, &end);
    float rounded = (float)parsed;
    if (end == text || *end || !isfinite(parsed) || !isfinite(rounded) ||
        rounded < parameters[i].low || rounded > parameters[i].high) return false;
    if ((i == CONTROL_MODE || i == WAVE_MODE || i == WOW_SHAPE || i == FLUTTER_SHAPE) &&
        !valid_value((unsigned)i, parsed)) return false;
    *value = parsed < parameters[i].low ? parameters[i].low :
        parsed > parameters[i].high ? parameters[i].high : parsed;
    return true;
}
static void CLAP_ABI param_flush(const clap_plugin_t *p, const clap_input_events_t *in, const clap_output_events_t *out) {
    (void)out; instance *s = self(p);
    if (in) for (uint32_t i = 0, n = in->size(in); i < n; ++i) accept_event(s, in->get(in, i));
    apply_values(s);
}
static void encode32(unsigned char *out, uint32_t value) {
    for (unsigned i = 0; i < 4; ++i) out[i] = (unsigned char)(value >> (i * 8));
}
static uint32_t decode32(const unsigned char *in) {
    return (uint32_t)in[0] | (uint32_t)in[1] << 8 | (uint32_t)in[2] << 16 | (uint32_t)in[3] << 24;
}
enum { STATE_SIZE = 12 + PARAM_COUNT * 8 };
static bool CLAP_ABI save_state(const clap_plugin_t *p, const clap_ostream_t *stream) {
    unsigned char data[STATE_SIZE]; memcpy(data, "RSWB", 4);
    encode32(data + 4, RETRO_WOBBLE_NATIVE ? 6 : 5); encode32(data + 8, PARAM_COUNT);
    for (unsigned i = 0; i < PARAM_COUNT; ++i) {
        encode32(data + 12 + i * 8, 2000 + i);
        encode32(data + 16 + i * 8, float_bits(value_at(self(p), i)));
    }
    size_t offset = 0;
    while (offset < sizeof(data)) {
        int64_t n = stream->write(stream, data + offset, sizeof(data) - offset);
        if (n <= 0 || (uint64_t)n > sizeof(data) - offset) return false;
        offset += (size_t)n;
    }
    return true;
}
static bool CLAP_ABI load_state(const clap_plugin_t *p, const clap_istream_t *stream) {
    unsigned char data[STATE_SIZE]; size_t offset = 0;
    while (offset < 12) {
        int64_t n = stream->read(stream, data + offset, 12 - offset);
        if (n <= 0 || (uint64_t)n > 12 - offset) return false;
        offset += (size_t)n;
    }
    uint32_t version = decode32(data + 4), count = decode32(data + 8);
    if (memcmp(data, "RSWB", 4) || !((version == 1 && count == 10) || (version == 2 && count == 18) || (version == 3 && count == 25) || (version == 4 && count == 30) || (version == 5 && count == 30) || (RETRO_WOBBLE_NATIVE && version == 6 && count == PARAM_COUNT))) return false;
    size_t size = 12 + count * 8;
    while (offset < size) {
        int64_t n = stream->read(stream, data + offset, size - offset);
        if (n <= 0 || (uint64_t)n > size - offset) return false;
        offset += (size_t)n;
    }
    float values[PARAM_COUNT];
    for (unsigned i = 0; i < PARAM_COUNT; ++i) values[i] = parameters[i].initial;
    for (unsigned i = 0; i < count; ++i) {
        if (decode32(data + 12 + i * 8) != 2000 + i) return false;
        values[i] = bits_float(decode32(data + 16 + i * 8));
        if (!valid_value(i, values[i])) return false;
    }
    if (version < 5 && values[CONTROL_MODE] > 1) return false;
    instance *s = self(p);
    for (unsigned i = 0; i < PARAM_COUNT; ++i)
        atomic_store_explicit(&s->values[i], float_bits(values[i]), memory_order_relaxed);
    /* Audio state is touched only by process/flush/activate/reset. */
    if (s->host_params) s->host_params->rescan(s->host, CLAP_PARAM_RESCAN_VALUES);
    return true;
}
static uint32_t CLAP_ABI latency(const clap_plugin_t *p) { (void)p; return RETRO_WOBBLE_NATIVE ? 64 : 0; }
static const clap_plugin_params_t params_ext = {param_count, param_info, param_value, param_text, param_parse, param_flush};
static const clap_plugin_audio_ports_t ports_ext = {port_count, port_info};
static const clap_plugin_state_t state_ext = {save_state, load_state};
static const clap_plugin_latency_t latency_ext = {latency};
static const void *CLAP_ABI extension(const clap_plugin_t *p, const char *id) {
    (void)p;
    if (!strcmp(id, CLAP_EXT_PARAMS)) return &params_ext;
    if (!strcmp(id, CLAP_EXT_AUDIO_PORTS)) return &ports_ext;
    if (!strcmp(id, CLAP_EXT_STATE)) return &state_ext;
    if (!strcmp(id, CLAP_EXT_LATENCY)) return &latency_ext;
    return NULL;
}
static void CLAP_ABI on_main(const clap_plugin_t *p) { (void)p; }
static uint32_t CLAP_ABI factory_count(const clap_plugin_factory_t *f) { (void)f; return 1; }
static const clap_plugin_descriptor_t *CLAP_ABI factory_descriptor(const clap_plugin_factory_t *f, uint32_t index) {
    (void)f; return index == 0 ? &descriptor : NULL;
}
static const clap_plugin_t *CLAP_ABI factory_create(const clap_plugin_factory_t *f, const clap_host_t *host, const char *id) {
    (void)f;
    if (!host || !clap_version_is_compatible(host->clap_version) || !id || strcmp(id, descriptor.id)) return NULL;
    instance *s = calloc(1, sizeof(*s)); if (!s) return NULL;
    s->host = host; s->dsp = retro_wobble_create();
    if (!s->dsp) { free(s); return NULL; }
    for (unsigned i = 0; i < PARAM_COUNT; ++i) {
        atomic_init(&s->values[i], float_bits(parameters[i].initial)); s->applied[i] = parameters[i].initial;
    }
    reset_macro(s); apply_dsp_values(s);
    s->plugin = (clap_plugin_t){.desc = &descriptor, .plugin_data = s, .init = plugin_init,
        .destroy = destroy, .activate = activate, .deactivate = deactivate, .start_processing = start,
        .stop_processing = stop, .reset = reset, .process = process, .get_extension = extension, .on_main_thread = on_main};
    return &s->plugin;
}
static const clap_plugin_factory_t factory = {factory_count, factory_descriptor, factory_create};
static bool CLAP_ABI entry_init(const char *path) { (void)path; return true; }
static void CLAP_ABI entry_deinit(void) {}
static const void *CLAP_ABI get_factory(const char *id) { return !strcmp(id, CLAP_PLUGIN_FACTORY_ID) ? &factory : NULL; }
CLAP_EXPORT const clap_plugin_entry_t clap_entry = {CLAP_VERSION_INIT, entry_init, entry_deinit, get_factory};
