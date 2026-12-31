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
#if RETRO_RACK_NATIVE
#include "wobble_slot.h"
#include "audio_activity.h"
#include "engine_prepare.h"
#include "graph_wake.h"
#include "patchbay.h"
#include "magnetic_v2.h"
#include "focus_stream.h"
#include "loss_flux_v2.h"
#include "codec_stereo_v2.h"
#include "codec_flux_v2.h"
#include "noise_assets_v2.h"
#include "space_assets_v2.h"
#include "asset_directory.h"
#include "noise_flux_v2.h"
#include "noise_playback_v2.h"
#include "noise_follow.h"
#include "noise_tone.h"
#include "master_dynamics_v2.h"
#include "master_loudness_v2.h"
#include "master_match_v2.h"
#endif
#include <float.h>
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
#if RETRO_RACK_NATIVE
    {"Rack Order", 12345, 54321, 12345}, {"Enable", 0, 1, 0}, {"Amount", 0, 1, 0},
    {"Balance", 0, 1, .5f}, {"Flux", 0, 1, 0}, {"Stereo", 0, 1, 0},
    {"Mix", 0, 1, 1}, {"Warp", 0, 1, .5f}, {"Morph", 0, 1, 0},
    {"Wow Rate", 0, 1, .2f}, {"Flutter Rate", 0, 1, .294f},
    {"Wow Shape", 0, 11, 1}, {"Flutter Shape", 0, 11, 1},
    {"Focus Low", 20, 20000, 20}, {"Focus High", 20, 20000, 20000},
    {"Wow Sync", 0, 1, 0}, {"Flutter Sync", 0, 1, 0},
    {"Wow Period", .0625f, 6, 1}, {"Flutter Period", .01171875f, .125f, .03125f}, {"Wobble", 0, 1, 0},
    {"Enable", 0, 1, 0}, {"Amount", 0, 1, 0}, {"Balance", 0, 1, .5f},
    {"Dropouts", 0, 1, 0}, {"Flux", 0, 1, 0}, {"Rate", 0, 1, .5f},
    {"Stereo", 0, 1, 0}, {"Loss", 0, 1, 0},
    {"Enable", 0, 1, 0}, {"Amount", 0, 1, 0}, {"Type", 0, RS_NOISE_V2_TYPES - 1, 0},
    {"Tone", 0, 1, .5f}, {"Follow", 0, 1, 0}, {"Duck", 0, 1, 0},
    {"Flux", 0, 1, 0}, {"Pre / Post", 0, 1, .5f},
    {"Low Cut", 20, 20000, 20}, {"High Cut", 20, 20000, 20000},
    {"Shape", 0, 11, 1}, {"Warp", .2f, .8f, .5f}, {"Morph", 0, .8f, 0},
    {"Volume / Filter", 0, 1, 0}, {"Period", .0078125f, .125f, .0625f}, {"Tempo Sync", 0, 1, 0},
    {"Focus Low", 20, 20000, 20}, {"Focus High", 20, 20000, 20000},
    {"Filter Minimum", 20, 5000, 300}, {"Filter Resonance", .5f, 10, .707f},
    {"Synced Period L", .03125f, 2, .125f}, {"Synced Period R", .03125f, 2, .125f},
    {"Mode", 0, 1, 1}, {"Dropout Mode", 0, 1, 0}, {"Stretch", 0, 1, 0},
    {"Blur", 0, 1, 0}, {"Mix", 0, 1, 1}, {"Filter Mode", 0, 1, 1},
    {"Loop Loss Mode", 0, 1, 1},
    {"Tone Filter 1 IR", 0, RS_TONE_V2_TYPES - 1, RS_TONE_V2_DEFAULT_1},
    {"Tone Filter 2 IR", 0, RS_TONE_V2_TYPES - 1, RS_TONE_V2_DEFAULT_2},
#endif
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
    .clap_version = CLAP_VERSION_INIT, .id = RETRO_RACK_NATIVE ? "local.retro-study.color-rack-native" : "local.retro-study.distort",
    .name = RETRO_RACK_NATIVE ? "Retro Study Color Rack Native" : "Retro Study Distort", .vendor = "Retro Study", .url = "",
    .manual_url = "", .support_url = "", .version = RETRO_RACK_NATIVE ? "0.3.0" : "0.27.0",
    .description = RETRO_RACK_NATIVE ? "Movable five-slot rack with fixed pre/post Noise, Wobble, Magnetic and Codec Loss, and master and Echo effects." : "Retro-style distortion with nine characters, stereo width, master EQ and soft clipping.",
    .features = features,
};
typedef struct {
    retro_space *dsp;
    rs_space_macro macro;
    rs_noise_comp duck;
    float pan, width;
    unsigned remaining;
#if RETRO_RACK_NATIVE
    float ir_gain, ir_step;
    unsigned ir_frame;
#endif
} space_slot;

typedef struct {
    retro_digital dsp;
    retro_digital_preamp preamp;
    rs_digital_flux flux;
    unsigned remaining;
    bool initialized;
} digital_slot;

#if RETRO_RACK_NATIVE
typedef struct {
    rs_magnetic_v2 *dsp;
    rs_codec_stereo_v2 *codec;
    rs_codec_flux_v2 codec_flux;
    rs_loss_flux_v2 macro;
    rs_focus_stream focus;
    float sample_rate;
    unsigned remaining;
} loss_slot;
typedef struct { float audio[2][8192]; unsigned cursor; } codec_delay;
static void codec_delay_process(codec_delay *s,unsigned delay,float *left,float *right,size_t frames){
    if (!delay) return;
    for (size_t i=0;i<frames;++i) {
        unsigned cursor=s->cursor;
        float l=s->audio[0][cursor],r=s->audio[1][cursor];
        s->audio[0][cursor]=left[i];s->audio[1][cursor]=right[i];
        left[i]=l;right[i]=r;s->cursor=(cursor+1)&(delay-1);
    }
}
typedef struct {
    rs_noise_supplier_v2 player;
    rs_noise_tone tone;
    rs_noise_follow follow;
    rs_noise_comp duck;
    retro_wobble_focus cut;
    rs_noise_flux_v2 flux;
    rs_noise_level_v2 level;
    rs_dist_delay delay;
    unsigned type;
} noise_slot;
#endif
typedef struct {
    clap_plugin_t plugin;
    const clap_host_t *host;
    const clap_host_params_t *host_params;
    const clap_host_latency_t *host_latency;
    atomic_uint values[PARAM_COUNT];
    atomic_uint restart_pending;
    atomic_uint state_epoch;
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
#if RETRO_RACK_NATIVE
    rs_wobble_slot *wobble, *echo_wobble;
    loss_slot loss, echo_loss;
    codec_delay codec_bypass, codec_post_noise;
    unsigned codec_latency;
    bool loss_mode_codec, echo_loss_mode_codec;
    const rs_noise_assets_v2 *noise_assets;
    int32_t noise_seek_seed;
    char *space_assets_dir;
    unsigned prepared_tone[2];
    struct {
        atomic_int phase;
        rs_tone_convolution staged;
        unsigned type, left;
        float gain;
    } tone_swap[2];
    unsigned prepared_space_type;
    float prepared_space_decay, prepared_space_stretch;
    struct {
        atomic_int phase;
        retro_space *staged[2];
        unsigned type;
        float decay, stretch;
        unsigned fade_batches, fade_left;
        float fade_gain;
    } space_swap;
    noise_slot noise_pre, noise_post;
    unsigned rack_order[5];
    rs_patchbay_transition patchbay;
    rs_graph_gain_conn bypass_wet_conn, bypass_dry_conn;
    rs_master_dynamics_v2 input_dynamics_v2, output_dynamics_v2;
    rs_master_loudness_v2 in_loudness_v2, out_loudness_v2;
    rs_master_match_v2 match_v2;
    float presence_peak, presence_release;
    double match_elapsed_sec;
    atomic_uint render_mode;
    int prepared_offline;
    rs_engine_prepared engine_prepared;
    float rack_gains[64];
    float batch_input[2][64], batch_output[2][64];
    unsigned batch_fill;
    double batch_beat, batch_tempo, batch_tempo_inc;
    bool batch_playing, timeline_playing;
    double timeline_beat, timeline_tempo, timeline_inc;
    uint32_t loop_cursor;
    uint64_t input_frames, timeline_frame;
#endif
#if defined(__APPLE__) && !RETRO_RACK_NATIVE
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
#if RETRO_RACK_NATIVE
    if (i == TONE_FILTER_1_IR || i == TONE_FILTER_2_IR) return true;
    if (i == LOSS_MODE || i == ECHO_LOSS_MODE || i == CODEC_DROPOUT_MODE || i == CODEC_FILTER_MODE ||
        i == RACK_ORDER || i == WOBBLE_ENABLE || i == WOBBLE_STEREO ||
        i == WOBBLE_WOW_SHAPE || i == WOBBLE_FLUTTER_SHAPE || i == WOBBLE_WOW_SYNC ||
        i == WOBBLE_FLUTTER_SYNC || i == LOSS_ENABLE || i == LOSS_STEREO || i == NOISE_ENABLE || i == NOISE_TYPE || i == LOSS_SHAPE || i == LOSS_SYNC) return true;
#endif
    return i == ENABLE || i == BYPASS || i == CUT || i == CHARACTER || i == OVERSAMPLING ||
        i == MASTER_EQ || i == MASTER_LOW_HARD || i == MASTER_HIGH_HARD || i == MASTER_TONE_MODE ||
        i == MASTER_CLIP || i == VARISPEED_RATE || i == VARISPEED_RESYNC ||
        i == ECHO_ENABLE || i == ECHO_SYNC || i == ECHO_LINK || i == ECHO_SOLO || i == ECHO_SYNC_R ||
        i == MASTER_MATCH || i == ECHO_THROW || i == ECHO_CLEAR || i == ECHO_REVERSE || i == ECHO_INVERT || i == SPACE_ENABLE || i == SPACE_TYPE || i == DIGITAL_ENABLE || i == DIGITAL_CUT;
}
static bool valid_value(unsigned i, double value) {
#if RETRO_RACK_NATIVE
    if (i == RACK_ORDER) {
        return isfinite(value) && value == floor(value) && value >= 12345 && value <= 54321 &&
            rs_patchbay_valid((unsigned)value);
    }
#endif
    return i < PARAM_COUNT && isfinite(value) && value >= parameters[i].low && value <= parameters[i].high
        && (!stepped(i) || value == floor(value));
}
static int index_for(clap_id id) {
    return id >= DISTORT_PARAM_BASE && id < DISTORT_PARAM_BASE + PARAM_COUNT
        ? (int)(id - DISTORT_PARAM_BASE) : -1;
}
static void check_config_restart(instance *s) {
    unsigned epoch = atomic_load_explicit(&s->state_epoch, memory_order_seq_cst);
    if (epoch & 1u) return;
    bool changed = (value_at(s, OVERSAMPLING) != 0) != s->oversampling &&
                   rs_dist_oversampling_factor(s->rate) > 1;
#if RETRO_RACK_NATIVE
    bool wants_codec = value_at(s, LOSS_MODE) != 0;
    bool wants_echo_codec = value_at(s, ECHO_LOSS_MODE) != 0;
    bool enabled = value_at(s, LOSS_ENABLE) != 0;
    changed |= wants_codec != s->loss_mode_codec || (wants_codec && enabled) != (s->codec_latency != 0) ||
        wants_echo_codec != s->echo_loss_mode_codec ||
        (wants_echo_codec && enabled) != (s->echo.extra_loop_latency != 0);
#endif
    if (epoch != atomic_load_explicit(&s->state_epoch, memory_order_seq_cst)) return;
    if (s->active && changed && !atomic_exchange_explicit(&s->restart_pending, 1, memory_order_relaxed))
        s->host->request_restart(s->host);
}
enum { echo_throw_pulse = 1u, echo_clear_pulse = 2u };

static void record_echo_pulse(instance *s, unsigned parameter, float value) {
    if (value != 0 && (parameter == ECHO_THROW || parameter == ECHO_CLEAR))
        atomic_fetch_or_explicit(&s->echo_pulses,
            parameter == ECHO_THROW ? echo_throw_pulse : echo_clear_pulse, memory_order_relaxed);
}

#if defined(__APPLE__) && !RETRO_RACK_NATIVE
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
            check_config_restart(s);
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
#if RETRO_RACK_NATIVE
static void reset_noise(instance *s, noise_slot *slot, int offset) {
    memset(slot, 0, sizeof(*slot)); slot->type = UINT32_MAX;
    (void)rs_noise_tone_prepare(&slot->tone, s->rate);
    (void)rs_noise_follow_prepare(&slot->follow, s->rate);
    (void)rs_noise_comp_prepare(&slot->duck, s->rate);
    (void)retro_wobble_focus_prepare(&slot->cut, s->rate);
    (void)rs_noise_flux_v2_reset(&slot->flux, offset);
    (void)rs_noise_level_v2_prepare(&slot->level, s->rate);
}
static void process_noise(instance *s, noise_slot *slot, const float side[2][64],
                           float noise[2][64], bool post) {
    const float *v = s->applied;
    unsigned type = (unsigned)v[NOISE_TYPE];
    bool enabled = v[NOISE_ENABLE] != 0 && v[NOISE_AMOUNT] * v[MAGNITUDE] > 0;
    rs_noise_flux_v2_controls controls = {v[MAGNITUDE], v[NOISE_AMOUNT], v[NOISE_FLUX], v[NOISE_TONE],
        enabled};
    rs_noise_flux_v2_settings settings; rs_noise_flux_v2_targets target;
    (void)rs_noise_flux_v2_configure(&controls, &settings);
    (void)rs_noise_flux_v2_tick(&slot->flux, s->rate, &settings);
    memset(noise, 0, 2 * 64 * sizeof(float));
    if (enabled && type != slot->type) {
        slot->player = (rs_noise_supplier_v2){0};
        (void)rs_noise_assets_v2_prepare(s->noise_assets, type, s->rate, s->noise_seek_seed,
                                        &slot->player);
        slot->type = type;
    }
    if (enabled && slot->player.read) {
        (void)rs_noise_flux_v2_apply(&slot->flux, &controls, &target);
        (void)rs_noise_tone_set(&slot->tone, target.tone);
        (void)rs_noise_follow_set(&slot->follow, v[NOISE_FOLLOW]);
        rs_noise_follow_set_playing(&slot->follow, s->batch_playing);
        float follow[64];
        rs_noise_follow_process_v2(&slot->follow, side[0], side[1], follow, 64);
        (void)rs_noise_supplier_v2_process(&slot->player, 64, noise[0], noise[1]);
        rs_noise_tone_process(&slot->tone, noise[0], noise[1], 64);
        float gain = target.level > 0 ? powf(10, retro_scale_fit3(target.level, -78, 0, -12) * .05f) : 0;
        gain = rs_noise_level_v2_tick(&slot->level, gain);
        for (unsigned i = 0; i < 64; ++i) {
            noise[0][i] *= follow[i]; noise[1][i] *= follow[i];
            noise[0][i] *= gain; noise[1][i] *= gain;
        }
    } else if (!enabled) {
        rs_noise_level_v2_reset(&slot->level);
    }
    if (post) {
        rs_dist_delay_process(&slot->delay, rs_dist_v2_tube_latency(s->dsp), noise[0], noise[1], 64);
        codec_delay_process(&s->codec_post_noise,s->codec_latency,noise[0],noise[1],64);
    }
    float remainder[2][64];
    (void)retro_wobble_focus_set(&slot->cut, v[NOISE_LOW], v[NOISE_HIGH]);
    (void)retro_wobble_focus_process(&slot->cut, noise[0], noise[1], remainder[0], remainder[1], 1);
    rs_noise_comp_params duck = rs_noise_comp_defaults();
    duck.enable = enabled && v[NOISE_DUCK] > 0; duck.threshold = v[NOISE_DUCK];
    duck.ratio = .5f; duck.averaging = 0; duck.gain_comp = 0;
    duck.attack = 0; duck.release = .2f; duck.highpass = 1;
    (void)rs_noise_comp_set(&slot->duck, &duck);
    rs_noise_comp_process(&slot->duck, noise[0], noise[1], side[0], side[1], 64);
    if (!enabled) memset(noise, 0, 2 * 64 * sizeof(float));
}
static void configure_rack(instance *s) {
    const float *v = s->applied;
    if (s->patchbay.routing.code) (void)rs_patchbay_request(&s->patchbay, (unsigned)v[RACK_ORDER]);
    else {
        rs_patchbay plan;
        if (rs_patchbay_set(&plan, (unsigned)v[RACK_ORDER])) memcpy(s->rack_order, plan.slot, sizeof(s->rack_order));
    }
    rs_wobble_slot_params p = rs_wobble_slot_defaults();
    p.controls = (rs_wobble_flux_v2_controls){.magnitude = v[MAGNITUDE], .amount = v[WOBBLE_AMOUNT],
        .balance = v[WOBBLE_BALANCE], .flux = v[WOBBLE_FLUX], .warp = v[WOBBLE_WARP],
        .morph = v[WOBBLE_MORPH], .module_enabled = (int)v[WOBBLE_ENABLE],
        .stereo = (int)v[WOBBLE_STEREO], .feedback_gate = 1};
    p.mix = v[WOBBLE_MIX]; p.rate[0] = v[WOBBLE_WOW_RATE]; p.rate[1] = v[WOBBLE_FLUTTER_RATE];
    p.low_hz = v[WOBBLE_LOW]; p.high_hz = v[WOBBLE_HIGH];
    p.shape[0] = (unsigned)v[WOBBLE_WOW_SHAPE]; p.shape[1] = (unsigned)v[WOBBLE_FLUTTER_SHAPE];
    (void)rs_wobble_slot_set(s->wobble, &p);
    p.controls.amount = v[ECHO_WOBBLE]; p.controls.module_enabled = v[ECHO_WOBBLE] > 0;
    p.controls.feedback_gate = v[ECHO_ENABLE] != 0;
    (void)rs_wobble_slot_set(s->echo_wobble, &p);
}
static void reset_loss(instance *s, loss_slot *slot, int offset) {
    rs_magnetic_v2_params p = rs_magnetic_v2_defaults();
    p.filter_xfade = s->applied[LOSS_FILTER];
    (void)rs_magnetic_v2_set(slot->dsp, &p);
    rs_magnetic_v2_reset(slot->dsp);
    if (slot->sample_rate) (void)rs_focus_stream_prepare(&slot->focus, slot->sample_rate);
    (void)rs_loss_flux_v2_reset(&slot->macro, offset);
    (void)rs_codec_flux_v2_reset(&slot->codec_flux, offset);
    if(slot->codec) (void)rs_codec_stereo_v2_reset(slot->codec,offset?2:0,0);
    slot->remaining = 0;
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
#if RETRO_RACK_NATIVE
    p.enabled = v[ECHO_DISTORT] > 0;
#endif
    rs_dist_v2_tube_set(s->loop_distort, &p);
    rs_dist_v2_tube_set_model(s->loop_distort, character_ids[(unsigned)v[CHARACTER]], v[FLUX]);
    rs_dist_v2_tube_set_overload(s->loop_distort, v[OVERLOAD]);
    s->compress = rs_master_compressor_map(v[MASTER_COMPRESS] * v[MAGNITUDE]);
#if RETRO_RACK_NATIVE
    rs_master_dynamics_v2_set(&s->input_dynamics_v2, v[MASTER_COMPRESS] * v[MAGNITUDE]);
    rs_master_dynamics_v2_set(&s->output_dynamics_v2, v[MASTER_COMPRESS] * v[MAGNITUDE]);
    s->echo.compress_amount = v[MASTER_COMPRESS] * v[MAGNITUDE];
#endif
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
#if RETRO_RACK_NATIVE
    s->echo_params.time_l = v[ECHO_SYNC] != 0 ? 4 * v[ECHO_PERIOD_L] : v[ECHO_TIME_L];
    s->echo_params.time_r = v[ECHO_SYNC_R] != 0 ? 4 * v[ECHO_PERIOD_R] : v[ECHO_TIME_R];
#endif
    s->master_clip.target = fminf(v[MAGNITUDE] * 10, 1);
#if RETRO_RACK_NATIVE
    configure_rack(s);
#endif
}
static void apply_values(instance *s) {
    /* A state load publishes many controls from the main thread. Keep the
     * previous DSP snapshot if this batch overlaps that transaction. */
    unsigned epoch = atomic_load_explicit(&s->state_epoch, memory_order_seq_cst);
    if (epoch & 1u) return;
    float v[PARAM_COUNT];
    for (unsigned i=0;i<PARAM_COUNT;++i)
        v[i]=bits_float(atomic_load_explicit(&s->values[i],memory_order_seq_cst));
    if (epoch != atomic_load_explicit(&s->state_epoch, memory_order_seq_cst)) return;
    if (!memcmp(v,s->applied,sizeof(v))) return;
    memcpy(s->applied,v,sizeof(v)); apply_dsp_values(s);
}
static void reset_space(space_slot *slot, int32_t seed) {
    rs_space_macro_reset(&slot->macro, seed);
    retro_space_reset(slot->dsp);
    rs_noise_comp_reset(&slot->duck);
    slot->remaining = 0;
}

#if RETRO_RACK_NATIVE
static void settle_space_controls(instance *s, space_slot *slot, bool loop) {
    const float *v = s->applied;
    retro_space_params p = retro_space_defaults();
    p.enable = loop ? v[ECHO_SPACE] > 0 : v[SPACE_ENABLE] != 0;
    bool captured = s->space_assets_dir && s->prepared_space_type;
    p.decay = captured?s->prepared_space_decay:v[SPACE_DECAY];
    p.pre_delay_ms = v[SPACE_PREDELAY];
    p.stereo_mode = p.dual_mono = 1;
    p.dampen_hz = v[SPACE_LOW] > 20 ? v[SPACE_LOW] : 0;
    p.soften_hz = v[SPACE_HIGH] < 20000 ? v[SPACE_HIGH] : 22050;
    rs_space_macro_apply(&slot->macro, v[MAGNITUDE], loop ? v[ECHO_SPACE] : v[SPACE_AMOUNT], v[SPACE_FLUX], &p);
    (void)retro_space_set(slot->dsp, &p);
    (void)retro_space_set_stretch(slot->dsp, captured?s->prepared_space_stretch:v[SPACE_STRETCH]);
    (void)retro_space_set_type(slot->dsp, s->space_assets_dir?s->prepared_space_type:(unsigned)v[SPACE_TYPE]);
}

enum { IR_IDLE, IR_REQUESTED, IR_READY, IR_RETIRED };

static void log_capture_failure(instance *s, clap_log_severity severity, const char *message) {
    const clap_host_log_t *log = s->host->get_extension(s->host, CLAP_EXT_LOG);
    if (log)
        log->log(s->host, severity, message);
}

static void release_tone_swaps(instance *s) {
    for (unsigned i = 0; i < 2; ++i) {
        rs_tone_convolution_clear(&s->tone_swap[i].staged);
        atomic_store_explicit(&s->tone_swap[i].phase, IR_IDLE, memory_order_relaxed);
    }
}

static void prepare_tone_swaps(instance *s) {
    for (unsigned i = 0; i < 2; ++i) {
        int phase = atomic_load_explicit(&s->tone_swap[i].phase, memory_order_acquire);
        if (phase == IR_RETIRED) {
            rs_tone_convolution_clear(&s->tone_swap[i].staged);
            atomic_store_explicit(&s->tone_swap[i].phase, IR_IDLE, memory_order_release);
        }
        if (phase == IR_REQUESTED && s->active) {
            unsigned types[2] = {0, 0};
            types[i] = s->tone_swap[i].type;
            bool ready = rs_tone_assets_v2_prepare(s->space_assets_dir, &s->tone_swap[i].staged,
                                                   s->rate, types);
            if (!ready)
                log_capture_failure(s, CLAP_LOG_WARNING, "Could not load the requested Tone capture. The current capture remains active.");
            atomic_store_explicit(&s->tone_swap[i].phase, ready ? IR_READY : IR_IDLE, memory_order_release);
        }
    }
}

static void tick_tone_swaps(instance *s) {
    rs_tone_convolution *tone = &s->master_eq.convolution;
    unsigned batches = s->space_swap.fade_batches;
    for (unsigned i = 0; i < 2; ++i) {
        unsigned type = (unsigned)s->applied[TONE_FILTER_1_IR + i];
        int phase = atomic_load_explicit(&s->tone_swap[i].phase, memory_order_acquire);
        float start = s->tone_swap[i].gain, end = start;
        if (phase == IR_READY) {
            bool obsolete = type != s->tone_swap[i].type;
            bool adopt = start == 0 && !obsolete;
            if (obsolete) {
                s->tone_swap[i].type = s->prepared_tone[i];
                if (start < 1)
                    s->tone_swap[i].left = batches - s->tone_swap[i].left;
            }
            if (adopt) {
                rs_tone_convolution_slot old = tone->slots[i];
                tone->slots[i] = s->tone_swap[i].staged.slots[i];
                s->tone_swap[i].staged.slots[i] = old;
                s->prepared_tone[i] = s->tone_swap[i].type;
                s->tone_swap[i].left = batches;
            }
            if (obsolete || adopt) {
                atomic_store_explicit(&s->tone_swap[i].phase, IR_RETIRED, memory_order_release);
                s->host->request_callback(s->host);
                phase = IR_RETIRED;
            } else {
                if (!s->tone_swap[i].left) s->tone_swap[i].left = batches;
                end = (float)--s->tone_swap[i].left / (float)batches;
            }
        }
        if (phase != IR_READY && s->tone_swap[i].left)
            end = 1 - (float)--s->tone_swap[i].left / (float)batches;
        if (phase == IR_IDLE && end == 1 && type != s->tone_swap[i].type) {
            s->tone_swap[i].type = type;
            if (type != s->prepared_tone[i]) {
                atomic_store_explicit(&s->tone_swap[i].phase, IR_REQUESTED, memory_order_release);
                s->host->request_callback(s->host);
            }
        }
        tone->fade_start[i] = start;
        tone->fade_step[i] = (end - start) * (1.f / 64);
        s->tone_swap[i].gain = end;
    }
}

static void release_space_swap(instance *s) {
    for (unsigned i = 0; i < 2; ++i) {
        retro_space_destroy(s->space_swap.staged[i]);
        s->space_swap.staged[i] = NULL;
    }
}

static void prepare_space_swap(instance *s) {
    int phase = atomic_load_explicit(&s->space_swap.phase, memory_order_acquire);
    if (phase == IR_RETIRED) {
        release_space_swap(s);
        atomic_store_explicit(&s->space_swap.phase, IR_IDLE, memory_order_release);
    }
    if (phase != IR_REQUESTED || !s->active)
        return;
    retro_space_params params = retro_space_defaults();
    params.decay = s->space_swap.decay;
    bool ready = true;
    for (unsigned i = 0; i < 2 && ready; ++i) {
        retro_space *slot = s->space_swap.staged[i] = retro_space_create();
        ready = slot && retro_space_prepare(slot, s->rate) &&
            retro_space_prepare_convolution(slot) && retro_space_set(slot, &params) &&
            retro_space_set_stretch(slot, s->space_swap.stretch);
    }
    if (ready)
        ready = rs_space_assets_v2_prepare(s->space_assets_dir, s->space_swap.type,
                                          s->space_swap.staged[0], s->space_swap.staged[1]);
    if (!ready) {
        release_space_swap(s);
        log_capture_failure(s, CLAP_LOG_WARNING, "Could not load the requested Space capture. The current capture remains active.");
    }
    atomic_store_explicit(&s->space_swap.phase, ready ? IR_READY : IR_IDLE, memory_order_release);
}

static void tick_space_swap(instance *s) {
    unsigned type = (unsigned)s->applied[SPACE_TYPE];
    float decay = s->applied[SPACE_DECAY], stretch = s->applied[SPACE_STRETCH];
    int phase = atomic_load_explicit(&s->space_swap.phase, memory_order_acquire);
    bool current_request = s->space_swap.type == type && s->space_swap.decay == decay &&
                           s->space_swap.stretch == stretch;
    unsigned batches = s->space_swap.fade_batches;
    float start = s->space_swap.fade_gain, end = start;
    if (phase == IR_READY && !current_request) {
        s->space_swap.type = s->prepared_space_type;
        s->space_swap.decay = s->prepared_space_decay;
        s->space_swap.stretch = s->prepared_space_stretch;
        if (start < 1)
            s->space_swap.fade_left = batches - s->space_swap.fade_left;
        atomic_store_explicit(&s->space_swap.phase, IR_RETIRED, memory_order_release);
        s->host->request_callback(s->host);
        phase = IR_RETIRED;
    }
    if (phase == IR_READY) {
        if (!s->space_swap.fade_left && start == 0) {
            unsigned next = s->space_swap.type;
            retro_space_adopt_capture(s->space.dsp, s->space_swap.staged[0], next);
            retro_space_adopt_capture(s->echo_space.dsp, s->space_swap.staged[1], next);
            s->prepared_space_type = next;
            s->prepared_space_decay = s->space_swap.decay;
            s->prepared_space_stretch = s->space_swap.stretch;
            s->space.remaining = s->echo_space.remaining = 0;
            atomic_store_explicit(&s->space_swap.phase, IR_RETIRED, memory_order_release);
            s->host->request_callback(s->host);
            s->space_swap.fade_left = batches;
            phase = IR_RETIRED;
        } else {
            if (!s->space_swap.fade_left)
                s->space_swap.fade_left = batches;
            end = (float)--s->space_swap.fade_left / (float)batches;
        }
    }
    if (phase != IR_READY && s->space_swap.fade_left)
        end = 1 - (float)--s->space_swap.fade_left / (float)batches;
    if (phase == IR_IDLE && end == 1 && !current_request) {
        s->space_swap.type = type;
        s->space_swap.decay = decay;
        s->space_swap.stretch = stretch;
        if (type != s->prepared_space_type ||
            (type && (decay != s->prepared_space_decay || stretch != s->prepared_space_stretch))) {
            atomic_store_explicit(&s->space_swap.phase, IR_REQUESTED, memory_order_release);
            s->host->request_callback(s->host);
        }
    }
    s->space.ir_gain = s->echo_space.ir_gain = start;
    s->space.ir_step = s->echo_space.ir_step = (end - start) * (1.f / 64);
    s->space.ir_frame = s->echo_space.ir_frame = 0;
    s->space_swap.fade_gain = end;
}
#endif
static void space_wet_stage(void *context, float *left, float *right, float side_l, float side_r) {
    space_slot *slot = context;
#if RETRO_RACK_NATIVE
    if (slot->ir_frame < 64) ++slot->ir_frame;
    float gain = slot->ir_gain + (float)slot->ir_frame * slot->ir_step;
    *left *= gain;
    *right *= gain;
#endif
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
    float decay=v[SPACE_DECAY],stretch=v[SPACE_STRETCH];
    unsigned type=(unsigned)v[SPACE_TYPE];
#if RETRO_RACK_NATIVE
    if(s->space_assets_dir){
        type=s->prepared_space_type;
        if(type){decay=s->prepared_space_decay;stretch=s->prepared_space_stretch;}
    }
#endif
    while (count) {
        if (!slot->remaining) {
            retro_space_params params = retro_space_defaults();
            params.enable = enabled;
            params.decay = decay;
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
            (void)retro_space_set_stretch(slot->dsp, stretch);
            (void)retro_space_set_type(slot->dsp, type);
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

#if RETRO_RACK_NATIVE
static void process_codec(instance *s, loss_slot *slot, float amount,
                          float *left, float *right, size_t count) {
    if (!slot->codec) {
        return;
    }
    const float *values = s->applied;
    bool is_loop = (slot == &s->echo_loss);
    while (count) {
        if (!slot->remaining) {
            rs_codec_flux_controls_v2 flux_in = {
                values[MAGNITUDE], amount, values[LOSS_FLUX], values[LOSS_BALANCE],
                1, 1, !is_loop || values[ECHO_ENABLE] != 0
            };
            rs_codec_flux_targets_v2 target;
            (void)rs_codec_flux_v2_tick(&slot->codec_flux, s->rate, &flux_in, &target);

            float scaled = amount * values[MAGNITUDE];
            bool frozen = values[CODEC_DROPOUT_MODE] != 0;
            float macro_gate = rs_relation_from_to(scaled, 0.0f, 0.1f, 0.0f, 1.0f, 0.75f);
            float drop = rs_relation_from_to_knob(values[LOSS_DROPOUTS], 0.0f, 0.18f, 1.0f, 0.2f, 0.3f);
            float loss = drop * (frozen ? 1.0f : 0.2f) * macro_gate;
            float bin_weight = rs_relation_from_to(scaled, 0.0f, 0.5f, 0.0f, 1.0f, 0.75f);
            float low_hz = values[LOSS_LOW];
            float high_hz = values[LOSS_HIGH];
            if (values[CODEC_FILTER_MODE] != 0) {
                low_hz = 20.0f * powf(low_hz / 20.0f, bin_weight);
                high_hz = 20000.0f * powf(high_hz / 20000.0f, bin_weight);
            }
            float blur = values[CODEC_BLUR];
            float phase = rs_relation_from_to(blur, 0.0f, 0.75f, 0.0f, 1.0f, 0.75f) *
                          rs_relation_from_to(scaled, 0.0f, 0.75f, 0.0f, 1.0f, 0.75f);
            float stretch = rs_relation_from_to(scaled, 0.0f, 0.5f, 0.0f, 1.0f, 0.7f) *
                            values[CODEC_STRETCH];
            float lossy_db = retro_scale_fit3(target.lossy_weight * scaled, 0.0f, 8.0f, 0.1f);
            float formant_db = retro_scale_fit3(target.formant_weight * scaled, 0.0f, 1.5f, 0.1f);

            rs_codec_stereo_params_v2 params = {
                .channel = {
                    .envelope_smoothing = 0.8f,
                    .formant_factor = target.formant_factor,
                    .formant_exponent = 1.0f + 0.1f * stretch,
                    .lossy_enable = 1,
                    .soft_filter = values[CODEC_FILTER_MODE] == 0,
                    .soft_max_normalized = 0.49f,
                    .freeze_enable = frozen,
                    .freeze_probability = loss,
                    .freeze_length = logf(32.0f) / logf(1000.0f),
                    .lossy = {
                        .rate = s->rate,
                        .threshold_db = target.threshold_db,
                        .phase_random = phase,
                        .phase_motion = rs_relation_from_to(blur, 0.75f, 1.0f, 0.5f, 1.0f, 0.5f),
                        .low_hz = low_hz,
                        .high_hz = high_hz,
                        .bin_filter = values[CODEC_FILTER_MODE] != 0
                    }
                },
                .packet = {
                    .amount = loss,
                    .mix = values[CODEC_MIX],
                    .packet_control = logf(32.0f) / logf(1000.0f),
                    .variance = 1.0f,
                    .transient_scale = rs_relation_from_to(loss, 0.0f, 1.0f, 0.1f, 0.5f, 0.5f)
                },
                .packet_enabled = !frozen && scaled > 0.0f,
                .makeup = powf(10.0f, (lossy_db + formant_db) * 0.05f),
                .mix = scaled > 0.0f ? values[CODEC_MIX] : 0.0f,
            };
            (void)rs_codec_glitch_prepare_v2(&params.packet, s->rate, 32.0f, (size_t)ceilf(s->rate));
            (void)rs_codec_stereo_v2_set(slot->codec, &params);
            slot->remaining = 64;
        }
        size_t chunk = count < slot->remaining ? count : slot->remaining;
        rs_codec_stereo_v2_process(slot->codec, left, right, chunk);
        slot->remaining -= (unsigned)chunk;
        count -= chunk;
        left += chunk;
        right += chunk;
    }
}
static void process_loss(instance *s, loss_slot *slot, float amount, bool enabled,
                         float *left, float *right, size_t count) {
    const float *v = s->applied;
    while (count) {
        if (!slot->remaining) {
            rs_loss_flux_v2_controls controls = {v[MAGNITUDE], v[LOSS_FLUX], amount,
                v[LOSS_BALANCE], v[LOSS_DROPOUTS], enabled, 1, slot == &s->loss || v[ECHO_ENABLE] != 0};
            rs_loss_flux_v2_settings settings; rs_loss_flux_v2_targets target;
            (void)rs_loss_flux_v2_configure(&controls, &settings);
            (void)rs_loss_flux_v2_tick(&slot->macro, s->rate, &settings);
            (void)rs_loss_flux_v2_apply(&slot->macro, &controls, &target);
            (void)rs_focus_stream_set(&slot->focus, v[LOSS_LOW], v[LOSS_HIGH]);
            rs_magnetic_v2_params p = rs_magnetic_v2_defaults();
            p.shape = (unsigned)v[LOSS_SHAPE]; p.warp = v[LOSS_WARP]; p.morph = v[LOSS_MORPH];
            p.filter_xfade = v[LOSS_FILTER]; p.min_hz = v[LOSS_MIN_HZ]; p.q = v[LOSS_Q];
            p.rate_hz = retro_scale_fit3(v[LOSS_RATE], 6, 30, 20); p.enabled = (float)target.dsp_enabled;
            p.stereo_phase = v[LOSS_STEREO] * .4f; p.wear_stereo = v[LOSS_STEREO];
            p.depth = target.depth; p.wear_depth = target.wear_depth;
            p.depth_steer = target.depth_steer; p.dropout_steer = target.dropout_steer;
            p.wear_gain = target.wear_gain; p.wear_pan = target.wear_pan;
            p.dropout_amount = target.dropout_amount;
            p.dropout_min = target.dropout_min; p.dropout_max = target.dropout_max;
            (void)rs_magnetic_v2_set(slot->dsp, &p);
            bool loop = slot == &s->echo_loss;
            unsigned before = 0;
            if (!loop) for (unsigned j=0;j<5 && s->rack_order[j]!=5;++j)
                if (s->rack_order[j]==2) before += rs_dist_v2_tube_latency(s->dsp);
            rs_magnetic_v2_transport t = {.sync = v[LOSS_SYNC] != 0 && s->batch_playing && s->batch_tempo_inc == 0,
                .note_period = v[LOSS_PERIOD], .latency_samples = (float)before,
                .position = s->batch_beat / 4 + (loop ? (double)s->loop_cursor * s->batch_tempo / (240 * (double)s->rate) : 0),
                .rate_numerator = s->batch_tempo / 240};
            (void)rs_magnetic_v2_set_transport(slot->dsp, &t);
            slot->remaining = 64;
        }
        size_t n = count < slot->remaining ? count : slot->remaining;
        float rem[2][64];
        rs_focus_stream_process(&slot->focus, left, right, rem[0], rem[1], n);
        int active = (slot != &s->echo_loss && n == 64) ? (rs_audio_activity64(left, right) != 0) : 1;
        (void)rs_magnetic_v2_process(slot->dsp, left, right, n, active);
        for (size_t j=0;j<n;++j) { left[j] += rem[0][j]; right[j] += rem[1][j]; }
        slot->remaining -= (unsigned)n; count -= n; left += n; right += n;
    }
}
static void process_rack(instance *s, bool loop, float *left, float *right, size_t count) {
    const float *v = s->applied;
    for (unsigned at = 0; at < 5; ++at) switch (s->rack_order[at]) {
        case 1: {
            rs_wobble_slot *slot = loop ? s->echo_wobble : s->wobble;
            unsigned layers = (v[WOBBLE_WOW_SYNC] != 0 ? 1u : 0u) | (v[WOBBLE_FLUTTER_SYNC] != 0 ? 2u : 0u);
            if (!slot->remaining && layers && s->batch_playing && s->batch_tempo_inc == 0) {
                unsigned before = 0;
                if (!loop) for (unsigned j = 0; j < at; ++j) {
                    if (s->rack_order[j] == 2) before += rs_dist_v2_tube_latency(s->dsp);
                    else if(s->rack_order[j]==5) before += s->codec_latency;
                }
                retro_wobble_transport transport = {.layers = layers,
                    .note_period = {v[WOBBLE_WOW_PERIOD], v[WOBBLE_FLUTTER_PERIOD]},
                    .latency_samples = (float)before, .position = s->batch_beat / 4 +
                        (loop ? (double)s->loop_cursor * (s->batch_tempo / (240 * (double)s->rate)) : 0),
                    .numerator = s->batch_tempo / 240};
                /* A feedback copy retains zero upstream-latency correction. */
                (void)retro_wobble_set_transport(slot->dsp, &transport);
            } else if (!slot->remaining && (!layers || !s->batch_playing || s->batch_tempo_inc != 0))
                (void)retro_wobble_set_transport(slot->dsp, NULL);
            if (!loop && count == 64) {
                int active = rs_audio_activity64(left, right) != 0;
                (void)rs_wobble_slot_process_batch64(slot, left, right, active);
            } else {
                rs_wobble_slot_process(slot, left, right, count);
            }
            break;
        }
        case 2: rs_dist_v2_tube_process(loop ? s->loop_distort : s->dsp, left, right, count); break;
        case 3:
            if (loop) process_echo_digital(s, left, right);
            else process_digital(s, &s->digital, v[DIGITAL_AMOUNT], v[DIGITAL_ENABLE] != 0, left, right, count);
            break;
        case 4:
            if (!loop) process_space(s, &s->space, v[SPACE_AMOUNT], v[SPACE_ENABLE] != 0, left, right, count);
            break;
        case 5:
            if(loop?s->echo_loss_mode_codec:s->loss_mode_codec){
                process_codec(s,loop?&s->echo_loss:&s->loss,loop?v[ECHO_LOSS]:v[LOSS_AMOUNT],left,right,count);
                break;
            }
            process_loss(s, loop ? &s->echo_loss : &s->loss,
            loop ? v[ECHO_LOSS] : v[LOSS_AMOUNT], loop ? v[ECHO_LOSS] > 0 : v[LOSS_ENABLE] != 0,
            left, right, count); break;
        default: break;
    }
}
static void process_echo_rack(void *context, float *left, float *right) {
    instance *s = context;
    process_rack(s, true, left, right, 1);
    unsigned index = s->loop_cursor < 64 ? s->loop_cursor : 63;
    *left *= s->rack_gains[index]; *right *= s->rack_gains[index];
    ++s->loop_cursor;
}
static void reset_echo_rack(void *context) {
    instance *s = context;
    reset_echo_digital(s);
    rs_wobble_slot_reset(s->echo_wobble);
    reset_loss(s, &s->echo_loss, 100);
}
#endif
static void process_echo_space(void *context, float *left, float *right) {
    instance *s = context;
    const float amount = s->applied[ECHO_SPACE];
    process_space(s, &s->echo_space, amount, amount > 0, left, right, 1);
}

static bool CLAP_ABI plugin_init(const clap_plugin_t *plugin) {
    instance *s = self(plugin);
    s->host_params = s->host->get_extension(s->host, CLAP_EXT_PARAMS);
    s->host_latency = s->host->get_extension(s->host, CLAP_EXT_LATENCY);
#if RETRO_RACK_NATIVE
    if (!rs_asset_directory("RETRO_STUDY_SPACE_V2_DIR", "SpaceV2", &s->space_assets_dir))
        return false;
#endif
    return true;
}
static void CLAP_ABI destroy(const clap_plugin_t *plugin) {
    instance *s = self(plugin);
#if defined(__APPLE__) && !RETRO_RACK_NATIVE
    rs_distort_gui.destroy(plugin);
#endif
    rs_dist_v2_tube_destroy(s->dsp);
    rs_dist_v2_tube_destroy(s->loop_distort);
    retro_space_destroy(s->space.dsp);
    retro_space_destroy(s->echo_space.dsp);
#if RETRO_RACK_NATIVE
    rs_noise_assets_v2_release(s->noise_assets);
    release_space_swap(s);
    release_tone_swaps(s);
    free(s->space_assets_dir);
    rs_wobble_slot_destroy(s->wobble); rs_wobble_slot_destroy(s->echo_wobble);
    rs_magnetic_v2_destroy(s->loss.dsp); rs_magnetic_v2_destroy(s->echo_loss.dsp);
    rs_codec_stereo_v2_destroy(s->loss.codec);rs_codec_stereo_v2_destroy(s->echo_loss.codec);
#endif
    free(s->echo.line);
    rs_tone_convolution_clear(&s->master_eq.convolution);
    free(s->varispeed.history);
    free(s);
}
static unsigned total_latency(const instance *s) {
    unsigned delay=rs_dist_v2_tube_latency(s->dsp)+s->master_clip.oversampling.latency;
#if RETRO_RACK_NATIVE
    delay+=64+s->codec_latency;
#endif
    return delay;
}
static bool CLAP_ABI activate(const clap_plugin_t *plugin, double rate, uint32_t min_frames, uint32_t max_frames) {
    instance *s = self(plugin);
    if (s->active || !isfinite(rate) || rate < 1000 || rate > 1536000 ||
        min_frames < 1 || min_frames > max_frames || max_frames > INT32_MAX) return false;
#if RETRO_RACK_NATIVE
    unsigned mode = atomic_load_explicit(&s->render_mode, memory_order_relaxed);
    float effective_rate = (float)rate;
    (void)rs_engine_prepare_needed(&s->engine_prepared, (float)rate, 2, 2, (int)mode, &effective_rate);
#endif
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
#if RETRO_RACK_NATIVE
    s->prepared_tone[0] = (unsigned)s->applied[TONE_FILTER_1_IR];
    s->prepared_tone[1] = (unsigned)s->applied[TONE_FILTER_2_IR];
    for (unsigned i = 0; i < 2; ++i) {
        s->tone_swap[i].type = s->prepared_tone[i];
        s->tone_swap[i].left = 0;
        s->tone_swap[i].gain = 1;
    }
    if (s->space_assets_dir && !rs_tone_assets_v2_prepare(
            s->space_assets_dir, &s->master_eq.convolution, s->rate, s->prepared_tone)) {
        log_capture_failure(s, CLAP_LOG_ERROR, "Activation failed while preparing Tone captures from the SpaceV2 bank.");
        return false;
    }
    const bool codec_mode[2] = {s->applied[LOSS_MODE] != 0, s->applied[ECHO_LOSS_MODE] != 0};
    rs_codec_stereo_v2 *codec[2] = {NULL, NULL};
    if (s->applied[LOSS_ENABLE] != 0) {
        const unsigned seeds[2] = {rs_codec_glitch_seed_v2(0), rs_codec_glitch_seed_v2(0)};
        for (unsigned copy = 0; copy < 2; ++copy) {
            if (!codec_mode[copy]) {
                continue;
            }
            codec[copy] = rs_codec_stereo_v2_create(s->rate, seeds, seeds);
            if (!codec[copy]) {
                rs_codec_stereo_v2_destroy(codec[0]);
                rs_codec_stereo_v2_destroy(codec[1]);
                return false;
            }
        }
    }
    rs_codec_stereo_v2_destroy(s->loss.codec);
    rs_codec_stereo_v2_destroy(s->echo_loss.codec);
    s->loss.codec = codec[0];
    s->echo_loss.codec = codec[1];
    s->loss_mode_codec = codec_mode[0];
    s->echo_loss_mode_codec = codec_mode[1];
    s->codec_latency = rs_codec_stereo_v2_latency(codec[0]);
    s->echo.extra_loop_latency = rs_codec_stereo_v2_latency(codec[1]);
    if (!rs_wobble_slot_prepare(s->wobble, s->rate, 0) ||
        !rs_wobble_slot_prepare(s->echo_wobble, s->rate, 100) ||
        !rs_magnetic_v2_prepare(s->loss.dsp, s->rate) ||
        !rs_magnetic_v2_prepare(s->echo_loss.dsp, s->rate)) return false;
#endif
    if (!retro_digital_prepare(&s->digital.dsp, s->rate) ||
        !retro_digital_prepare(&s->echo_digital.dsp, s->rate)) return false;
    (void)rs_noise_comp_prepare(&s->space.duck, s->rate);
    (void)rs_noise_comp_prepare(&s->echo_space.duck, s->rate);
    reset_digital(&s->digital, 0);
    reset_digital(&s->echo_digital, 100);
#if RETRO_RACK_NATIVE
    s->prepared_space_type = (unsigned)s->applied[SPACE_TYPE];
    s->prepared_space_decay = s->applied[SPACE_DECAY];
    s->prepared_space_stretch = s->applied[SPACE_STRETCH];
    s->space_swap.type = s->prepared_space_type;
    s->space_swap.decay = s->prepared_space_decay;
    s->space_swap.stretch = s->prepared_space_stretch;
    s->space_swap.fade_batches = (unsigned)ceilf(100.0f * s->rate / 128000.0f);
    s->space_swap.fade_left = 0;
    s->space_swap.fade_gain = 1.0f;
    s->space.ir_gain = 1.0f;
    s->echo_space.ir_gain = 1.0f;
    s->space.ir_step = 0.0f;
    s->echo_space.ir_step = 0.0f;
    settle_space_controls(s, &s->space, false);
    settle_space_controls(s, &s->echo_space, true);
    if (s->space_assets_dir && !rs_space_assets_v2_prepare(
            s->space_assets_dir, s->prepared_space_type, s->space.dsp, s->echo_space.dsp)) {
        log_capture_failure(s, CLAP_LOG_ERROR, "Activation failed while preparing a Space capture from the SpaceV2 bank.");
        return false;
    }
#endif
    reset_space(&s->space, 0);
    reset_space(&s->echo_space, 1);
#if RETRO_RACK_NATIVE
    reset_noise(s, &s->noise_pre, 0); reset_noise(s, &s->noise_post, 100);
    s->loss.sample_rate = s->echo_loss.sample_rate = s->rate;
    reset_loss(s, &s->loss, 0); reset_loss(s, &s->echo_loss, 100);
    rs_wobble_slot_reset(s->wobble); rs_wobble_slot_reset(s->echo_wobble);
    (void)rs_wobble_slot_prime(s->wobble, 1); (void)rs_wobble_slot_prime(s->echo_wobble, 1);
    (void)rs_patchbay_prepare(&s->patchbay, s->rate, 100, (unsigned)s->applied[RACK_ORDER]);
    memcpy(s->rack_order, s->patchbay.routing.slot, sizeof(s->rack_order));
    rs_patchbay_gains(&s->patchbay, s->rack_gains);
    (void)rs_graph_gain_conn_prepare(&s->bypass_wet_conn, s->rate, 1);
    (void)rs_graph_gain_conn_prepare(&s->bypass_dry_conn, s->rate, -1);
    rs_graph_gain_conn_reset(&s->bypass_wet_conn, s->applied[BYPASS] != 0 ? 0.0f : 1.0f);
    rs_graph_gain_conn_reset(&s->bypass_dry_conn, s->applied[BYPASS] != 0 ? 1.0f : 0.0f);
    memset(&s->codec_bypass,0,sizeof(s->codec_bypass));
    memset(&s->codec_post_noise,0,sizeof(s->codec_post_noise));
    (void)rs_master_dynamics_v2_prepare(&s->input_dynamics_v2, s->rate);
    (void)rs_master_dynamics_v2_prepare(&s->output_dynamics_v2, s->rate);
    rs_master_dynamics_v2_set(&s->input_dynamics_v2, s->applied[MASTER_COMPRESS] * s->applied[MAGNITUDE]);
    rs_master_dynamics_v2_set(&s->output_dynamics_v2, s->applied[MASTER_COMPRESS] * s->applied[MAGNITUDE]);
    (void)rs_master_loudness_v2_prepare(&s->in_loudness_v2, s->rate, 2, 3.0f, 4.0f);
    (void)rs_master_loudness_v2_prepare(&s->out_loudness_v2, s->rate, 2, 3.0f, 4.0f);
    rs_master_match_v2_init(&s->match_v2);
    s->presence_peak = 0.0f;
    s->presence_release = expf(-1.0f / (0.5f * s->rate));
    s->match_elapsed_sec = 0.0;
    s->batch_fill = 0; s->input_frames = s->timeline_frame = 0; s->timeline_playing = false;
    memset(s->batch_output, 0, sizeof(s->batch_output));
#endif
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
#if RETRO_RACK_NATIVE
    s->prepared_offline = (int)mode;
    s->engine_prepared = (rs_engine_prepared){
        .rate = s->rate, .inputs = 2, .outputs = 2, .offline = (int)mode, .free_running = 0
    };
#endif
    s->active = true; s->max_frames = max_frames;
    return true;
}
static void CLAP_ABI deactivate(const clap_plugin_t *plugin) {
    instance *s = self(plugin);
    s->active = false;
#if RETRO_RACK_NATIVE
    release_space_swap(s);
    release_tone_swaps(s);
    atomic_store_explicit(&s->space_swap.phase, IR_IDLE, memory_order_relaxed);
#endif
}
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
#if RETRO_RACK_NATIVE
    /* Reset the wet ramps with the histories. Keep mailbox ownership intact
     * so pending captures can still be considered on the next batch. */
    s->space_swap.fade_left = 0;
    s->space_swap.fade_gain = 1;
    for (unsigned i = 0; i < 2; ++i) {
        s->tone_swap[i].left = 0;
        s->tone_swap[i].gain = 1;
    }
    settle_space_controls(s, &s->space, false); settle_space_controls(s, &s->echo_space, true);
#endif
    reset_space(&s->space, 0);
    reset_space(&s->echo_space, 1);
#if RETRO_RACK_NATIVE
    reset_noise(s, &s->noise_pre, 0); reset_noise(s, &s->noise_post, 100);
    s->loss.sample_rate = s->echo_loss.sample_rate = s->rate;
    reset_loss(s, &s->loss, 0); reset_loss(s, &s->echo_loss, 100);
    rs_wobble_slot_reset(s->wobble); rs_wobble_slot_reset(s->echo_wobble);
    (void)rs_wobble_slot_prime(s->wobble, 1); (void)rs_wobble_slot_prime(s->echo_wobble, 1);
    (void)rs_patchbay_prepare(&s->patchbay, s->rate, 100, (unsigned)s->applied[RACK_ORDER]);
    memcpy(s->rack_order, s->patchbay.routing.slot, sizeof(s->rack_order));
    rs_patchbay_gains(&s->patchbay, s->rack_gains);
    (void)rs_graph_gain_conn_prepare(&s->bypass_wet_conn, s->rate, 1);
    (void)rs_graph_gain_conn_prepare(&s->bypass_dry_conn, s->rate, -1);
    rs_graph_gain_conn_reset(&s->bypass_wet_conn, s->applied[BYPASS] != 0 ? 0.0f : 1.0f);
    rs_graph_gain_conn_reset(&s->bypass_dry_conn, s->applied[BYPASS] != 0 ? 1.0f : 0.0f);
    memset(&s->codec_bypass,0,sizeof(s->codec_bypass));
    memset(&s->codec_post_noise,0,sizeof(s->codec_post_noise));
    (void)rs_master_dynamics_v2_prepare(&s->input_dynamics_v2, s->rate);
    (void)rs_master_dynamics_v2_prepare(&s->output_dynamics_v2, s->rate);
    rs_master_dynamics_v2_set(&s->input_dynamics_v2, s->applied[MASTER_COMPRESS] * s->applied[MAGNITUDE]);
    rs_master_dynamics_v2_set(&s->output_dynamics_v2, s->applied[MASTER_COMPRESS] * s->applied[MAGNITUDE]);
    (void)rs_master_loudness_v2_prepare(&s->in_loudness_v2, s->rate, 2, 3.0f, 4.0f);
    (void)rs_master_loudness_v2_prepare(&s->out_loudness_v2, s->rate, 2, 3.0f, 4.0f);
    rs_master_match_v2_init(&s->match_v2);
    s->presence_peak = 0.0f;
    s->presence_release = expf(-1.0f / (0.5f * s->rate));
    s->match_elapsed_sec = 0.0;
    s->batch_fill = 0; s->input_frames = s->timeline_frame = 0; s->timeline_playing = false;
    memset(s->batch_output, 0, sizeof(s->batch_output));
#endif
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
#if RETRO_RACK_NATIVE
    rs_master_loudness_v2_reset(&s->in_loudness_v2);
    rs_master_loudness_v2_reset(&s->out_loudness_v2);
    rs_master_match_v2_restart(&s->match_v2, s->match_elapsed_sec);
#endif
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
        bool ok = false;
#if RETRO_RACK_NATIVE
        if (event->value != 0 && !value_at(s, BYPASS)) {
            double result_db = 0.0;
            if (rs_master_match_v2_apply(&s->match_v2, s->match_elapsed_sec,
                    (double)value_at(s, MAGNITUDE), (double)value_at(s, OUTPUT_GAIN),
                    -18.0, 18.0, &result_db)) {
                gain = (float)result_db;
                ok = true;
            }
        }
#else
        if (event->value != 0 && !value_at(s, BYPASS) &&
            rs_loudness_target(&s->loudness, value_at(s, MAGNITUDE), value_at(s, OUTPUT_GAIN), &gain))
            ok = true;
#endif
        if (ok) {
            atomic_store(&s->values[OUTPUT_GAIN], float_bits(gain));
            restart_loudness_measurement(s);
            if (out) {
                clap_event_param_value_t change = *event;
                change.param_id = DISTORT_PARAM_BASE + OUTPUT_GAIN;
                change.cookie = NULL;
                change.value = gain;
                out->try_push(out, &change.header);
            }
#if defined(__APPLE__) && !RETRO_RACK_NATIVE
            request_editor_refresh(s);
#endif
        }
        return;
    }
    record_echo_pulse(s, (unsigned)i, (float)event->value);
#if RETRO_RACK_NATIVE
    /* Clear is an action, like Match: expose its resting value and retain the
     * queued pulse rather than a nonpersistent held parameter value. */
    if (i == ECHO_CLEAR) {
        if (out && event->value != 0) {
            clap_event_param_value_t change = *event;
            change.cookie = NULL; change.value = 0;
            out->try_push(out, &change.header);
        }
        return;
    }
#endif
    const unsigned bits = float_bits((float)event->value);
#if defined(__APPLE__) && !RETRO_RACK_NATIVE
    if (atomic_exchange_explicit(&s->values[i], bits, memory_order_relaxed) != bits)
        request_editor_refresh(s);
#else
    atomic_store_explicit(&s->values[i], bits, memory_order_relaxed);
#endif
    if (i == OVERSAMPLING
#if RETRO_RACK_NATIVE
        || i == LOSS_MODE || i == ECHO_LOSS_MODE || i == LOSS_ENABLE
#endif
    ) check_config_restart(s);
}
static void process_wet(instance *s, float *left, float *right, size_t count) {
    rs_gain_process(&s->input_gain, left, right, count);
    rs_stereo_width_process(&s->input_width, left, right, count);
#if RETRO_RACK_NATIVE
    float side[2][64], noise[2][64];
    memcpy(side[0], left, sizeof(side[0])); memcpy(side[1], right, sizeof(side[1]));
    process_noise(s, &s->noise_pre, (const float (*)[64])side, noise, false);
    float pre_gain = 1 - s->applied[NOISE_PRE_POST];
    for (size_t i = 0; i < count; ++i) { left[i] += noise[0][i] * pre_gain; right[i] += noise[1][i] * pre_gain; }
#endif
#if RETRO_RACK_NATIVE
    if (count == 64) rs_master_dynamics_v2_process64(&s->input_dynamics_v2, left, right);
    else rs_master_compressor_process(&s->input_compressor, s->compress, left, right, count);
#else
    rs_master_compressor_process(&s->input_compressor, s->compress, left, right, count);
#endif
    const float *v = s->applied;
    const double tempo = s->varispeed.tempo;
    rs_varispeed_process(&s->varispeed, (unsigned)v[VARISPEED_RATE], v[MAGNITUDE],
                         v[VARISPEED_MIX], ldexp(.25, (int)v[VARISPEED_RESYNC]), left, right, count);
#if RETRO_RACK_NATIVE
    process_rack(s, false, left, right, count);
    for (size_t i = 0; i < count; ++i) { left[i] *= s->rack_gains[i]; right[i] *= s->rack_gains[i]; }
#else
    rs_dist_v2_tube_process(s->dsp, left, right, count);
    process_digital(s, &s->digital, v[DIGITAL_AMOUNT], v[DIGITAL_ENABLE] != 0, left, right, count);
    process_space(s, &s->space, v[SPACE_AMOUNT], v[SPACE_ENABLE] != 0, left, right, count);
#endif
#if RETRO_RACK_NATIVE
    s->loop_cursor = 0;
#endif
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
#if RETRO_RACK_NATIVE
    memcpy(side[0], left, sizeof(side[0])); memcpy(side[1], right, sizeof(side[1]));
    process_noise(s, &s->noise_post, (const float (*)[64])side, noise, true);
#endif
#if RETRO_RACK_NATIVE
    if (count == 64) rs_master_dynamics_v2_process64(&s->output_dynamics_v2, left, right);
    else rs_master_compressor_process(&s->output_compressor, s->compress, left, right, count);
#else
    rs_master_compressor_process(&s->output_compressor, s->compress, left, right, count);
#endif
#if RETRO_RACK_NATIVE
    for (size_t i = 0; i < count; ++i) { left[i] += noise[0][i] * s->applied[NOISE_PRE_POST]; right[i] += noise[1][i] * s->applied[NOISE_PRE_POST]; }
#endif
    rs_stereo_width_process(&s->output_width, left, right, count);
    rs_master_clip_process(&s->master_clip, s->applied[MASTER_CLIP] != 0, left, right, count);
    rs_gain_process(&s->output_gain, left, right, count);
}
#if RETRO_RACK_NATIVE
static void render_native_rack(instance *s) {
    if (s->space_assets_dir) {
        tick_space_swap(s);
        tick_tone_swaps(s);
    }
    (void)rs_patchbay_tick(&s->patchbay);
    memcpy(s->rack_order, s->patchbay.routing.slot, sizeof(s->rack_order));
    rs_patchbay_gains(&s->patchbay, s->rack_gains);
    float dry[2][64]; memcpy(dry, s->batch_input, sizeof(dry));
    const unsigned delay = total_latency(s) - 64 - s->codec_latency;
    codec_delay_process(&s->codec_bypass,s->codec_latency,dry[0],dry[1],64);
    rs_dist_delay_process(&s->bypass_delay, delay, dry[0], dry[1], 64);
    if (s->batch_playing && (!s->varispeed.playing || fabs(s->batch_beat - s->varispeed.beat) > .001))
        s->varispeed.last_grid = -INFINITY;
    s->varispeed.playing = s->batch_playing;
    s->varispeed.beat = s->batch_beat; s->varispeed.tempo = s->batch_tempo;
    s->varispeed.tempo_inc = s->batch_tempo_inc;
    memcpy(s->batch_output, s->batch_input, sizeof(s->batch_output));
    process_wet(s, s->batch_output[0], s->batch_output[1], 64);
    if (s->applied[BYPASS] == 0) {
        float in_l[64], in_r[64], out_l[64], out_r[64];
        memcpy(in_l, s->batch_input[0], sizeof(in_l)); memcpy(in_r, s->batch_input[1], sizeof(in_r));
        memcpy(out_l, s->batch_output[0], sizeof(out_l)); memcpy(out_r, s->batch_output[1], sizeof(out_r));
        float *in_ptrs[2] = {in_l, in_r}, *out_ptrs[2] = {out_l, out_r};
        float in_act = rs_audio_activity64(in_l, in_r) != 0 ? 1.0f : 0.0f;
        float out_act = rs_audio_activity64(out_l, out_r) != 0 ? 1.0f : 0.0f;
        float in_db = rs_master_loudness_v2_block(&s->in_loudness_v2, in_ptrs, &in_act, 3.0f);
        float out_db = rs_master_loudness_v2_block(&s->out_loudness_v2, out_ptrs, &out_act, 3.0f);
        for (unsigned i = 0; i < 64; ++i) {
            float p = (fabsf(in_l[i]) + fabsf(in_r[i])) * 0.5f;
            s->presence_peak = fmaxf(p, s->presence_peak * s->presence_release);
        }
        s->match_elapsed_sec += 64.0 / (double)s->rate;
        double peak_db = 20.0 * log10((double)s->presence_peak + 1e-10);
        rs_master_match_v2_presence(&s->match_v2, peak_db, s->match_elapsed_sec);
        rs_master_match_v2_output(&s->match_v2, (double)s->applied[OUTPUT_GAIN], (double)s->applied[MAGNITUDE]);
        rs_master_match_v2_difference(&s->match_v2, (double)(out_db - in_db), true);
        rs_master_match_v2_idle(&s->match_v2, s->match_elapsed_sec);
        if (s->match_v2.reset_requested) {
            s->match_v2.reset_requested = false;
            rs_master_loudness_v2_reset(&s->in_loudness_v2);
            rs_master_loudness_v2_reset(&s->out_loudness_v2);
        }
    }
    const float bypass_target = s->applied[BYPASS] != 0 ? 1.0f : 0.0f;
    float wet_act = rs_audio_activity64(s->batch_output[0], s->batch_output[1]) != 0 ? 1.0f : 0.0f;
    float dry_act = rs_audio_activity64(dry[0], dry[1]) != 0 ? 1.0f : 0.0f;
    wet_act = rs_graph_gain_conn_process64(&s->bypass_wet_conn, 1.0f - bypass_target,
        wet_act, s->batch_output[0], s->batch_output[1]);
    dry_act = rs_graph_gain_conn_process64(&s->bypass_dry_conn, bypass_target,
        dry_act, dry[0], dry[1]);
    float merged_act = rs_graph_port_merge64(s->batch_output[0], s->batch_output[1], wet_act,
        dry[0], dry[1], dry_act);
    if (merged_act == 0.0f) memset(s->batch_output, 0, sizeof(s->batch_output));
}
static double timeline_beat_at(const instance *s, double frames) {
    return s->timeline_beat +
        frames * (s->timeline_tempo + (frames - 1) * .5 * s->timeline_inc) / (60 * s->rate);
}
static void native_transport(instance *s, const clap_event_transport_t *t) {
    const uint32_t required = CLAP_TRANSPORT_HAS_TEMPO | CLAP_TRANSPORT_HAS_BEATS_TIMELINE | CLAP_TRANSPORT_IS_PLAYING;
    bool playing = t && (t->flags & required) == required && isfinite(t->tempo) && t->tempo > 0;
    double beat = playing ? (double)t->song_pos_beats / CLAP_BEATTIME_FACTOR : s->varispeed.beat;
    double tempo = t && (t->flags & CLAP_TRANSPORT_HAS_TEMPO) && isfinite(t->tempo) && t->tempo > 0 ? t->tempo : 120;
    double inc = playing && isfinite(t->tempo_inc) ? t->tempo_inc : 0;
    double elapsed = (double)(s->input_frames - s->timeline_frame);
    double predicted = timeline_beat_at(s, elapsed);
    double predicted_tempo = s->timeline_tempo + elapsed * s->timeline_inc;
    double tempo_tolerance = 8 * DBL_EPSILON * fmax(1, tempo);
    /* Preserve a single input-time anchor across fixed-point host timestamp
     * rounding. Genuine seeks and tempo changes establish a new anchor. */
    if (!(playing && s->timeline_playing && inc == s->timeline_inc &&
        fabs(tempo - predicted_tempo) <= tempo_tolerance && fabs(beat - predicted) <= 1e-7)) {
        s->timeline_beat = beat; s->timeline_frame = s->input_frames;
        s->timeline_tempo = tempo; s->timeline_inc = inc;
    }
    s->timeline_playing = playing;
}
static void process_native_rack(instance *s, const clap_process_t *p, uint32_t first, uint32_t last) {
    float **in = p->audio_inputs[0].data32, **out = p->audio_outputs[0].data32;
    for (uint32_t i = first; i < last; ++i) {
        if (s->batch_fill == 64) { render_native_rack(s); s->batch_fill = 0; }
        if (!s->batch_fill) {
            double frames = (double)(s->input_frames - s->timeline_frame);
            s->batch_playing = s->timeline_playing;
            s->batch_beat = s->timeline_playing ? timeline_beat_at(s, frames) : s->timeline_beat;
            s->batch_tempo = s->timeline_tempo + frames * s->timeline_inc;
            s->batch_tempo_inc = s->timeline_inc;
        }
        float left = in[0][i], right = in[1][i];
        s->batch_input[0][s->batch_fill] = isfinite(left) ? left : 0;
        s->batch_input[1][s->batch_fill] = isfinite(right) ? right : 0;
        out[0][i] = s->batch_output[0][s->batch_fill];
        out[1][i] = s->batch_output[1][s->batch_fill];
        ++s->batch_fill; ++s->input_frames;
    }
}
#endif
static void process_range(instance *s, const clap_process_t *p, uint32_t first, uint32_t last) {
#if RETRO_RACK_NATIVE
    process_native_rack(s, p, first, last);
    return;
#endif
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
    const double tempo_inc = isfinite(transport->tempo_inc) ? transport->tempo_inc : 0;
    /* Keep a continuous clock when consecutive CLAP beat positions differ
     * only by timestamp quantization. Otherwise each callback would change
     * the fractional distance to the resync grid. */
    const bool continuous = state->playing && state->tempo == transport->tempo &&
        state->tempo_inc == tempo_inc && fabs(beat - state->beat) <= 2.0 / CLAP_BEATTIME_FACTOR;
    if (!continuous) {
        state->beat = beat;
        state->last_grid = -INFINITY;
    }
    state->tempo = transport->tempo;
    state->tempo_inc = tempo_inc;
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
#if defined(__APPLE__) && !RETRO_RACK_NATIVE
    emit_editor_events(s, p->out_events);
#endif
    if (atomic_exchange(&s->match_reset, 0))
        restart_loudness_measurement(s);
    apply_values(s);
    if (RETRO_RACK_NATIVE) {
#if RETRO_RACK_NATIVE
        native_transport(s, p->transport);
#endif
    } else update_transport(&s->varispeed, p->transport);
    uint32_t cursor = 0, count = p->in_events ? p->in_events->size(p->in_events) : 0;
    for (uint32_t i = 0; i < count; ++i) {
        const clap_event_header_t *e = p->in_events->get(p->in_events, i);
        if (!e || e->time < cursor || e->time > p->frames_count) continue;
        if (e->time > cursor) {
            apply_values(s); process_range(s, p, cursor, e->time); cursor = e->time;
        }
        if (e->space_id == CLAP_CORE_EVENT_SPACE_ID && e->type == CLAP_EVENT_TRANSPORT &&
            e->size >= sizeof(clap_event_transport_t))
        {
#if RETRO_RACK_NATIVE
            native_transport(s, (const clap_event_transport_t *)e);
#else
            update_transport(&s->varispeed, (const clap_event_transport_t *)e);
#endif
        }
        else
            accept_event(s, e, p->out_events);
    }
    apply_values(s);
    process_range(s, p, cursor, p->frames_count);
    float target = NAN;
    if (!s->applied[BYPASS])
        rs_loudness_target(&s->loudness, s->applied[MAGNITUDE], s->applied[OUTPUT_GAIN], &target);
    const unsigned old_match = atomic_exchange(&s->match_target, float_bits(target));
#if defined(__APPLE__) && !RETRO_RACK_NATIVE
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
#if RETRO_RACK_NATIVE
    if(index==LOSS_MODE||index==ECHO_LOSS_MODE||index==LOSS_ENABLE||
       (self(p)->space_assets_dir&&(index==SPACE_TYPE||index==SPACE_DECAY||index==SPACE_STRETCH)))info->flags=0;
#endif
    if (stepped(index)) info->flags |= CLAP_PARAM_IS_STEPPED;
    if (index == CUT || index == CHARACTER || index == OVERSAMPLING ||
        index == MASTER_LOW_HARD || index == MASTER_HIGH_HARD || index == MASTER_TONE_MODE ||
        index == VARISPEED_RATE || index == VARISPEED_RESYNC || index == SPACE_TYPE)
        info->flags |= CLAP_PARAM_IS_ENUM;
#if RETRO_RACK_NATIVE
    if (index == TONE_FILTER_1_IR || index == TONE_FILTER_2_IR)
        info->flags = CLAP_PARAM_IS_ENUM | CLAP_PARAM_IS_STEPPED |
            (self(p)->space_assets_dir ? 0 : CLAP_PARAM_IS_HIDDEN);
    if (index == NOISE_TYPE || index==LOSS_MODE || index==ECHO_LOSS_MODE || index==CODEC_DROPOUT_MODE || index==CODEC_FILTER_MODE) info->flags |= CLAP_PARAM_IS_ENUM;
#endif
    if (index == BYPASS) info->flags |= CLAP_PARAM_IS_BYPASS;
    info->min_value = parameters[index].low; info->max_value = parameters[index].high;
    info->default_value = parameters[index].initial;
    snprintf(info->name, sizeof(info->name), "%s", parameters[index].name);
#if RETRO_RACK_NATIVE
    if (index >= RACK_ORDER) {
        snprintf(info->module, sizeof(info->module), "%s", index >= TONE_FILTER_1_IR ? "Master" : index == RACK_ORDER ? "Rack" :
            index == ECHO_LOSS_MODE ? "Echo" : index >= LOSS_MODE ? "Loss Codec" : index == ECHO_WOBBLE || index == ECHO_LOSS ? "Echo" : index >= ECHO_PERIOD_L ? "Echo" : index >= LOSS_SHAPE ? "Loss Magnetic" : index >= NOISE_ENABLE ? "Noise" : index >= LOSS_ENABLE ? "Loss Magnetic" : "Wobble");
        return true;
    }
#endif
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
#if RETRO_RACK_NATIVE
    static const char *const mode[]={"Magnetic","Codec"};
    static const char *const dropout[]={"Packet Repeat","FFT Freeze"};
    static const char *const focus[]={"Focus","Cut"};
    if(index==LOSS_MODE||index==ECHO_LOSS_MODE)return mode;
    if(index==CODEC_DROPOUT_MODE)return dropout;
    if(index==CODEC_FILTER_MODE)return focus;
    if (index == TONE_FILTER_1_IR || index == TONE_FILTER_2_IR) return rs_tone_v2_names;
#endif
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
#if RETRO_RACK_NATIVE
    if (i == RACK_ORDER && !valid_value(RACK_ORDER, value)) {
        /* Hosts may format any value inside the advertised numeric interval.
         * Its gaps are not stored states; display the closest actual order. */
        unsigned digits[5]={1,2,3,4,5}, best=12345;
        double distance=INFINITY;
        for (;;) {
            unsigned code=0;for(unsigned k=0;k<5;++k)code=code*10+digits[k];
            if (fabs(value-code)<distance) { best=code;distance=fabs(value-code); }
            int k=3;while(k>=0&&digits[k]>=digits[k+1])--k;
            if(k<0)break;
            unsigned j=4;while(digits[j]<=digits[k])--j;
            unsigned swap=digits[k];digits[k]=digits[j];digits[j]=swap;
            for(unsigned a=(unsigned)k+1,b=4;a<b;++a,--b){swap=digits[a];digits[a]=digits[b];digits[b]=swap;}
        }
        value=best;
    }
#endif
    const char *const *options = param_options((unsigned)i);
    const char *option = i == SPACE_TYPE ? retro_space_type_name((unsigned)value) :
        options ? options[(unsigned)value] : NULL;
#if RETRO_RACK_NATIVE
    if (i == NOISE_TYPE) option = rs_noise_v2_type_name((unsigned)value);
#endif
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
#if RETRO_RACK_NATIVE
    if (i == NOISE_TYPE)
        for (unsigned option = 0; option < RS_NOISE_V2_TYPES; ++option)
            if (!strcmp(text, rs_noise_v2_type_name(option))) { *value = option; return true; }
#endif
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
#if RETRO_RACK_NATIVE
    if (i == RACK_ORDER && !valid_value((unsigned)i, parsed)) return false;
#endif
    *value = parsed < parameters[i].low ? parameters[i].low :
        parsed > parameters[i].high ? parameters[i].high : parsed;
    return true;
}
static void CLAP_ABI param_flush(const clap_plugin_t *p, const clap_input_events_t *in, const clap_output_events_t *out) {
    instance *s = self(p);
#if defined(__APPLE__) && !RETRO_RACK_NATIVE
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
#if RETRO_RACK_NATIVE
    V14_PARAM_COUNT = V7_PARAM_COUNT + RACK_ORDER - ECHO_FLUX,
    V15_PARAM_COUNT = V7_PARAM_COUNT + NOISE_ENABLE - ECHO_FLUX,
#else
    V14_PARAM_COUNT = V7_PARAM_COUNT + PARAM_COUNT - ECHO_FLUX,
#endif
    SAVED_PARAM_COUNT = V7_PARAM_COUNT + PARAM_COUNT - ECHO_FLUX,
    STATE_SIZE = 12 + SAVED_PARAM_COUNT * 8
};
static unsigned saved_parameter(unsigned record) {
    return record < V7_PARAM_COUNT ? record : ECHO_FLUX + (record - V7_PARAM_COUNT);
}
static bool CLAP_ABI save_state(const clap_plugin_t *p, const clap_ostream_t *stream) {
    unsigned char data[STATE_SIZE]; memcpy(data, "RSV2", 4);
    encode32(data + 4, RETRO_RACK_NATIVE ? 20 : 14); encode32(data + 8, SAVED_PARAM_COUNT);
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
          (version == 14 && count == V14_PARAM_COUNT) ||
          (RETRO_RACK_NATIVE && version == 15 && count == 105) ||
          (RETRO_RACK_NATIVE && version == 16 && count == 115) ||
          (RETRO_RACK_NATIVE && version == 17 && count == 125) ||
          (RETRO_RACK_NATIVE && version == 18 && count == 127) ||
          (RETRO_RACK_NATIVE && version == 19 && (count == 133 || count == 134)) ||
          (RETRO_RACK_NATIVE && version == 20 && count == SAVED_PARAM_COUNT))) return false;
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
#if RETRO_RACK_NATIVE
    if (version < 19) values[LOSS_MODE]=0;
    if (count < 134) values[ECHO_LOSS_MODE] = values[LOSS_MODE];
    if (version < 18) {
        values[ECHO_PERIOD_L] = fminf(2, fmaxf(.03125f, .25f * values[ECHO_TIME_L]));
        values[ECHO_PERIOD_R] = fminf(2, fmaxf(.03125f, .25f * values[ECHO_TIME_R]));
    }
#endif
    instance *s = self(p);
    atomic_fetch_add_explicit(&s->state_epoch,1,memory_order_seq_cst);
    for (unsigned i = 0; i < PARAM_COUNT; ++i)
        atomic_store_explicit(&s->values[i], float_bits(values[i]), memory_order_seq_cst);
    atomic_store(&s->echo_pulses, 0);
    atomic_fetch_add_explicit(&s->state_epoch,1,memory_order_seq_cst);
    check_config_restart(s);
#if defined(__APPLE__) && !RETRO_RACK_NATIVE
    request_editor_refresh(s);
#endif
    /* Audio state is touched only by process/flush/activate/reset. */
    if (s->host_params) s->host_params->rescan(s->host, CLAP_PARAM_RESCAN_VALUES);
    if (s->active) s->host->request_process(s->host);
    return true;
}
static uint32_t CLAP_ABI latency(const clap_plugin_t *p) { return total_latency(self(p)); }
static const clap_plugin_params_t params_ext = {param_count, param_info, param_value, param_text, param_parse, param_flush};
static const clap_plugin_audio_ports_t ports_ext = {port_count, port_info};
static const clap_plugin_state_t state_ext = {save_state, load_state};
static const clap_plugin_latency_t latency_ext = {latency};
#if RETRO_RACK_NATIVE
static bool CLAP_ABI hard_realtime(const clap_plugin_t *p) { (void)p; return false; }
static bool CLAP_ABI set_render_mode(const clap_plugin_t *p, clap_plugin_render_mode mode) {
    instance *s = self(p);
    if (mode != CLAP_RENDER_REALTIME && mode != CLAP_RENDER_OFFLINE) return false;
    atomic_store_explicit(&s->render_mode, (unsigned)mode, memory_order_relaxed);
    if (s->active && s->prepared_offline != mode &&
        !atomic_exchange_explicit(&s->restart_pending, 1, memory_order_relaxed)) s->host->request_restart(s->host);
    return true;
}
static const clap_plugin_render_t render_ext = {hard_realtime, set_render_mode};
#endif
static const void *CLAP_ABI extension(const clap_plugin_t *p, const char *id) {
    (void)p;
    if (!strcmp(id, CLAP_EXT_PARAMS)) return &params_ext;
    if (!strcmp(id, CLAP_EXT_AUDIO_PORTS)) return &ports_ext;
    if (!strcmp(id, CLAP_EXT_STATE)) return &state_ext;
    if (!strcmp(id, CLAP_EXT_LATENCY)) return &latency_ext;
#if RETRO_RACK_NATIVE
    if (!strcmp(id, CLAP_EXT_RENDER)) return &render_ext;
#endif
#if defined(__APPLE__) && !RETRO_RACK_NATIVE
    if (!strcmp(id, CLAP_EXT_GUI)) return &rs_distort_gui;
#endif
    return NULL;
}
static void CLAP_ABI on_main(const clap_plugin_t *p) {
#if RETRO_RACK_NATIVE
    prepare_space_swap(self(p));
    prepare_tone_swaps(self(p));
#elif defined(__APPLE__)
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
#if RETRO_RACK_NATIVE
    s->noise_assets = rs_noise_assets_v2_acquire();
    s->wobble = rs_wobble_slot_create(); s->echo_wobble = rs_wobble_slot_create();
    s->loss.dsp = rs_magnetic_v2_create(); s->echo_loss.dsp = rs_magnetic_v2_create();
    s->echo.native_grain_mode = true;
    s->echo.replace_loop = true;
    s->echo.process_loop = process_echo_rack;
#else
    s->echo.process_loop = process_echo_digital;
#endif
#if RETRO_RACK_NATIVE
    s->echo.reset_loop = reset_echo_rack;
#else
    s->echo.reset_loop = reset_echo_digital;
#endif
    s->echo.loop_context = s;
    s->digital.dsp.params = retro_digital_defaults();
    s->echo_digital.dsp.params = retro_digital_defaults();
    if (!s->dsp || !s->loop_distort || !s->space.dsp || !s->echo_space.dsp
#if RETRO_RACK_NATIVE
        || !s->wobble || !s->echo_wobble || !s->loss.dsp || !s->echo_loss.dsp
#endif
    ) {
#if RETRO_RACK_NATIVE
        rs_noise_assets_v2_release(s->noise_assets);
    rs_wobble_slot_destroy(s->wobble); rs_wobble_slot_destroy(s->echo_wobble);
        rs_magnetic_v2_destroy(s->loss.dsp); rs_magnetic_v2_destroy(s->echo_loss.dsp);
    rs_codec_stereo_v2_destroy(s->loss.codec);rs_codec_stereo_v2_destroy(s->echo_loss.codec);
#endif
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
    atomic_init(&s->state_epoch, 0);
#if RETRO_RACK_NATIVE
    // Both Noise copies share the model's instance ID.
    static atomic_uint model_instances;
    s->noise_seek_seed = (int32_t)atomic_fetch_add_explicit(&model_instances, 1, memory_order_relaxed);
    atomic_init(&s->render_mode, CLAP_RENDER_REALTIME);
    atomic_init(&s->space_swap.phase, IR_IDLE);
    for (unsigned i = 0; i < 2; ++i)
        atomic_init(&s->tone_swap[i].phase, IR_IDLE);
#endif
#if defined(__APPLE__) && !RETRO_RACK_NATIVE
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
