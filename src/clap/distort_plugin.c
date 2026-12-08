#include <clap/clap.h>
#include "distort_editor.h"
#include "dist_oversampling.h"
#include "dist_v2_tube.h"
#include "gain.h"
#include "master_clip.h"
#include "master_eq.h"
#include "master_echo.h"
#include "space_macro.h"
#include "bitcolor.h"
#include "curves.h"
#include "digital_flux.h"
#include "relations.h"
#include "stereo_width.h"
#include "varispeed.h"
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

typedef struct { const char *name; float low, high, initial; } parameter;
static const parameter parameters[PARAM_COUNT] = {
    {"Amount", 0, 1, 0}, {"Mix", 0, 1, 1}, {"Enable", 0, 1, 0}, {"Bypass", 0, 1, 0},
    {"Low Cutoff", 20, 20000, 20}, {"High Cutoff", 20, 20000, 20000},
    {"Filter Mode", 0, 1, 0}, {"Magnitude", 0, 1, 1},
    {"Character", 0, 8, 0}, {"Flux", 0, 1, 0},
    {"Overload", 0, 1, 0},
    {"Oversampling", 0, 1, 0},
    {"Input Gain", -18, 18, 0}, {"Input Width", 0, 200, 100},
    {"Output Gain", -18, 18, 0}, {"Output Width", 0, 200, 100},
    {"EQ Enable", 0, 1, 1}, {"Low Cut", 20, 20000, 20}, {"High Cut", 20, 20000, 20000},
    {"Low Cut Slope", 0, 1, 0}, {"High Cut Slope", 0, 1, 0},
    {"Tone", -1, 1, 0}, {"Tone Mode", 0, 3, 0},
    {"Mid Frequency", 20, 20000, 809.3381f}, {"Mid Q", .1f, 10, .25118864f},
    {"Clip", 0, 1, 1},
    {"Varispeed Rate", 0, 3, 0}, {"Varispeed Resync", 0, 5, 3}, {"Varispeed Mix", 0, 1, 1},
    {"Compress", 0, 1, 0}, {"Enable", 0, 1, 0}, {"Amount", 0, 1, 0},
    {"Feedback", 0, 1.2f, 0}, {"Time L", .002f, 8, .5f}, {"Time R", .002f, 8, .5f},
    {"Tempo Sync", 0, 1, 1}, {"Link L/R", 0, 1, 1}, {"Width", 0, 2, 1},
    {"Ping Pong", -1, 1, 0}, {"Duck", 0, 1, 0}, {"Smooth", 0, 1, 0},
    {"Low Cut", 20, 20000, 20}, {"High Cut", 20, 20000, 20000}, {"Wet Solo", 0, 1, 0},
    {"Loop Distort", 0, 1, 0}, {"Scrub", -.25f, .25f, 0}, {"Sync R", 0, 1, 1},
    {"Match Loudness", 0, 1, 0}, {"Throw", 0, 1, 0}, {"Clear", 0, 1, 0},
    {"Flux", 0, 1, 0}, {"Grains", 0, 1, 0}, {"Pitch", -24, 24, 0},
    {"Reverse Grains", 0, 1, 0}, {"Invert Grain Pitch", 0, 1, 0},
    {"Enable", 0, 1, 0}, {"Amount", 0, 1, 0}, {"Decay", 0, 1, 1},
    {"Predelay", 0, 300, 0}, {"Low Cut", 20, 20000, 20}, {"High Cut", 20, 20000, 20000},
    {"Flux", 0, 1, 0}, {"Space", 0, 1, 0},
    {"Pan", -1, 1, 0}, {"Width", -1, 1, 1}, {"Duck", 0, 1, 0}, {"Stretch", .5f, 2, 1}, {"Type", 0, RETRO_SPACE_TYPE_COUNT - 1, 0},
    {"Enable", 0, 1, 0}, {"Amount", 0, 1, 0}, {"Rate / Bits", 0, 1, .5f},
    {"Smooth", 0, 1, 0}, {"Sputter", 0, 1, 0}, {"Mix", 0, 1, 1}, {"Flux", 0, 1, 0},
    {"Low Cut", 20, 20000, 20}, {"High Cut", 20, 20000, 20000}, {"Filter Mode", 0, 1, 0},
    {"Digital", 0, 1, 0}, {"Drive", 0, 1, 0},
};
static const char *const character_names[] = {
    "Tube Pair", "Iron", "Crunch", "Heavy", "Zap", "Air Pressure", "Classic Pre", "Porta", "Tape",
};
static const rs_dist_v2_type character_ids[] = {
    RS_DIST_V2_TUBE_PAIR, RS_DIST_V2_IRON, RS_DIST_V2_CRUNCH,
    RS_DIST_V2_HEAVY, RS_DIST_V2_ZAP, RS_DIST_V2_AIR_PRESSURE,
    RS_DIST_V2_CLASSIC_PRE, RS_DIST_V2_PORTA, RS_DIST_V2_TAPE,
};
enum { V1_PARAM_COUNT = 8, V2_PARAM_COUNT = 10, V3_PARAM_COUNT = 11, V4_PARAM_COUNT = 12, V5_PARAM_COUNT = 26, V6_PARAM_COUNT = 29 };
static const char *const filter_names[] = {"Focus", "Cut"};
static const char *const on_off_names[] = {"Off", "On"};
static const char *const slope_names[] = {"Soft", "Hard"};
static const char *const speed_names[] = {"Off", "1/2x", "1/4x", "1/8x"};
static const char *const resync_names[] = {"1/16", "1/8", "1/4", "1/2", "1 bar", "2 bars"};
static const char *const tone_modes[] = {"Tilt", "Mid", "Speaker", "Mic"};
static const char *const features[] = {CLAP_PLUGIN_FEATURE_AUDIO_EFFECT,
    CLAP_PLUGIN_FEATURE_DISTORTION, CLAP_PLUGIN_FEATURE_STEREO, NULL};
static const clap_plugin_descriptor_t descriptor = {
    .clap_version = CLAP_VERSION_INIT, .id = "local.retro-study.distort",
    .name = "Retro Study Distort", .vendor = "Retro Study", .url = "",
    .manual_url = "", .support_url = "", .version = "0.27.0",
    .description = "Retro-style distortion with nine characters, stereo width, master EQ and soft clipping.",
    .features = features,
};
typedef struct {
    retro_space *dsp;
    rs_space_macro macro;
    rs_noise_comp duck;
    float pan, width;
    unsigned remaining;
} space_slot;

typedef struct {
    retro_digital dsp;
    retro_digital_preamp preamp;
    rs_digital_flux flux;
    unsigned remaining;
    bool initialized;
} digital_slot;

typedef struct {
    clap_plugin_t plugin;
    const clap_host_t *host;
    const clap_host_params_t *host_params;
    const clap_host_latency_t *host_latency;
    atomic_uint values[PARAM_COUNT];
    atomic_uint restart_pending;
    float applied[PARAM_COUNT];
    rs_dist_v2_tube *dsp, *loop_distort;
    rs_master_echo echo;
    space_slot space, echo_space;
    digital_slot digital, echo_digital;
    rs_master_echo_params echo_params;
    rs_master_compressor input_compressor, output_compressor;
    rs_master_compressor_targets compress;
    rs_loudness_match loudness;
    atomic_uint match_target, match_reset;
    atomic_uint echo_pulses;
    rs_gain input_gain, output_gain;
    rs_stereo_width input_width, output_width;
    rs_master_eq master_eq;
    rs_master_clip master_clip;
    rs_varispeed varispeed;
    rs_dist_delay bypass_delay;
    bool active, processing;
    bool oversampling;
    float rate;
    uint32_t max_frames;
#if defined(__APPLE__)
    void *editor;
    struct {
        unsigned parameter;
        rs_editor_edit type;
        float value;
    } editor_events[256];
    atomic_uint editor_read, editor_write;
    atomic_uint editor_visible, editor_update_pending;
#endif
} instance;

static instance *self(const clap_plugin_t *plugin) { return plugin->plugin_data; }
static unsigned float_bits(float value) { unsigned bits; memcpy(&bits, &value, 4); return bits; }
static float bits_float(unsigned bits) { float value; memcpy(&value, &bits, 4); return value; }
static float value_at(const instance *s, unsigned index) {
    return bits_float(atomic_load_explicit(&s->values[index], memory_order_relaxed));
}
static bool stepped(unsigned i) {
    return i == ENABLE || i == BYPASS || i == CUT || i == CHARACTER || i == OVERSAMPLING ||
        i == MASTER_EQ || i == MASTER_LOW_HARD || i == MASTER_HIGH_HARD || i == MASTER_TONE_MODE ||
        i == MASTER_CLIP || i == VARISPEED_RATE || i == VARISPEED_RESYNC ||
        i == ECHO_ENABLE || i == ECHO_SYNC || i == ECHO_LINK || i == ECHO_SOLO || i == ECHO_SYNC_R ||
        i == MASTER_MATCH || i == ECHO_THROW || i == ECHO_CLEAR || i == ECHO_REVERSE || i == ECHO_INVERT || i == SPACE_ENABLE || i == SPACE_TYPE || i == DIGITAL_ENABLE || i == DIGITAL_CUT;
}
static bool valid_value(unsigned i, double value) {
    return i < PARAM_COUNT && isfinite(value) && value >= parameters[i].low && value <= parameters[i].high
        && (!stepped(i) || value == floor(value));
}
static int index_for(clap_id id) {
    return id >= DISTORT_PARAM_BASE && id < DISTORT_PARAM_BASE + PARAM_COUNT
        ? (int)(id - DISTORT_PARAM_BASE) : -1;
}
static void check_oversampling_restart(instance *s) {
    if (s->active && (value_at(s, OVERSAMPLING) != 0) != s->oversampling &&
        rs_dist_oversampling_factor(s->rate) > 1 &&
        !atomic_exchange_explicit(&s->restart_pending, 1, memory_order_relaxed))
        s->host->request_restart(s->host);
}
enum { echo_throw_pulse = 1u, echo_clear_pulse = 2u };

static void record_echo_pulse(instance *s, unsigned parameter, float value) {
    if (value != 0 && (parameter == ECHO_THROW || parameter == ECHO_CLEAR))
        atomic_fetch_or_explicit(&s->echo_pulses,
            parameter == ECHO_THROW ? echo_throw_pulse : echo_clear_pulse, memory_order_relaxed);
}

#if defined(__APPLE__)
void **rs_distort_editor_slot(const clap_plugin_t *plugin) { return &self(plugin)->editor; }

void rs_distort_editor_set_visible(const clap_plugin_t *plugin, bool visible) {
    atomic_store_explicit(&self(plugin)->editor_visible, visible, memory_order_relaxed);
}

static void request_editor_refresh(instance *s) {
    if (atomic_load_explicit(&s->editor_visible, memory_order_relaxed) &&
        !atomic_exchange_explicit(&s->editor_update_pending, 1, memory_order_acq_rel))
        s->host->request_callback(s->host);
}

bool rs_distort_editor_edit(const clap_plugin_t *plugin, unsigned parameter,
                            rs_editor_edit edit, double value) {
    instance *s = self(plugin);
    if (parameter >= PARAM_COUNT || (edit == RS_EDITOR_VALUE && !valid_value(parameter, value)))
        return false;
    if (s->host_params) {
        const unsigned write = atomic_load_explicit(&s->editor_write, memory_order_relaxed);
        const unsigned read = atomic_load_explicit(&s->editor_read, memory_order_acquire);
        const unsigned capacity = sizeof(s->editor_events) / sizeof(*s->editor_events);
        /* Reserve enough space to close a gesture even if the host stops draining values. */
        const bool gate = parameter == ECHO_THROW || parameter == ECHO_CLEAR;
        const unsigned required = edit == RS_EDITOR_BEGIN ? (gate ? 4 : 3) :
            edit == RS_EDITOR_VALUE ? (gate && value != 0 ? 3 : 2) : 1;
        if (write - read > capacity - required)
            return false;
        const unsigned slot = write % capacity;
        s->editor_events[slot].parameter = parameter;
        s->editor_events[slot].type = edit;
        s->editor_events[slot].value = (float)value;
        atomic_store_explicit(&s->editor_write, write + 1, memory_order_release);
    }
    if (edit == RS_EDITOR_VALUE) {
        record_echo_pulse(s, parameter, (float)value);
        atomic_store_explicit(&s->values[parameter], float_bits((float)value), memory_order_relaxed);
        if (parameter == OVERSAMPLING)
            check_oversampling_restart(s);
        if (s->host_params == NULL) {
            const clap_host_state_t *state = s->host->get_extension(s->host, CLAP_EXT_STATE);
            if (state)
                state->mark_dirty(s->host);
        }
    }
    if (s->host_params)
        s->host_params->request_flush(s->host);
    return true;
}

bool rs_distort_editor_can_match(const clap_plugin_t *plugin) {
    const instance *s = self(plugin);
    return !atomic_load(&s->match_reset) && isfinite(bits_float(atomic_load(&s->match_target)));
}

bool rs_distort_editor_match(const clap_plugin_t *plugin) {
    instance *s = self(plugin);
    const float target = bits_float(atomic_exchange(&s->match_target, float_bits(NAN)));
    if (!isfinite(target) || !rs_distort_editor_edit(plugin, OUTPUT_GAIN, RS_EDITOR_BEGIN, 0))
        return false;
    rs_distort_editor_edit(plugin, OUTPUT_GAIN, RS_EDITOR_VALUE, target);
    rs_distort_editor_edit(plugin, OUTPUT_GAIN, RS_EDITOR_END, 0);
    atomic_store(&s->match_reset, 1);
    return true;
}

static void emit_editor_events(instance *s, const clap_output_events_t *out) {
    if (!out)
        return;
    unsigned read = atomic_load_explicit(&s->editor_read, memory_order_relaxed);
    const unsigned write = atomic_load_explicit(&s->editor_write, memory_order_acquire);
    const unsigned capacity = sizeof(s->editor_events) / sizeof(*s->editor_events);
    for (; read != write; ++read) {
        const unsigned slot = read % capacity;
        const clap_id id = DISTORT_PARAM_BASE + s->editor_events[slot].parameter;
        const rs_editor_edit type = s->editor_events[slot].type;
        if (type == RS_EDITOR_VALUE) {
            const clap_event_param_value_t event = {
                .header = {sizeof(event), 0, CLAP_CORE_EVENT_SPACE_ID, CLAP_EVENT_PARAM_VALUE, CLAP_EVENT_IS_LIVE},
                .param_id = id, .value = s->editor_events[slot].value,
                .note_id = -1, .port_index = -1, .channel = -1, .key = -1,
            };
            if (!out->try_push(out, &event.header))
                break;
        } else {
            const clap_event_param_gesture_t event = {
                .header = {sizeof(event), 0, CLAP_CORE_EVENT_SPACE_ID,
                           type == RS_EDITOR_BEGIN ? CLAP_EVENT_PARAM_GESTURE_BEGIN : CLAP_EVENT_PARAM_GESTURE_END,
                           CLAP_EVENT_IS_LIVE},
                .param_id = id,
            };
            if (!out->try_push(out, &event.header))
                break;
        }
    }
    atomic_store_explicit(&s->editor_read, read, memory_order_release);
}
#endif
static void apply_dsp_values(instance *s) {
    const float *v=s->applied;
    rs_dist_v2_tube_params p = {
        .amount = v[AMOUNT], .mix = v[MIX], .magnitude = v[MAGNITUDE],
        .low_hz = v[LOW_HZ], .high_hz = v[HIGH_HZ],
        .enabled = v[ENABLE] != 0, .cut = v[CUT] != 0,
    };
    (void)rs_dist_v2_tube_set(s->dsp,&p);
    (void)rs_dist_v2_tube_set_model(s->dsp, character_ids[(unsigned)v[CHARACTER]], v[FLUX]);
    (void)rs_dist_v2_tube_set_overload(s->dsp, v[OVERLOAD]);
    (void)rs_gain_set(&s->input_gain, 1, v[INPUT_GAIN] * v[MAGNITUDE]);
    (void)rs_gain_set(&s->output_gain, 1, v[OUTPUT_GAIN] * v[MAGNITUDE]);
    s->input_width.target = .5f + ((v[INPUT_WIDTH] - 100) / 200) * v[MAGNITUDE];
    s->output_width.target = .5f + ((v[OUTPUT_WIDTH] - 100) / 200) * v[MAGNITUDE];
    rs_master_eq_set(&s->master_eq, &(rs_master_eq_params){
        .low_hz = v[MASTER_LOW], .high_hz = v[MASTER_HIGH],
        .tone = v[MASTER_TONE], .mid_hz = v[MASTER_MID_HZ], .mid_q = v[MASTER_MID_Q],
        .magnitude = v[MAGNITUDE], .enabled = v[MASTER_EQ] != 0,
        .low_hard = v[MASTER_LOW_HARD] != 0, .high_hard = v[MASTER_HIGH_HARD] != 0,
        .mode = (unsigned)v[MASTER_TONE_MODE],
    });
    p.amount = v[ECHO_DISTORT];
    rs_dist_v2_tube_set(s->loop_distort, &p);
    rs_dist_v2_tube_set_model(s->loop_distort, character_ids[(unsigned)v[CHARACTER]], v[FLUX]);
    rs_dist_v2_tube_set_overload(s->loop_distort, v[OVERLOAD]);
    s->compress = rs_master_compressor_map(v[MASTER_COMPRESS] * v[MAGNITUDE]);
    s->echo_params = (rs_master_echo_params){
        .amount = v[ECHO_AMOUNT] * v[MAGNITUDE], .feedback = v[ECHO_FEEDBACK],
        .time_l = v[ECHO_TIME_L], .time_r = v[ECHO_TIME_R], .width = v[ECHO_WIDTH], .ping = v[ECHO_PING],
        .duck = v[ECHO_DUCK], .smooth = v[ECHO_SMOOTH], .low = v[ECHO_LOW], .high = v[ECHO_HIGH],
        .enabled = v[ECHO_ENABLE] != 0, .sync = v[ECHO_SYNC] != 0, .link = v[ECHO_LINK] != 0,
        .solo = v[ECHO_SOLO] != 0, .scrub = v[ECHO_SCRUB] * v[MAGNITUDE],
        .sync_r = v[ECHO_SYNC_R] != 0,
        .flux_scale = rs_relation_mul_triple(v[MAGNITUDE], v[ECHO_FLUX], v[ECHO_AMOUNT], .5f, .5f, .99f),
        .grains = v[ECHO_GRAINS], .pitch = v[ECHO_PITCH],
        .reverse = v[ECHO_REVERSE] != 0, .invert = v[ECHO_INVERT] != 0,
        .throw_gate = v[ECHO_THROW] != 0, .clear_gate = v[ECHO_CLEAR] != 0,
    };
    s->master_clip.target = fminf(v[MAGNITUDE] * 10, 1);
}
static void apply_values(instance *s) {
    float v[PARAM_COUNT];
    for (unsigned i=0;i<PARAM_COUNT;++i) v[i]=value_at(s,i);
    if (!memcmp(v,s->applied,sizeof(v))) return;
    memcpy(s->applied,v,sizeof(v)); apply_dsp_values(s);
}
static void reset_space(space_slot *slot, int32_t seed) {
    rs_space_macro_reset(&slot->macro, seed);
    retro_space_reset(slot->dsp);
    rs_noise_comp_reset(&slot->duck);
    slot->remaining = 0;
}

static void space_wet_stage(void *context, float *left, float *right, float side_l, float side_r) {
    space_slot *slot = context;
    const float l = *left, r = *right;
    if (slot->width != 1) {
        const float mid = (l + r) * .5f;
        const float side = (l - r) * .5f * slot->width;
        *left = mid + side;
        *right = mid - side;
    }
    *left *= 1 - fmaxf(0, slot->pan);
    *right *= 1 + fminf(0, slot->pan);
    rs_noise_comp_process(&slot->duck, left, right, &side_l, &side_r, 1);
}

static void process_space(instance *s, space_slot *slot, float amount, bool enabled,
                          float *left, float *right, size_t count) {
    const float *v = s->applied;
    while (count) {
        if (!slot->remaining) {
            retro_space_params params = retro_space_defaults();
            params.enable = enabled;
            params.decay = v[SPACE_DECAY];
            params.pre_delay_ms = v[SPACE_PREDELAY];
            params.stereo_mode = 1;
            params.dual_mono = 1;
            slot->pan = v[SPACE_PAN];
            slot->width = v[SPACE_WIDTH];
            rs_noise_comp_params duck = rs_noise_comp_defaults();
            duck.enable = v[SPACE_DUCK] > 0;
            duck.threshold = v[SPACE_DUCK];
            duck.gain_comp = 1;
            (void)rs_noise_comp_set(&slot->duck, &duck);
            params.dampen_hz = v[SPACE_LOW] > 20 ? v[SPACE_LOW] : 0;
            params.soften_hz = v[SPACE_HIGH] < 20000 ? v[SPACE_HIGH] : 22050;
            rs_space_macro_tick(&slot->macro, s->rate);
            rs_space_macro_apply(&slot->macro, v[MAGNITUDE], amount, v[SPACE_FLUX], &params);
            (void)retro_space_set(slot->dsp, &params);
            (void)retro_space_set_stretch(slot->dsp, v[SPACE_STRETCH]);
            (void)retro_space_set_type(slot->dsp, (unsigned)v[SPACE_TYPE]);
            slot->remaining = 64;
        }
        const size_t n = count < slot->remaining ? count : slot->remaining;
        retro_space_process_wet_stage(slot->dsp, left, right, n, space_wet_stage, slot);
        slot->remaining -= (unsigned)n;
        left += n;
        right += n;
        count -= n;
    }
}

static void reset_digital(digital_slot *slot, int32_t seed_offset) {
    /* v2 FxModules: BitDepth seed 8, DegradeSR seed 9; Echo adds 100. */
    rs_digital_flux_reset(&slot->flux, 8 + seed_offset, 9 + seed_offset);
    retro_digital_reset(&slot->dsp);
    memset(&slot->preamp, 0, sizeof(slot->preamp));
    slot->initialized = false;
    slot->remaining = 0;
}

static void reset_echo_digital(void *context) {
    instance *s = context;
    reset_digital(&s->echo_digital, 100);
}

static void process_digital(instance *s, digital_slot *slot, float amount, bool enabled,
                            float *left, float *right, size_t count) {
    const float *v = s->applied;
    while (count) {
        if (!slot->remaining) {
            rs_digital_flux_tick_v2(&slot->flux, s->rate, v[MAGNITUDE], v[DIGITAL_FLUX], amount);
            retro_digital_params params = retro_digital_defaults();
            params.normalized = 1;
            rs_digital_flux_targets(&slot->flux, v[MAGNITUDE], amount, v[DIGITAL_BALANCE],
                                    &params.bits, &params.rate);
            retro_digital_preamp_map(&slot->preamp, v[DIGITAL_DRIVE], amount * v[MAGNITUDE], s->rate);
            params.smooth = v[DIGITAL_SMOOTH];
            params.mix = v[DIGITAL_MIX];
            params.round_error = retro_scale_fit3(v[DIGITAL_SPUTTER], -1, 0, -.75f);
            if (slot == &s->echo_digital) {
                const float floor = rs_relation_from_to(v[ECHO_FEEDBACK], .75f, .9f, .2f, 1, .5f);
                params.round_error = fminf(0, params.round_error + floor);
            }
            params.low = v[DIGITAL_LOW];
            params.high = v[DIGITAL_HIGH];
            params.focus = 1 - v[DIGITAL_CUT];
            (void)retro_digital_set(&slot->dsp, &params);
            if (!slot->initialized) {
                retro_digital_reset(&slot->dsp);
                slot->initialized = true;
            }
            slot->remaining = 64;
        }
        const size_t n = count < slot->remaining ? count : slot->remaining;
        if (enabled && amount > 0)
            retro_digital_process_preamp(&slot->dsp, &slot->preamp, left, right, left, right, n);
        slot->remaining -= (unsigned)n;
        count -= n;
        left += n;
        right += n;
    }
}

static void process_echo_digital(void *context, float *left, float *right) {
    instance *s = context;
    process_digital(s, &s->echo_digital, s->applied[ECHO_DIGITAL],
                    s->applied[ECHO_DIGITAL] > 0, left, right, 1);
}

static void process_echo_space(void *context, float *left, float *right) {
    instance *s = context;
    const float amount = s->applied[ECHO_SPACE];
    process_space(s, &s->echo_space, amount, amount > 0, left, right, 1);
}

static bool CLAP_ABI plugin_init(const clap_plugin_t *plugin) {
    instance *s = self(plugin);
    s->host_params = s->host->get_extension(s->host, CLAP_EXT_PARAMS);
    s->host_latency = s->host->get_extension(s->host, CLAP_EXT_LATENCY);
    return true;
}
static void CLAP_ABI destroy(const clap_plugin_t *plugin) {
    instance *s = self(plugin);
#if defined(__APPLE__)
    rs_distort_gui.destroy(plugin);
#endif
    rs_dist_v2_tube_destroy(s->dsp);
    rs_dist_v2_tube_destroy(s->loop_distort);
    retro_space_destroy(s->space.dsp);
    retro_space_destroy(s->echo_space.dsp);
    free(s->echo.line);
    free(s->master_eq.convolution.storage);
    free(s->varispeed.history);
    free(s);
}
static unsigned total_latency(const instance *s) {
    return rs_dist_v2_tube_latency(s->dsp) + s->master_clip.oversampling.latency;
}
static bool CLAP_ABI activate(const clap_plugin_t *plugin, double rate, uint32_t min_frames, uint32_t max_frames) {
    instance *s = self(plugin);
    if (s->active || !isfinite(rate) || rate < 1000 || rate > 1536000 ||
        min_frames < 1 || min_frames > max_frames || max_frames > INT32_MAX) return false;
    if (!rs_varispeed_prepare(&s->varispeed, (float)rate) ||
        !rs_master_echo_prepare(&s->echo, (float)rate))
        return false;
    apply_values(s); apply_dsp_values(s);
    const unsigned previous_latency = total_latency(s);
    s->oversampling = s->applied[OVERSAMPLING] != 0;
    s->rate = (float)rate;
    if (!rs_dist_v2_tube_prepare_oversampling(s->dsp, s->rate, s->oversampling) ||
        !rs_dist_v2_tube_prepare_oversampling(s->loop_distort, s->rate, s->oversampling) ||
        !rs_master_eq_prepare(&s->master_eq, s->rate) ||
        !retro_space_prepare(s->space.dsp, s->rate) ||
        !retro_space_prepare(s->echo_space.dsp, s->rate) ||
        !retro_space_prepare_convolution(s->space.dsp) ||
        !retro_space_prepare_convolution(s->echo_space.dsp)) return false;
    if (!retro_digital_prepare(&s->digital.dsp, s->rate) ||
        !retro_digital_prepare(&s->echo_digital.dsp, s->rate)) return false;
    (void)rs_noise_comp_prepare(&s->space.duck, s->rate);
    (void)rs_noise_comp_prepare(&s->echo_space.duck, s->rate);
    reset_digital(&s->digital, 0);
    reset_digital(&s->echo_digital, 100);
    reset_space(&s->space, 0);
    reset_space(&s->echo_space, 1);
    rs_master_compressor_prepare(&s->input_compressor, s->rate);
    rs_master_compressor_prepare(&s->output_compressor, s->rate);
    rs_loudness_prepare(&s->loudness, s->rate);
    atomic_store(&s->match_target, float_bits(NAN));
    atomic_store(&s->match_reset, 0);
    atomic_store(&s->echo_pulses, 0);
    (void)rs_gain_prepare(&s->input_gain, s->rate);
    (void)rs_gain_prepare(&s->output_gain, s->rate);
    rs_stereo_width_prepare(&s->input_width, s->rate);
    rs_stereo_width_prepare(&s->output_width, s->rate);
    rs_master_clip_prepare(&s->master_clip, s->rate,
                           s->oversampling ? rs_dist_oversampling_factor(s->rate) : 1);
    s->bypass_delay = (rs_dist_delay){0};
    atomic_store_explicit(&s->restart_pending, 0, memory_order_relaxed);
    if (s->host_latency && previous_latency != total_latency(s))
        s->host_latency->changed(s->host);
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
    instance *s = self(plugin); apply_values(s); apply_dsp_values(s); rs_dist_v2_tube_reset(s->dsp);
    rs_gain_reset(&s->input_gain);
    rs_gain_reset(&s->output_gain);
    rs_stereo_width_reset(&s->input_width);
    rs_stereo_width_reset(&s->output_width);
    rs_master_eq_reset(&s->master_eq);
    rs_master_clip_reset(&s->master_clip);
    rs_varispeed_reset(&s->varispeed);
    rs_master_echo_reset(&s->echo);
    reset_digital(&s->digital, 0);
    reset_digital(&s->echo_digital, 100);
    reset_space(&s->space, 0);
    reset_space(&s->echo_space, 1);
    rs_dist_v2_tube_reset(s->loop_distort);
    rs_master_compressor_prepare(&s->input_compressor, s->rate);
    rs_master_compressor_prepare(&s->output_compressor, s->rate);
    rs_loudness_prepare(&s->loudness, s->rate);
    atomic_store(&s->match_target, float_bits(NAN));
    atomic_store(&s->match_reset, 0);
    atomic_store(&s->echo_pulses, 0);
    s->bypass_delay = (rs_dist_delay){0};
}
static void restart_loudness_measurement(instance *s) {
    rs_loudness_prepare(&s->loudness, s->rate);
    s->loudness.holdoff = (size_t)(3 * s->rate);
    atomic_store(&s->match_target, float_bits(NAN));
}

static void accept_event(instance *s, const clap_event_header_t *header, const clap_output_events_t *out) {
    if (!header || header->space_id != CLAP_CORE_EVENT_SPACE_ID || header->type != CLAP_EVENT_PARAM_VALUE ||
        header->size < sizeof(clap_event_param_value_t)) return;
    const clap_event_param_value_t *event = (const clap_event_param_value_t *)header;
    int i = index_for(event->param_id);
    if (i < 0 || event->note_id != -1 || event->port_index != -1 || event->channel != -1 || event->key != -1 ||
        !valid_value((unsigned)i, event->value)) return;
    if (i == MASTER_MATCH) {
        float gain;
        if (event->value != 0 && !value_at(s, BYPASS) &&
            rs_loudness_target(&s->loudness, value_at(s, MAGNITUDE), value_at(s, OUTPUT_GAIN), &gain)) {
            atomic_store(&s->values[OUTPUT_GAIN], float_bits(gain));
            restart_loudness_measurement(s);
            if (out) {
                clap_event_param_value_t change = *event;
                change.param_id = DISTORT_PARAM_BASE + OUTPUT_GAIN;
                change.cookie = NULL;
                change.value = gain;
                out->try_push(out, &change.header);
            }
#if defined(__APPLE__)
            request_editor_refresh(s);
#endif
        }
        return;
    }
    record_echo_pulse(s, (unsigned)i, (float)event->value);
    const unsigned bits = float_bits((float)event->value);
#if defined(__APPLE__)
    if (atomic_exchange_explicit(&s->values[i], bits, memory_order_relaxed) != bits)
        request_editor_refresh(s);
#else
    atomic_store_explicit(&s->values[i], bits, memory_order_relaxed);
#endif
    if (i == OVERSAMPLING)
        check_oversampling_restart(s);
}
static void process_wet(instance *s, float *left, float *right, size_t count) {
    rs_gain_process(&s->input_gain, left, right, count);
    rs_stereo_width_process(&s->input_width, left, right, count);
    rs_master_compressor_process(&s->input_compressor, s->compress, left, right, count);
    const float *v = s->applied;
    const double tempo = s->varispeed.tempo;
    rs_varispeed_process(&s->varispeed, (unsigned)v[VARISPEED_RATE], v[MAGNITUDE],
                         v[VARISPEED_MIX], ldexp(.25, (int)v[VARISPEED_RESYNC]), left, right, count);
    rs_dist_v2_tube_process(s->dsp, left, right, count);
    process_digital(s, &s->digital, v[DIGITAL_AMOUNT], v[DIGITAL_ENABLE] != 0, left, right, count);
    process_space(s, &s->space, v[SPACE_AMOUNT], v[SPACE_ENABLE] != 0, left, right, count);
    const unsigned pulses = atomic_exchange_explicit(&s->echo_pulses, 0, memory_order_relaxed);
    rs_master_echo_params first = s->echo_params;
    first.throw_gate |= (pulses & echo_throw_pulse) != 0;
    first.clear_gate |= (pulses & echo_clear_pulse) != 0;
    if (first.throw_gate != s->echo_params.throw_gate || first.clear_gate != s->echo_params.clear_gate) {
        rs_master_echo_process(&s->echo, &first, s->loop_distort, s->compress, tempo, left, right, 1);
        rs_master_echo_process(&s->echo, &s->echo_params, s->loop_distort, s->compress,
                               tempo, left + 1, right + 1, count - 1);
    } else {
        rs_master_echo_process(&s->echo, &s->echo_params, s->loop_distort, s->compress,
                               tempo, left, right, count);
    }
    rs_master_eq_process(&s->master_eq, left, right, count);
    rs_master_compressor_process(&s->output_compressor, s->compress, left, right, count);
    rs_stereo_width_process(&s->output_width, left, right, count);
    rs_master_clip_process(&s->master_clip, s->applied[MASTER_CLIP] != 0, left, right, count);
    rs_gain_process(&s->output_gain, left, right, count);
}
static void process_range(instance *s, const clap_process_t *p, uint32_t first, uint32_t last) {
    if (first == last) return;
    float **in = p->audio_inputs[0].data32, **out = p->audio_outputs[0].data32;
    for (unsigned c=0;c<2;++c)
        if (in[c]!=out[c]) memmove(out[c]+first,in[c]+first,(last-first)*sizeof(float));
    const unsigned delay = total_latency(s);
    const bool bypass = s->applied[BYPASS] != 0;
    for (uint32_t offset = first; offset < last;) {
        const uint32_t count = last - offset < RS_DIST_BLOCK ? last - offset : RS_DIST_BLOCK;
        const size_t bytes = count * sizeof(float);
        float *left = out[0] + offset, *right = out[1] + offset;
        float raw[2][RS_DIST_BLOCK], scratch[2][RS_DIST_BLOCK];
        memcpy(raw[0], left, bytes);
        memcpy(raw[1], right, bytes);
        if (bypass) {
            process_wet(s, left, right, count);
            memcpy(left, raw[0], bytes);
            memcpy(right, raw[1], bytes);
            rs_dist_delay_process(&s->bypass_delay, delay, left, right, count);
        } else {
            if (delay) {
                memcpy(scratch[0], left, bytes);
                memcpy(scratch[1], right, bytes);
                rs_dist_delay_process(&s->bypass_delay, delay, scratch[0], scratch[1], count);
            }
            process_wet(s, left, right, count);
            for (unsigned i = 0; i < count; ++i) {
                rs_loudness_process(&s->loudness, raw[0][i], raw[1][i], left[i], right[i]);
                if (!s->loudness.gated)
                    s->loudness.output_db = s->applied[OUTPUT_GAIN];
            }
        }
        offset += count;
    }
}
static void update_transport(rs_varispeed *state, const clap_event_transport_t *transport) {
    const uint32_t required = CLAP_TRANSPORT_HAS_TEMPO | CLAP_TRANSPORT_HAS_BEATS_TIMELINE |
                              CLAP_TRANSPORT_IS_PLAYING;
    const bool playing = transport && (transport->flags & required) == required &&
                         isfinite(transport->tempo) && transport->tempo > 0;
    if (!playing) {
        if (transport && (transport->flags & CLAP_TRANSPORT_HAS_TEMPO) &&
            isfinite(transport->tempo) && transport->tempo > 0)
            state->tempo = transport->tempo;
        state->playing = false;
        return;
    }
    const double beat = (double)transport->song_pos_beats / CLAP_BEATTIME_FACTOR;
    if (!state->playing || fabs(beat - state->beat) > .001)
        state->last_grid = -INFINITY;
    state->beat = beat;
    state->tempo = transport->tempo;
    state->tempo_inc = isfinite(transport->tempo_inc) ? transport->tempo_inc : 0;
    state->playing = true;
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
#if defined(__APPLE__)
    emit_editor_events(s, p->out_events);
#endif
    if (atomic_exchange(&s->match_reset, 0))
        restart_loudness_measurement(s);
    apply_values(s);
    update_transport(&s->varispeed, p->transport);
    uint32_t cursor = 0, count = p->in_events ? p->in_events->size(p->in_events) : 0;
    for (uint32_t i = 0; i < count; ++i) {
        const clap_event_header_t *e = p->in_events->get(p->in_events, i);
        if (!e || e->time < cursor || e->time > p->frames_count) continue;
        if (e->time > cursor) {
            apply_values(s); process_range(s, p, cursor, e->time); cursor = e->time;
        }
        if (e->space_id == CLAP_CORE_EVENT_SPACE_ID && e->type == CLAP_EVENT_TRANSPORT &&
            e->size >= sizeof(clap_event_transport_t))
            update_transport(&s->varispeed, (const clap_event_transport_t *)e);
        else
            accept_event(s, e, p->out_events);
    }
    apply_values(s);
    process_range(s, p, cursor, p->frames_count);
    float target = NAN;
    if (!s->applied[BYPASS])
        rs_loudness_target(&s->loudness, s->applied[MAGNITUDE], s->applied[OUTPUT_GAIN], &target);
    const unsigned old_match = atomic_exchange(&s->match_target, float_bits(target));
#if defined(__APPLE__)
    if (isfinite(bits_float(old_match)) != isfinite(target))
        request_editor_refresh(s);
#else
    (void)old_match;
#endif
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
    memset(info, 0, sizeof(*info)); info->id = 7000 + index;
    info->flags = index == OVERSAMPLING ? 0 : CLAP_PARAM_IS_AUTOMATABLE;
    if (stepped(index)) info->flags |= CLAP_PARAM_IS_STEPPED;
    if (index == CUT || index == CHARACTER || index == OVERSAMPLING ||
        index == MASTER_LOW_HARD || index == MASTER_HIGH_HARD || index == MASTER_TONE_MODE ||
        index == VARISPEED_RATE || index == VARISPEED_RESYNC || index == SPACE_TYPE)
        info->flags |= CLAP_PARAM_IS_ENUM;
    if (index == BYPASS) info->flags |= CLAP_PARAM_IS_BYPASS;
    info->min_value = parameters[index].low; info->max_value = parameters[index].high;
    info->default_value = parameters[index].initial;
    snprintf(info->name, sizeof(info->name), "%s", parameters[index].name);
    const bool global = index == BYPASS || index == MAGNITUDE || index >= OVERSAMPLING;
    snprintf(info->module, sizeof(info->module), "%s", ((index >= ECHO_ENABLE && index < MASTER_MATCH) || (index >= ECHO_THROW && index <= ECHO_INVERT) || index == ECHO_SPACE || index == ECHO_DIGITAL)
                 ? "Echo" : index >= DIGITAL_ENABLE ? "Digital" : index >= SPACE_ENABLE ? "Space" : global ? "Master" : "Distort");
    return true;
}
static bool CLAP_ABI param_value(const clap_plugin_t *p, clap_id id, double *value) {
    int i = index_for(id); if (i < 0 || !value) return false;
    *value = value_at(self(p), (unsigned)i); return true;
}
static const char *const *param_options(unsigned index) {
    if (index == CUT || index == DIGITAL_CUT) return filter_names;
    if (index == CHARACTER) return character_names;
    if (index == OVERSAMPLING || index == MASTER_EQ || index == MASTER_CLIP || index == ECHO_ENABLE || index == ECHO_SYNC ||
        index == ECHO_LINK || index == ECHO_SOLO || index == ECHO_SYNC_R || index == ECHO_THROW ||
        index == ECHO_CLEAR || index == ECHO_REVERSE || index == ECHO_INVERT || index == SPACE_ENABLE || index == DIGITAL_ENABLE) return on_off_names;
    if (index == MASTER_LOW_HARD || index == MASTER_HIGH_HARD) return slope_names;
    if (index == MASTER_TONE_MODE) return tone_modes;
    if (index == VARISPEED_RATE) return speed_names;
    if (index == VARISPEED_RESYNC) return resync_names;
    return NULL;
}
static bool CLAP_ABI param_text(const clap_plugin_t *p, clap_id id, double value, char *text, uint32_t capacity) {
    (void)p; int i = index_for(id);
    if (i < 0 || !text || capacity == 0 || !isfinite(value) ||
        value < parameters[i].low || value > parameters[i].high) return false;
    const char *const *options = param_options((unsigned)i);
    const char *option = i == SPACE_TYPE ? retro_space_type_name((unsigned)value) :
        options ? options[(unsigned)value] : NULL;
    const char *format = "%.9g";
    if (i == INPUT_GAIN || i == OUTPUT_GAIN) format = "%.9g dB";
    if (i == ECHO_PITCH) format = "%.9g st";
    if (i == INPUT_WIDTH || i == OUTPUT_WIDTH) format = "%.9g%%";
    int n = option ? snprintf(text, capacity, "%s", option) : snprintf(text, capacity, format, value);
    return n >= 0 && (uint32_t)n < capacity;
}
static bool CLAP_ABI param_parse(const clap_plugin_t *p, clap_id id, const char *text, double *value) {
    (void)p; int i = index_for(id);
    if (i < 0 || !text || !value) return false;
    const char *const *options = param_options((unsigned)i);
    if (i == SPACE_TYPE)
        for (unsigned option = 0; option < RETRO_SPACE_TYPE_COUNT; ++option)
            if (!strcmp(text, retro_space_type_name(option))) { *value = option; return true; }
    if (options)
        for (unsigned option = 0; option <= (unsigned)parameters[i].high; ++option)
            if (!strcmp(text, options[option])) { *value = option; return true; }
    char *end; double parsed = strtod(text, &end);
    float rounded = (float)parsed;
    if (end == text || !isfinite(parsed) || !isfinite(rounded) ||
        rounded < parameters[i].low || rounded > parameters[i].high) return false;
    if (*end && !((i == INPUT_GAIN || i == OUTPUT_GAIN) && !strcmp(end, " dB")) &&
        !((i == INPUT_WIDTH || i == OUTPUT_WIDTH) && !strcmp(end, "%")) &&
        !(i == ECHO_PITCH && !strcmp(end, " st"))) return false;
    *value = parsed < parameters[i].low ? parameters[i].low :
        parsed > parameters[i].high ? parameters[i].high : parsed;
    return true;
}
static void CLAP_ABI param_flush(const clap_plugin_t *p, const clap_input_events_t *in, const clap_output_events_t *out) {
    instance *s = self(p);
#if defined(__APPLE__)
    emit_editor_events(s, out);
#else
    (void)out;
#endif
    if (in) for (uint32_t i = 0, n = in->size(in); i < n; ++i) accept_event(s, in->get(in, i), out);
    apply_values(s);
}
static void encode32(unsigned char *out, uint32_t value) {
    for (unsigned i = 0; i < 4; ++i) out[i] = (unsigned char)(value >> (i * 8));
}
static uint32_t decode32(const unsigned char *in) {
    return (uint32_t)in[0] | (uint32_t)in[1] << 8 | (uint32_t)in[2] << 16 | (uint32_t)in[3] << 24;
}
enum {
    V7_PARAM_COUNT = MASTER_MATCH,
    V8_PARAM_COUNT = V7_PARAM_COUNT + SPACE_ENABLE - ECHO_FLUX,
    V9_PARAM_COUNT = V7_PARAM_COUNT + SPACE_PAN - ECHO_FLUX,
    V10_PARAM_COUNT = V7_PARAM_COUNT + SPACE_STRETCH - ECHO_FLUX,
    V11_PARAM_COUNT = V7_PARAM_COUNT + SPACE_TYPE - ECHO_FLUX,
    V12_PARAM_COUNT = V7_PARAM_COUNT + DIGITAL_ENABLE - ECHO_FLUX,
    V13_PARAM_COUNT = V7_PARAM_COUNT + DIGITAL_DRIVE - ECHO_FLUX,
    SAVED_PARAM_COUNT = V7_PARAM_COUNT + PARAM_COUNT - ECHO_FLUX,
    STATE_SIZE = 12 + SAVED_PARAM_COUNT * 8
};
static unsigned saved_parameter(unsigned record) {
    return record < V7_PARAM_COUNT ? record : ECHO_FLUX + (record - V7_PARAM_COUNT);
}
static bool CLAP_ABI save_state(const clap_plugin_t *p, const clap_ostream_t *stream) {
    unsigned char data[STATE_SIZE]; memcpy(data, "RSV2", 4);
    encode32(data + 4, 14); encode32(data + 8, SAVED_PARAM_COUNT);
    for (unsigned i = 0; i < SAVED_PARAM_COUNT; ++i) {
        unsigned parameter = saved_parameter(i);
        encode32(data + 12 + i * 8, 7000 + parameter);
        encode32(data + 16 + i * 8, float_bits(value_at(self(p), parameter)));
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
    if (memcmp(data, "RSV2", 4) ||
        !((version == 1 && count == V1_PARAM_COUNT) ||
          (version == 2 && count == V2_PARAM_COUNT) ||
          (version == 3 && count == V3_PARAM_COUNT) ||
          (version == 4 && count == V4_PARAM_COUNT) ||
          (version == 5 && count == V5_PARAM_COUNT) ||
          (version == 6 && count == V6_PARAM_COUNT) ||
          (version == 7 && count == V7_PARAM_COUNT) ||
          (version == 8 && count == V8_PARAM_COUNT) ||
          (version == 9 && count == V9_PARAM_COUNT) ||
          (version == 10 && count == V10_PARAM_COUNT) ||
          (version == 11 && count == V11_PARAM_COUNT) ||
          (version == 12 && count == V12_PARAM_COUNT) ||
          (version == 13 && count == V13_PARAM_COUNT) ||
          (version == 14 && count == SAVED_PARAM_COUNT))) return false;
    size_t size = 12 + count * 8;
    while (offset < size) {
        int64_t n = stream->read(stream, data + offset, size - offset);
        if (n <= 0 || (uint64_t)n > size - offset) return false;
        offset += (size_t)n;
    }
    float values[PARAM_COUNT];
    for (unsigned i = 0; i < PARAM_COUNT; ++i) values[i] = parameters[i].initial;
    if (version < 5) values[MASTER_CLIP] = 0;
    for (unsigned i = 0; i < count; ++i) {
        unsigned parameter = saved_parameter(i);
        if (decode32(data + 12 + i * 8) != 7000 + parameter) return false;
        values[parameter] = bits_float(decode32(data + 16 + i * 8));
        if (!valid_value(parameter, values[parameter])) return false;
    }
    instance *s = self(p);
    for (unsigned i = 0; i < PARAM_COUNT; ++i)
        atomic_store_explicit(&s->values[i], float_bits(values[i]), memory_order_relaxed);
    atomic_store(&s->echo_pulses, 0);
    check_oversampling_restart(s);
#if defined(__APPLE__)
    request_editor_refresh(s);
#endif
    /* Audio state is touched only by process/flush/activate/reset. */
    if (s->host_params) s->host_params->rescan(s->host, CLAP_PARAM_RESCAN_VALUES);
    return true;
}
static uint32_t CLAP_ABI latency(const clap_plugin_t *p) { return total_latency(self(p)); }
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
#if defined(__APPLE__)
    if (!strcmp(id, CLAP_EXT_GUI)) return &rs_distort_gui;
#endif
    return NULL;
}
static void CLAP_ABI on_main(const clap_plugin_t *p) {
#if defined(__APPLE__)
    instance *s = self(p);
    atomic_exchange_explicit(&s->editor_update_pending, 0, memory_order_acq_rel);
    if (atomic_load_explicit(&s->editor_visible, memory_order_relaxed))
        rs_distort_editor_refresh(p);
#else
    (void)p;
#endif
}
static uint32_t CLAP_ABI factory_count(const clap_plugin_factory_t *f) { (void)f; return 1; }
static const clap_plugin_descriptor_t *CLAP_ABI factory_descriptor(const clap_plugin_factory_t *f, uint32_t index) {
    (void)f; return index == 0 ? &descriptor : NULL;
}
static const clap_plugin_t *CLAP_ABI factory_create(const clap_plugin_factory_t *f, const clap_host_t *host, const char *id) {
    (void)f;
    if (!host || !clap_version_is_compatible(host->clap_version) || !id || strcmp(id, descriptor.id)) return NULL;
    instance *s = calloc(1, sizeof(*s)); if (!s) return NULL;
    s->host = host; s->dsp = rs_dist_v2_tube_create();
    s->loop_distort = rs_dist_v2_tube_create();
    s->space.dsp = retro_space_create();
    s->echo_space.dsp = retro_space_create();
    s->echo.process_return = process_echo_space;
    s->echo.return_context = s;
    s->echo.process_loop = process_echo_digital;
    s->echo.reset_loop = reset_echo_digital;
    s->echo.loop_context = s;
    s->digital.dsp.params = retro_digital_defaults();
    s->echo_digital.dsp.params = retro_digital_defaults();
    if (!s->dsp || !s->loop_distort || !s->space.dsp || !s->echo_space.dsp) {
        retro_space_destroy(s->space.dsp);
        retro_space_destroy(s->echo_space.dsp);
        rs_dist_v2_tube_destroy(s->dsp);
        rs_dist_v2_tube_destroy(s->loop_distort);
        free(s);
        return NULL;
    }
    atomic_init(&s->match_target, float_bits(NAN));
    atomic_init(&s->match_reset, 0);
    atomic_init(&s->echo_pulses, 0);
    atomic_init(&s->restart_pending, 0);
#if defined(__APPLE__)
    atomic_init(&s->editor_read, 0);
    atomic_init(&s->editor_write, 0);
    atomic_init(&s->editor_visible, 0);
    atomic_init(&s->editor_update_pending, 0);
#endif
    for (unsigned i = 0; i < PARAM_COUNT; ++i) {
        atomic_init(&s->values[i], float_bits(parameters[i].initial)); s->applied[i] = parameters[i].initial;
    }
    apply_dsp_values(s);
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
