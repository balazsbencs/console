#include <clap/clap.h>
#include "pedal_engine.h"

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

enum {
    P_CHAR_MODE, P_MOVE_MODE, P_DIFF_MODE, P_TEXT_MODE, P_CHAIN_ORDER,
    P_CHAR, P_MOVE, P_DIFF, P_TEXT, P_MIX,
    P_TILT, P_DRIFT, P_SENS, P_ECHO_TIME, P_OUT,
    P_ALT_CHAR, P_ALT_MOVE, P_ALT_DIFF, P_ALT_TEXT, P_ALT_WIDTH,
    P_ALT_FILTER, P_ALT_NOISE, P_ALT_SQUASH, P_ALT_GRAIN, P_ALT_PAD,
    P_CAPTURE, P_BYPASS,
    PARAM_COUNT
};

typedef struct {
    const char *name;
    const char *module;
    float low, high, initial;
    bool stepped;
} param_spec;

static const param_spec k_params[PARAM_COUNT] = {
    /* Slot selectors & routing */
    {"Character Mode", "Slots", 0, 5, RS_PEDAL_CHAR_TUBE, true},
    {"Movement Mode", "Slots", 0, 5, RS_PEDAL_MOVE_WOW, true},
    {"Diffusion Mode", "Slots", 0, 5, RS_PEDAL_DIFF_ROOM, true},
    {"Texture Mode", "Slots", 0, 5, RS_PEDAL_TEXT_CASSETTE, true},
    {"Signal Chain Order", "Slots", 0, RS_PEDAL_ORDER_COUNT - 1, 0, true},

    /* 10 Primary Knobs */
    {"1. Character", "Primary", 0, 1, 0.25f, false},
    {"2. Movement", "Primary", 0, 1, 0.20f, false},
    {"3. Diffusion", "Primary", 0, 1, 0.25f, false},
    {"4. Texture", "Primary", 0, 1, 0.15f, false},
    {"5. Mix", "Primary", 0, 1, 1.0f, false},
    {"6. Tilt", "Primary", 0, 1, 0.50f, false},
    {"7. Drift", "Primary", 0, 1, 0.15f, false},
    {"8. Sensitivity", "Primary", 0, 1, 0.50f, false},
    {"9. Echo Time", "Primary", 0, 1, 0.35f, false},
    {"10. Output", "Primary", 0, 1, 0.50f, false},

    /* 10 ALT Secondary Knobs */
    {"ALT 1. Char Focus", "ALT", 0, 1, 0.50f, false},
    {"ALT 2. Move Rate", "ALT", 0, 1, 0.35f, false},
    {"ALT 3. Diff Decay", "ALT", 0, 1, 0.45f, false},
    {"ALT 4. Text Tone", "ALT", 0, 1, 0.50f, false},
    {"ALT 5. Stereo Width", "ALT", 0, 1, 0.50f, false},
    {"ALT 6. HP/LP Filter", "ALT", 0, 1, 0.50f, false},
    {"ALT 7. Vinyl Floor", "ALT", 0, 1, 0.00f, false},
    {"ALT 8. Squash Comp", "ALT", 0, 1, 0.00f, false},
    {"ALT 9. Grain/Pitch", "ALT", 0, 1, 0.35f, false},
    {"ALT 10. Line Pad (-12dB)", "ALT", 0, 1, 0.00f, true},

    /* Performance */
    {"Capture / Freeze", "Performance", 0, 1, 0, true},
    {"Bypass", "Performance", 0, 1, 0, true},
};

static const char *const k_char_names[6] = {"Off", "Tube", "Iron", "Tape", "Crunch", "Heavy"};
static const char *const k_move_names[6] = {"Off", "Tape Wow", "Vibrato", "Doubler", "Warped", "Tremolo"};
static const char *const k_diff_names[6] = {"Off", "Room", "Hall", "Tape Echo", "Collage", "Reverse"};
static const char *const k_text_names[6] = {"Off", "Cassette", "Broken", "Bitcolor", "Vinyl", "Interference"};

static const char *const k_features[] = {
    CLAP_PLUGIN_FEATURE_AUDIO_EFFECT,
    CLAP_PLUGIN_FEATURE_MULTI_EFFECTS,
    CLAP_PLUGIN_FEATURE_STEREO,
    NULL
};

static const clap_plugin_descriptor_t k_descriptor = {
    .clap_version = CLAP_VERSION_INIT,
    .id = "local.retro-study.pedal",
    .name = "Retro Pedal (Daisy Prototype)",
    .vendor = "Retro Study",
    .url = "",
    .manual_url = "",
    .support_url = "",
    .version = "0.1.0",
    .description = "4-slot reorderable stereo multi-effect pedal prototype sharing the Daisy Seed C11 DSP engine.",
    .features = k_features,
};

typedef struct {
    clap_plugin_t plugin;
    const clap_host_t *host;
    const clap_host_params_t *host_params;
    atomic_uint values[PARAM_COUNT];
    float applied[PARAM_COUNT];
    rs_pedal_engine *dsp;
    bool active;
    bool processing;
    uint32_t max_frames;
} pedal_instance;

static pedal_instance *self(const clap_plugin_t *plugin) {
    return (pedal_instance *)plugin->plugin_data;
}

static unsigned float_bits(float v) {
    unsigned bits;
    memcpy(&bits, &v, 4);
    return bits;
}

static float bits_float(unsigned bits) {
    float v;
    memcpy(&v, &bits, 4);
    return v;
}

static float value_at(const pedal_instance *s, unsigned i) {
    return bits_float(atomic_load_explicit(&s->values[i], memory_order_relaxed));
}

static int index_for(clap_id id) {
    return id >= 2000 && id < 2000 + PARAM_COUNT ? (int)(id - 2000) : -1;
}

static bool valid_value(unsigned i, double v) {
    return i < PARAM_COUNT && isfinite(v) && v >= k_params[i].low && v <= k_params[i].high &&
           (!k_params[i].stepped || v == floor(v));
}

static void push_params_to_dsp(pedal_instance *s) {
    const float *v = s->applied;
    rs_pedal_params p = {
        .char_mode = (unsigned)v[P_CHAR_MODE],
        .move_mode = (unsigned)v[P_MOVE_MODE],
        .diff_mode = (unsigned)v[P_DIFF_MODE],
        .text_mode = (unsigned)v[P_TEXT_MODE],
        .chain_order = (unsigned)v[P_CHAIN_ORDER],
        .char_amount = v[P_CHAR],
        .move_amount = v[P_MOVE],
        .diff_amount = v[P_DIFF],
        .text_amount = v[P_TEXT],
        .mix = v[P_MIX],
        .tilt = v[P_TILT],
        .drift = v[P_DRIFT],
        .sens = v[P_SENS],
        .echo_time = v[P_ECHO_TIME],
        .out_level = v[P_OUT],
        .char_alt = v[P_ALT_CHAR],
        .move_alt = v[P_ALT_MOVE],
        .diff_alt = v[P_ALT_DIFF],
        .text_alt = v[P_ALT_TEXT],
        .width_alt = v[P_ALT_WIDTH],
        .filter_alt = v[P_ALT_FILTER],
        .noise_alt = v[P_ALT_NOISE],
        .squash_alt = v[P_ALT_SQUASH],
        .grain_alt = v[P_ALT_GRAIN],
        .pad_alt = v[P_ALT_PAD],
        .capture = v[P_CAPTURE] >= 0.5f,
        .bypass = v[P_BYPASS] >= 0.5f,
    };
    (void)rs_pedal_set(s->dsp, &p);
}

static void apply_values(pedal_instance *s) {
    float v[PARAM_COUNT];
    for (unsigned i = 0; i < PARAM_COUNT; ++i) v[i] = value_at(s, i);
    if (!memcmp(v, s->applied, sizeof(v))) return;
    memcpy(s->applied, v, sizeof(v));
    push_params_to_dsp(s);
}

static bool CLAP_ABI plugin_init(const clap_plugin_t *plugin) {
    pedal_instance *s = self(plugin);
    s->host_params = s->host->get_extension(s->host, CLAP_EXT_PARAMS);
    return true;
}

static void CLAP_ABI plugin_destroy(const clap_plugin_t *plugin) {
    pedal_instance *s = self(plugin);
    if (!s) return;
    rs_pedal_destroy(s->dsp);
    free(s);
}

static bool CLAP_ABI plugin_activate(const clap_plugin_t *plugin, double rate,
                                     uint32_t min_frames, uint32_t max_frames) {
    pedal_instance *s = self(plugin);
    if (s->active || !isfinite(rate) || rate < 8000.0 || rate > 192000.0 ||
        min_frames < 1 || min_frames > max_frames || max_frames > INT32_MAX) {
        return false;
    }
    apply_values(s);
    push_params_to_dsp(s);
    /* Oversampling=true matches high-quality studio/Daisy 2x-4x mode */
    if (!rs_pedal_prepare(s->dsp, (float)rate, true)) return false;
    s->active = true;
    s->max_frames = max_frames;
    return true;
}

static void CLAP_ABI plugin_deactivate(const clap_plugin_t *plugin) {
    self(plugin)->active = false;
}

static bool CLAP_ABI plugin_start(const clap_plugin_t *plugin) {
    pedal_instance *s = self(plugin);
    if (!s->active || s->processing) return false;
    s->processing = true;
    return true;
}

static void CLAP_ABI plugin_stop(const clap_plugin_t *plugin) {
    self(plugin)->processing = false;
}

static void CLAP_ABI plugin_reset(const clap_plugin_t *plugin) {
    pedal_instance *s = self(plugin);
    apply_values(s);
    push_params_to_dsp(s);
    rs_pedal_reset(s->dsp);
}

static void accept_event(pedal_instance *s, const clap_event_header_t *h) {
    if (!h || h->space_id != CLAP_CORE_EVENT_SPACE_ID ||
        h->type != CLAP_EVENT_PARAM_VALUE ||
        h->size < sizeof(clap_event_param_value_t)) {
        return;
    }
    const clap_event_param_value_t *ev = (const clap_event_param_value_t *)h;
    int i = index_for(ev->param_id);
    if (i < 0 || ev->note_id != -1 || ev->port_index != -1 ||
        ev->channel != -1 || ev->key != -1 || !valid_value((unsigned)i, ev->value)) {
        return;
    }
    atomic_store_explicit(&s->values[i], float_bits((float)ev->value), memory_order_relaxed);
}

static clap_process_status CLAP_ABI plugin_process(const clap_plugin_t *plugin,
                                                   const clap_process_t *p) {
    pedal_instance *s = self(plugin);
    if (!s->processing || !p || p->frames_count > s->max_frames ||
        p->audio_inputs_count != 1 || p->audio_outputs_count != 1 ||
        !p->audio_inputs || !p->audio_outputs ||
        p->audio_inputs[0].channel_count != 2 || p->audio_outputs[0].channel_count != 2 ||
        !p->audio_inputs[0].data32 || !p->audio_outputs[0].data32 ||
        !p->audio_inputs[0].data32[0] || !p->audio_inputs[0].data32[1] ||
        !p->audio_outputs[0].data32[0] || !p->audio_outputs[0].data32[1]) {
        return CLAP_PROCESS_ERROR;
    }

#if defined(__SSE__)
    unsigned prev_mxcsr = _mm_getcsr();
    _mm_setcsr(prev_mxcsr | 0x8040u);
#endif

    float **in = p->audio_inputs[0].data32;
    float **out = p->audio_outputs[0].data32;
    uint32_t cursor = 0;
    uint32_t count = p->in_events ? p->in_events->size(p->in_events) : 0;

    apply_values(s);
    for (uint32_t i = 0; i < count; ++i) {
        const clap_event_header_t *ev = p->in_events->get(p->in_events, i);
        if (!ev || ev->time < cursor || ev->time > p->frames_count) continue;
        if (ev->time > cursor) {
            apply_values(s);
            rs_pedal_process(s->dsp, in[0] + cursor, in[1] + cursor,
                             out[0] + cursor, out[1] + cursor, ev->time - cursor);
            cursor = ev->time;
        }
        accept_event(s, ev);
    }
    apply_values(s);
    if (cursor < p->frames_count) {
        rs_pedal_process(s->dsp, in[0] + cursor, in[1] + cursor,
                         out[0] + cursor, out[1] + cursor, p->frames_count - cursor);
    }
    p->audio_outputs[0].constant_mask = 0;

#if defined(__SSE__)
    _mm_setcsr(prev_mxcsr);
#endif
    return CLAP_PROCESS_CONTINUE;
}

static uint32_t CLAP_ABI port_count(const clap_plugin_t *p, bool input) {
    (void)p;
    (void)input;
    return 1;
}

static bool CLAP_ABI port_info(const clap_plugin_t *p, uint32_t index, bool input,
                               clap_audio_port_info_t *info) {
    (void)p;
    if (index != 0 || !info) return false;
    memset(info, 0, sizeof(*info));
    info->id = 0;
    info->channel_count = 2;
    info->flags = CLAP_AUDIO_PORT_IS_MAIN;
    info->port_type = CLAP_PORT_STEREO;
    info->in_place_pair = 0;
    snprintf(info->name, sizeof(info->name), "%s", input ? "Stereo In" : "Stereo Out");
    return true;
}

static uint32_t CLAP_ABI param_count(const clap_plugin_t *p) {
    (void)p;
    return PARAM_COUNT;
}

static bool CLAP_ABI param_info(const clap_plugin_t *p, uint32_t index, clap_param_info_t *info) {
    (void)p;
    if (index >= PARAM_COUNT || !info) return false;
    memset(info, 0, sizeof(*info));
    info->id = 2000 + index;
    info->flags = CLAP_PARAM_IS_AUTOMATABLE;
    if (k_params[index].stepped) info->flags |= CLAP_PARAM_IS_STEPPED;
    if (index == P_BYPASS) info->flags |= CLAP_PARAM_IS_BYPASS;
    info->min_value = k_params[index].low;
    info->max_value = k_params[index].high;
    info->default_value = k_params[index].initial;
    snprintf(info->name, sizeof(info->name), "%s", k_params[index].name);
    snprintf(info->module, sizeof(info->module), "%s", k_params[index].module);
    return true;
}

static bool CLAP_ABI param_value(const clap_plugin_t *p, clap_id id, double *value) {
    int i = index_for(id);
    if (i < 0 || !value) return false;
    *value = value_at(self(p), (unsigned)i);
    return true;
}

static bool CLAP_ABI param_text(const clap_plugin_t *p, clap_id id, double value,
                                char *text, uint32_t capacity) {
    (void)p;
    int i = index_for(id);
    if (i < 0 || !text || capacity == 0 || !isfinite(value) ||
        value < k_params[i].low || value > k_params[i].high) {
        return false;
    }
    int n = 0;
    unsigned idx = (unsigned)llround(value);
    if (i == P_CHAR_MODE && idx < 6) n = snprintf(text, capacity, "%s", k_char_names[idx]);
    else if (i == P_MOVE_MODE && idx < 6) n = snprintf(text, capacity, "%s", k_move_names[idx]);
    else if (i == P_DIFF_MODE && idx < 6) n = snprintf(text, capacity, "%s", k_diff_names[idx]);
    else if (i == P_TEXT_MODE && idx < 6) n = snprintf(text, capacity, "%s", k_text_names[idx]);
    else if (i == P_CHAIN_ORDER) n = snprintf(text, capacity, "%s", rs_pedal_order_name(idx));
    else if (i == P_ALT_PAD) n = snprintf(text, capacity, "%s", idx ? "-12 dB (Line)" : "0 dB (Guitar)");
    else if (i == P_CAPTURE || i == P_BYPASS) n = snprintf(text, capacity, "%s", idx ? "On" : "Off");
    else n = snprintf(text, capacity, "%.0f%%", value * 100.0);
    return n >= 0 && (uint32_t)n < capacity;
}

static bool CLAP_ABI param_parse(const clap_plugin_t *p, clap_id id,
                                 const char *text, double *value) {
    (void)p;
    int i = index_for(id);
    if (i < 0 || !text || !value) return false;
    char *end = NULL;
    double parsed = strtod(text, &end);
    if (end == text || !isfinite(parsed)) return false;
    if (*end == '%' && !end[1] && !k_params[i].stepped) parsed *= 0.01;
    else if (*end) return false;
    if (parsed < k_params[i].low || parsed > k_params[i].high) return false;
    *value = parsed;
    return true;
}

static void CLAP_ABI param_flush(const clap_plugin_t *p,
                                 const clap_input_events_t *in,
                                 const clap_output_events_t *out) {
    (void)out;
    pedal_instance *s = self(p);
    if (in) {
        for (uint32_t i = 0, n = in->size(in); i < n; ++i) {
            accept_event(s, in->get(in, i));
        }
    }
    apply_values(s);
}

static void encode32(unsigned char *out, uint32_t v) {
    for (unsigned i = 0; i < 4; ++i) out[i] = (unsigned char)(v >> (i * 8));
}

static uint32_t decode32(const unsigned char *in) {
    return (uint32_t)in[0] | ((uint32_t)in[1] << 8) |
           ((uint32_t)in[2] << 16) | ((uint32_t)in[3] << 24);
}

enum { STATE_SIZE = 12 + PARAM_COUNT * 8 };

static bool CLAP_ABI save_state(const clap_plugin_t *p, const clap_ostream_t *stream) {
    unsigned char data[STATE_SIZE];
    memcpy(data, "RSPD", 4);
    encode32(data + 4, 1);
    encode32(data + 8, PARAM_COUNT);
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
    unsigned char data[STATE_SIZE];
    size_t offset = 0;
    while (offset < 12) {
        int64_t n = stream->read(stream, data + offset, 12 - offset);
        if (n <= 0 || (uint64_t)n > 12 - offset) return false;
        offset += (size_t)n;
    }
    uint32_t version = decode32(data + 4);
    uint32_t count = decode32(data + 8);
    if (memcmp(data, "RSPD", 4) || version != 1 || count != PARAM_COUNT) return false;
    size_t size = 12 + count * 8;
    while (offset < size) {
        int64_t n = stream->read(stream, data + offset, size - offset);
        if (n <= 0 || (uint64_t)n > size - offset) return false;
        offset += (size_t)n;
    }
    float vals[PARAM_COUNT];
    for (unsigned i = 0; i < PARAM_COUNT; ++i) {
        if (decode32(data + 12 + i * 8) != 2000 + i) return false;
        vals[i] = bits_float(decode32(data + 16 + i * 8));
        if (!valid_value(i, vals[i])) return false;
    }
    pedal_instance *s = self(p);
    for (unsigned i = 0; i < PARAM_COUNT; ++i) {
        atomic_store_explicit(&s->values[i], float_bits(vals[i]), memory_order_relaxed);
    }
    if (s->host_params) s->host_params->rescan(s->host, CLAP_PARAM_RESCAN_VALUES);
    return true;
}

static uint32_t CLAP_ABI latency(const clap_plugin_t *p) {
    (void)p;
    return 0;
}

static const clap_plugin_params_t k_params_ext = {
    param_count, param_info, param_value, param_text, param_parse, param_flush
};
static const clap_plugin_audio_ports_t k_ports_ext = {port_count, port_info};
static const clap_plugin_state_t k_state_ext = {save_state, load_state};
static const clap_plugin_latency_t k_latency_ext = {latency};

static const void *CLAP_ABI extension(const clap_plugin_t *p, const char *id) {
    (void)p;
    if (!strcmp(id, CLAP_EXT_PARAMS)) return &k_params_ext;
    if (!strcmp(id, CLAP_EXT_AUDIO_PORTS)) return &k_ports_ext;
    if (!strcmp(id, CLAP_EXT_STATE)) return &k_state_ext;
    if (!strcmp(id, CLAP_EXT_LATENCY)) return &k_latency_ext;
    return NULL;
}

static void CLAP_ABI on_main(const clap_plugin_t *p) { (void)p; }

static uint32_t CLAP_ABI factory_count(const clap_plugin_factory_t *f) {
    (void)f;
    return 1;
}

static const clap_plugin_descriptor_t *CLAP_ABI factory_descriptor(
    const clap_plugin_factory_t *f, uint32_t index) {
    (void)f;
    return index == 0 ? &k_descriptor : NULL;
}

static const clap_plugin_t *CLAP_ABI factory_create(const clap_plugin_factory_t *f,
                                                    const clap_host_t *host,
                                                    const char *id) {
    (void)f;
    if (!host || !clap_version_is_compatible(host->clap_version) ||
        !id || strcmp(id, k_descriptor.id)) {
        return NULL;
    }
    pedal_instance *s = calloc(1, sizeof(*s));
    if (!s) return NULL;
    s->dsp = rs_pedal_create();
    if (!s->dsp) {
        free(s);
        return NULL;
    }
    s->host = host;
    for (unsigned i = 0; i < PARAM_COUNT; ++i) {
        atomic_init(&s->values[i], float_bits(k_params[i].initial));
        s->applied[i] = k_params[i].initial;
    }
    push_params_to_dsp(s);
    s->plugin = (clap_plugin_t){
        .desc = &k_descriptor,
        .plugin_data = s,
        .init = plugin_init,
        .destroy = plugin_destroy,
        .activate = plugin_activate,
        .deactivate = plugin_deactivate,
        .start_processing = plugin_start,
        .stop_processing = plugin_stop,
        .reset = plugin_reset,
        .process = plugin_process,
        .get_extension = extension,
        .on_main_thread = on_main,
    };
    return &s->plugin;
}

static const clap_plugin_factory_t k_factory = {factory_count, factory_descriptor, factory_create};

static bool CLAP_ABI entry_init(const char *path) { (void)path; return true; }
static void CLAP_ABI entry_deinit(void) {}
static const void *CLAP_ABI get_factory(const char *id) {
    return !strcmp(id, CLAP_PLUGIN_FACTORY_ID) ? &k_factory : NULL;
}

CLAP_EXPORT const clap_plugin_entry_t clap_entry = {
    CLAP_VERSION_INIT, entry_init, entry_deinit, get_factory
};
