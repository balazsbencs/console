#include "pedal_engine.h"

#include "bitcolor.h"
#include "dist_v2_tube.h"
#include "magnetic_v2.h"
#include "master_clip.h"
#include "master_dynamics_v2.h"
#include "master_echo.h"
#include "master_eq.h"
#include "noisegen.h"
#include "space.h"
#include "stereo_width.h"
#include "wobble.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>

enum {
    PEDAL_BLOCK = 64,
    PEDAL_CAPTURE_MAX_SECONDS = 2,
    PEDAL_CAPTURE_XFADE = 256
};

static const unsigned k_orders[RS_PEDAL_ORDER_COUNT][RS_PEDAL_SLOT_COUNT] = {
    {0, 1, 2, 3}, {0, 1, 3, 2}, {0, 2, 1, 3}, {0, 2, 3, 1}, {0, 3, 1, 2}, {0, 3, 2, 1},
    {1, 0, 2, 3}, {1, 0, 3, 2}, {1, 2, 0, 3}, {1, 2, 3, 0}, {1, 3, 0, 2}, {1, 3, 2, 0},
    {2, 0, 1, 3}, {2, 0, 3, 1}, {2, 1, 0, 3}, {2, 1, 3, 0}, {2, 3, 0, 1}, {2, 3, 1, 0},
    {3, 0, 1, 2}, {3, 0, 2, 1}, {3, 1, 0, 2}, {3, 1, 2, 0}, {3, 2, 0, 1}, {3, 2, 1, 0},
};

static const char *const k_order_names[RS_PEDAL_ORDER_COUNT] = {
    "Char>Move>Diff>Text", "Char>Move>Text>Diff", "Char>Diff>Move>Text",
    "Char>Diff>Text>Move", "Char>Text>Move>Diff", "Char>Text>Diff>Move",
    "Move>Char>Diff>Text", "Move>Char>Text>Diff", "Move>Diff>Char>Text",
    "Move>Diff>Text>Char", "Move>Text>Char>Diff", "Move>Text>Diff>Char",
    "Diff>Char>Move>Text", "Diff>Char>Text>Move", "Diff>Move>Char>Text",
    "Diff>Move>Text>Char", "Diff>Text>Char>Move", "Diff>Text>Move>Char",
    "Text>Char>Move>Diff", "Text>Char>Diff>Move", "Text>Move>Char>Diff",
    "Text>Move>Diff>Char", "Text>Diff>Char>Move", "Text>Diff>Move>Char",
};

struct rs_pedal_engine {
    rs_pedal_params params;
    float sample_rate;
    bool prepared;
    bool oversampling;

    /* Core DSP modules */
    rs_dist_v2_tube *dist;
    rs_dist_v2_tube *echo_dist;
    retro_wobble *wobble;
    retro_space *space;
    rs_master_echo echo;
    rs_magnetic_v2 *magnetic;
    retro_digital digital;
    rs_master_eq eq;
    rs_master_dynamics_v2 dynamics;
    rs_master_clip clip;
    rs_stereo_width width;
    rs_dist_delay dry_delay;

    /* Lightweight built-in extras (Tremolo, Vinyl noise, Drift LFO) */
    float trem_phase;
    uint32_t vinyl_rng;
    float vinyl_lp[2];
    float vinyl_hp[2];
    float vinyl_env;
    rs_noisegen drift_gen;
    rs_noisegen wear_gen;
    rs_noisegen drop_gen;
    float drift_value;
    float wear_value;
    float drop_value;

    /* Order-switch anti-click fade */
    unsigned active_order;
    unsigned fade_remaining;
    unsigned fade_length;

    /* Capture micro-looper buffer (allocated in prepare, pre-allocatable in SDRAM) */
    float *cap_left;
    float *cap_right;
    size_t cap_capacity;
    size_t cap_write;
    size_t cap_read;
    size_t cap_loop_len;
    bool cap_active;
    float cap_mix;
};

static float clampf(float x, float lo, float hi) {
    if (!isfinite(x)) return lo;
    return x < lo ? lo : (x > hi ? hi : x);
}

static float next_white(uint32_t *state) {
    uint32_t x = *state;
    x ^= x << 13;
    x ^= x >> 17;
    x ^= x << 5;
    *state = x ? x : 0x6d2b79f5u;
    return ((float)(*state & 0x00ffffffu) / 8388608.0f) - 1.0f;
}

rs_pedal_params rs_pedal_defaults(void) {
    return (rs_pedal_params){
        .char_mode = RS_PEDAL_CHAR_TUBE,
        .move_mode = RS_PEDAL_MOVE_WOW,
        .diff_mode = RS_PEDAL_DIFF_ROOM,
        .text_mode = RS_PEDAL_TEXT_CASSETTE,
        .chain_order = 0,
        .char_amount = 0.25f,
        .move_amount = 0.20f,
        .diff_amount = 0.25f,
        .text_amount = 0.15f,
        .mix = 1.0f,
        .tilt = 0.5f,
        .drift = 0.15f,
        .sens = 0.5f,
        .echo_time = 0.35f,
        .out_level = 0.5f,
        .char_alt = 0.5f,
        .move_alt = 0.35f,
        .diff_alt = 0.45f,
        .text_alt = 0.5f,
        .width_alt = 0.5f,
        .filter_alt = 0.5f,
        .noise_alt = 0.0f,
        .squash_alt = 0.0f,
        .grain_alt = 0.35f,
        .pad_alt = 0.0f,
        .capture = false,
        .bypass = false,
    };
}

void rs_pedal_order_slots(unsigned order_index, unsigned slots[RS_PEDAL_SLOT_COUNT]) {
    if (!slots) return;
    unsigned idx = order_index < RS_PEDAL_ORDER_COUNT ? order_index : 0;
    for (unsigned i = 0; i < RS_PEDAL_SLOT_COUNT; ++i) {
        slots[i] = k_orders[idx][i];
    }
}

const char *rs_pedal_order_name(unsigned order_index) {
    return k_order_names[order_index < RS_PEDAL_ORDER_COUNT ? order_index : 0];
}

rs_pedal_engine *rs_pedal_create(void) {
    rs_pedal_engine *e = calloc(1, sizeof(*e));
    if (!e) return NULL;
    e->params = rs_pedal_defaults();
    e->dist = rs_dist_v2_tube_create();
    e->echo_dist = rs_dist_v2_tube_create();
    e->wobble = retro_wobble_create();
    e->space = retro_space_create();
    e->magnetic = rs_magnetic_v2_create();
    e->vinyl_rng = 0x12345678u;
    if (!e->dist || !e->echo_dist || !e->wobble || !e->space || !e->magnetic) {
        rs_pedal_destroy(e);
        return NULL;
    }
    return e;
}

void rs_pedal_destroy(rs_pedal_engine *e) {
    if (!e) return;
    rs_dist_v2_tube_destroy(e->dist);
    rs_dist_v2_tube_destroy(e->echo_dist);
    retro_wobble_destroy(e->wobble);
    retro_space_destroy(e->space);
    rs_magnetic_v2_destroy(e->magnetic);
    free(e->echo.line);
    rs_tone_convolution_clear(&e->eq.convolution);
    free(e->cap_left);
    free(e->cap_right);
    free(e);
}

static bool apply_module_params(rs_pedal_engine *e) {
    const rs_pedal_params *p = &e->params;
    const float drift = p->drift;
    const float drift_mod = e->drift_value * drift;
    bool ok = true;

    /* 1. Character (Distort v2) */
    {
        rs_dist_v2_type model = RS_DIST_V2_TUBE_PAIR;
        switch (p->char_mode) {
            case RS_PEDAL_CHAR_TUBE: model = RS_DIST_V2_TUBE_PAIR; break;
            case RS_PEDAL_CHAR_IRON: model = RS_DIST_V2_IRON; break;
            case RS_PEDAL_CHAR_TAPE: model = RS_DIST_V2_TAPE; break;
            case RS_PEDAL_CHAR_CRUNCH: model = RS_DIST_V2_CRUNCH; break;
            case RS_PEDAL_CHAR_HEAVY: model = RS_DIST_V2_HEAVY; break;
            default: break;
        }
        /* char_alt sweeps focus band: 0.5 = full range, <0.5 = warmer/darker, >0.5 = mid/bright focus */
        float low_hz = 20.0f;
        float high_hz = 20000.0f;
        if (p->char_alt < 0.45f) {
            float t = p->char_alt / 0.45f;
            high_hz = 900.0f * powf(20000.0f / 900.0f, t);
        } else if (p->char_alt > 0.55f) {
            float t = (p->char_alt - 0.55f) / 0.45f;
            low_hz = 20.0f * powf(800.0f / 20.0f, t);
        }
        rs_dist_v2_tube_params dp = {
            .amount = clampf(p->char_amount + drift_mod * 0.08f, 0.0f, 1.0f),
            .mix = 1.0f,
            .magnitude = 1.0f,
            .low_hz = low_hz,
            .high_hz = high_hz,
            .enabled = p->char_mode != RS_PEDAL_CHAR_OFF && p->char_amount > 0.001f,
            .cut = false,
        };
        ok &= rs_dist_v2_tube_set_model(e->dist, model, drift * 0.5f);
        ok &= rs_dist_v2_tube_set_overload(e->dist, p->char_mode == RS_PEDAL_CHAR_HEAVY ? 0.65f : 0.2f);
        ok &= rs_dist_v2_tube_set(e->dist, &dp);
    }

    /* 2. Movement (Wobble / Doubler / Warped; Tremolo runs separately) */
    {
        retro_wobble_params wp = retro_wobble_defaults();
        wp.enable = (p->move_mode >= RS_PEDAL_MOVE_WOW && p->move_mode <= RS_PEDAL_MOVE_WARPED &&
                     p->move_amount > 0.001f) ? 1.0f : 0.0f;
        wp.lfo_noise = clampf(e->drift_value, -1.0f, 1.0f);
        wp.noise_scale = clampf(drift * 0.6f, 0.0f, 1.0f);

        if (p->move_mode == RS_PEDAL_MOVE_WOW) {
            wp.wow_depth = p->move_amount * 0.55f;
            wp.flutter_depth = p->move_amount * 0.18f;
            wp.wow_rate = 0.08f + p->move_alt * 0.45f;
            wp.flutter_rate = 0.25f + p->move_alt * 0.55f;
            wp.stereo_phase = 0.15f;
            wp.mix = 1.0f;
            (void)retro_wobble_set_waveform(e->wobble, NULL);
        } else if (p->move_mode == RS_PEDAL_MOVE_VIBRATO) {
            wp.wow_depth = p->move_amount * 0.75f;
            wp.flutter_depth = 0.0f;
            wp.wow_rate = 0.25f + p->move_alt * 0.70f;
            wp.flutter_rate = 0.4f;
            wp.stereo_phase = 0.25f;
            wp.mix = 1.0f;
            (void)retro_wobble_set_waveform(e->wobble, NULL);
        } else if (p->move_mode == RS_PEDAL_MOVE_DOUBLER) {
            wp.wow_depth = 0.12f + p->move_amount * 0.35f;
            wp.flutter_depth = p->move_amount * 0.10f;
            wp.wow_rate = 0.10f + p->move_alt * 0.30f;
            wp.flutter_rate = 0.35f;
            wp.stereo_phase = 0.40f;
            wp.mix = 0.5f;
            (void)retro_wobble_set_waveform(e->wobble, NULL);
        } else if (p->move_mode == RS_PEDAL_MOVE_WARPED) {
            wp.wow_depth = p->move_amount * 0.65f;
            wp.flutter_depth = p->move_amount * 0.28f;
            wp.wow_rate = 0.12f + p->move_alt * 0.55f;
            wp.flutter_rate = 0.30f + p->move_alt * 0.60f;
            wp.stereo_phase = 0.30f;
            wp.mix = 1.0f;
            float w = clampf(0.35f + drift * 0.5f, 0.05f, 0.95f);
            float m = clampf(0.25f + p->move_amount * 0.5f, 0.0f, 1.0f);
            retro_wobble_wave_params wave = {
                .shape = {2u, 2u},
                .warp = {{w, w}, {w, w}},
                .morph = {{m, m}, {m, m}},
            };
            (void)retro_wobble_set_waveform(e->wobble, &wave);
        }
        ok &= retro_wobble_set(e->wobble, &wp) != 0;
    }

    /* 3. Diffusion (Space algorithmic reverb; Echo runs in process_slot) */
    {
        retro_space_params sp = retro_space_defaults();
        bool use_space = (p->diff_mode == RS_PEDAL_DIFF_ROOM || p->diff_mode == RS_PEDAL_DIFF_HALL) &&
                         p->diff_amount > 0.001f;
        sp.enable = use_space ? 1.0f : 0.0f;
        sp.level = p->diff_amount;
        if (p->diff_mode == RS_PEDAL_DIFF_ROOM) {
            sp.decay = 0.15f + p->diff_alt * 0.55f;
            sp.dampen_hz = 2500.0f + (1.0f - p->tilt) * 4500.0f;
            sp.soften_hz = 6000.0f;
            sp.pre_delay_ms = p->echo_time * 60.0f;
            sp.stereo_detune = clampf(0.25f + drift * 0.45f, 0.0f, 1.0f);
            sp.allpass = 0.0f; /* Tighter room diffusion */
            sp.reverb_mode = 0.0f;
        } else {
            sp.decay = 0.45f + p->diff_alt * 0.50f;
            sp.dampen_hz = 1800.0f + (1.0f - p->tilt) * 5000.0f;
            sp.soften_hz = 4500.0f;
            sp.pre_delay_ms = 15.0f + p->echo_time * 120.0f;
            sp.stereo_detune = clampf(0.55f + drift * 0.40f, 0.0f, 1.0f);
            sp.allpass = 1.0f; /* Lush hall allpass diffusion */
            sp.reverb_mode = 1.0f;
        }
        sp.pre_wobble_amount = clampf(drift * 0.35f, 0.0f, 1.0f);
        sp.pre_wobble_noise = clampf(e->drift_value, -1.0f, 1.0f);
        ok &= retro_space_set(e->space, &sp) != 0;
    }

    /* 4. Texture (Magnetic v2 / Bitcolor) */
    {
        rs_magnetic_v2_params mp = rs_magnetic_v2_defaults();
        bool use_mag = (p->text_mode == RS_PEDAL_TEXT_CASSETTE || p->text_mode == RS_PEDAL_TEXT_BROKEN) &&
                       p->text_amount > 0.001f;
        mp.enabled = use_mag ? 1.0f : 0.0f;
        mp.wear_stereo = 1.0f;
        mp.shape = 0; /* Smooth sine for subtle flutter */
        mp.warp = 0.5f;
        mp.morph = 0.0f;
        if (p->text_mode == RS_PEDAL_TEXT_CASSETTE) {
            /* Warm aging cassette: mostly dynamic HF head-wear (filter_xfade ~0.85),
               subtle stereo drift, minimal volume tremolo, rare soft dropouts */
            mp.depth = p->text_amount * 0.08f;
            mp.depth_steer = clampf(e->drift_value * 0.70f, -1.0f, 1.0f);
            mp.rate_hz = 1.0f + p->text_alt * 3.5f;
            mp.stereo_phase = 0.25f;
            mp.wear_depth = p->text_amount * 0.60f;
            mp.wear_gain = clampf(e->wear_value * (0.45f + p->text_amount * 0.45f), -1.0f, 1.0f);
            mp.wear_pan = clampf(e->drift_value * 0.50f, -1.0f, 1.0f);
            mp.dropout_amount = p->text_amount * 0.25f;
            /* Higher dropout_amount pushes random dips closer to dropout_max threshold */
            mp.dropout_steer = clampf(1.0f - (p->text_amount * 0.55f + drift * 0.25f) * fabsf(e->drop_value), 0.0f, 1.0f);
            mp.dropout_min = 0.06f;
            mp.dropout_max = 0.22f;
            mp.filter_xfade = 0.75f + p->text_amount * 0.20f;
            mp.min_hz = 1000.0f + (1.0f - p->text_alt) * 2800.0f;
            mp.q = 0.707f;
        } else if (p->text_mode == RS_PEDAL_TEXT_BROKEN) {
            /* Malfunctioning tape: sporadic deeper dropouts, murky HF loss, stereo skew */
            mp.depth = p->text_amount * 0.18f;
            mp.depth_steer = clampf(e->drift_value * 0.85f, -1.0f, 1.0f);
            mp.rate_hz = 1.5f + p->text_alt * 6.5f;
            mp.stereo_phase = 0.40f;
            mp.wear_depth = p->text_amount * 0.85f;
            mp.wear_gain = clampf(e->wear_value * (0.60f + p->text_amount * 0.40f), -1.0f, 1.0f);
            mp.wear_pan = clampf(e->drift_value * 0.90f, -1.0f, 1.0f);
            mp.dropout_amount = clampf(0.15f + p->text_amount * 0.75f + drift * 0.10f, 0.0f, 1.0f);
            mp.dropout_steer = clampf(1.0f - (0.35f + p->text_amount * 0.65f) * fabsf(e->drop_value), 0.0f, 1.0f);
            mp.dropout_min = 0.04f;
            mp.dropout_max = 0.38f;
            mp.filter_xfade = 0.55f + p->text_amount * 0.30f;
            mp.min_hz = 450.0f + (1.0f - p->text_alt) * 1600.0f;
            mp.q = 0.85f;
        }
        ok &= rs_magnetic_v2_set(e->magnetic, &mp) != 0;

        retro_digital_params dig = retro_digital_defaults();
        dig.normalized = 1.0f;
        dig.bits = 0.0f;
        dig.rate = 0.0f;
        if (p->text_mode == RS_PEDAL_TEXT_BITCOLOR) {
            /* Smooth musical sweep: 0=clean 24b/44.1k, 1=gritty ~4b/~400Hz */
            dig.bits = clampf(p->text_amount * 0.72f, 0.0f, 1.0f);
            dig.rate = clampf(p->text_amount * (0.12f + p->text_alt * 0.42f), 0.0f, 1.0f);
            dig.smooth = 0.20f + (1.0f - p->text_alt) * 0.50f;
            dig.mix = p->text_amount > 0.001f ? clampf(0.25f + p->text_amount * 0.75f, 0.0f, 1.0f) : 0.0f;
            dig.feedback = 0.0f;
            dig.stereo = 0.5f;
        } else if (p->text_mode == RS_PEDAL_TEXT_INTERFERENCE) {
            /* Glitchy aliased digital interference that scales smoothly from 0% */
            dig.bits = clampf(p->text_amount * 0.65f, 0.0f, 1.0f);
            dig.rate = clampf(p->text_amount * (0.18f + p->text_alt * 0.45f), 0.0f, 1.0f);
            dig.smooth = 0.05f + (1.0f - p->text_alt) * 0.15f;
            dig.mix = p->text_amount;
            dig.feedback = clampf(p->text_amount * (0.20f + p->text_alt * 0.45f), 0.0f, 1.0f);
            dig.mod_rate = 0.25f + p->text_alt * 0.65f;
            dig.mod_depth = clampf(p->text_amount * (0.25f + drift * 0.60f), 0.0f, 1.0f);
            dig.stereo = 0.85f;
        } else {
            dig.mix = 0.0f;
        }
        ok &= retro_digital_set(&e->digital, &dig) != 0;
    }

    /* 5. Master EQ (Tilt + HP/LP sweep) & Dynamics & Width */
    {
        float low_hz = 20.0f;
        float high_hz = 20000.0f;
        if (p->filter_alt < 0.47f) {
            float t = p->filter_alt / 0.47f;
            high_hz = 350.0f * powf(20000.0f / 350.0f, t);
        } else if (p->filter_alt > 0.53f) {
            float t = (p->filter_alt - 0.53f) / 0.47f;
            low_hz = 20.0f * powf(1600.0f / 20.0f, t);
        }
        rs_master_eq_params eqp = {
            .low_hz = low_hz,
            .high_hz = high_hz,
            .tone = (p->tilt - 0.5f) * 2.0f,
            .mid_hz = 1000.0f,
            .mid_q = 0.707f,
            .magnitude = 1.0f,
            .enabled = true,
            .low_hard = false,
            .high_hard = false,
            .mode = 0,
        };
        rs_master_eq_set(&e->eq, &eqp);
        rs_master_dynamics_v2_set(&e->dynamics, p->squash_alt);
        e->width.target = p->width_alt;
        e->clip.target = 0.75f;
    }
    return ok;
}

bool rs_pedal_prepare(rs_pedal_engine *e, float sample_rate, bool oversampling) {
    if (!e || !isfinite(sample_rate) || sample_rate < 8000.0f || sample_rate > 192000.0f) {
        return false;
    }
    e->sample_rate = sample_rate;
    e->oversampling = oversampling;

    if (!rs_dist_v2_tube_prepare_oversampling(e->dist, sample_rate, oversampling)) return false;
    if (!rs_dist_v2_tube_prepare_oversampling(e->echo_dist, sample_rate, false)) return false;
    {
        rs_dist_v2_tube_params off = {.enabled = false};
        (void)rs_dist_v2_tube_set(e->echo_dist, &off);
    }
    (void)retro_wobble_set_v2_controls(e->wobble, 1);
    if (!retro_wobble_prepare(e->wobble, sample_rate)) return false;
    if (!retro_space_prepare(e->space, sample_rate)) return false;
    if (!rs_master_echo_prepare(&e->echo, sample_rate)) return false;
    if (!rs_magnetic_v2_prepare(e->magnetic, sample_rate)) return false;
    if (!retro_digital_prepare(&e->digital, sample_rate)) return false;
    if (!rs_master_eq_prepare(&e->eq, sample_rate)) return false;
    if (!rs_master_dynamics_v2_prepare(&e->dynamics, sample_rate)) return false;
    rs_master_clip_prepare(&e->clip, sample_rate, oversampling ? 2u : 1u);
    rs_stereo_width_prepare(&e->width, sample_rate);

    size_t cap_cap = (size_t)(sample_rate * (float)PEDAL_CAPTURE_MAX_SECONDS);
    if (cap_cap < 2048) cap_cap = 2048;
    if (cap_cap != e->cap_capacity) {
        float *l = calloc(cap_cap, sizeof(float));
        float *r = calloc(cap_cap, sizeof(float));
        if (!l || !r) {
            free(l);
            free(r);
            return false;
        }
        free(e->cap_left);
        free(e->cap_right);
        e->cap_left = l;
        e->cap_right = r;
        e->cap_capacity = cap_cap;
    }

    e->fade_length = (unsigned)(sample_rate * 0.012f);
    if (e->fade_length < 64) e->fade_length = 64;

    rs_noisegen_set_params(&e->drift_gen, 1.0f, 0.55f, 0.85f, 0.5f, true, sample_rate / (float)PEDAL_BLOCK);
    rs_noisegen_set_params(&e->wear_gen,  1.0f, 0.45f, 0.70f, 0.4f, true, sample_rate / (float)PEDAL_BLOCK);
    rs_noisegen_set_params(&e->drop_gen,  1.0f, 0.75f, 0.35f, 0.25f, true, sample_rate / (float)PEDAL_BLOCK);
    e->prepared = true;
    rs_pedal_reset(e);
    apply_module_params(e);
    return true;
}

void rs_pedal_reset(rs_pedal_engine *e) {
    if (!e || !e->prepared) return;
    rs_dist_v2_tube_reset(e->dist);
    rs_dist_v2_tube_reset(e->echo_dist);
    retro_wobble_reset(e->wobble);
    retro_space_reset(e->space);
    rs_master_echo_reset(&e->echo);
    rs_magnetic_v2_reset(e->magnetic);
    retro_digital_reset(&e->digital);
    rs_master_eq_reset(&e->eq);
    rs_master_dynamics_v2_reset(&e->dynamics);
    rs_master_clip_reset(&e->clip);
    rs_stereo_width_reset(&e->width);
    e->dry_delay = (rs_dist_delay){0};
    rs_noisegen_reset(&e->drift_gen, 0x51a7);
    rs_noisegen_reset(&e->wear_gen,  0x2b91);
    rs_noisegen_reset(&e->drop_gen,  0x7c3d);
    e->drift_value = 0.0f;
    e->wear_value = 0.0f;
    e->drop_value = 0.0f;
    e->trem_phase = 0.0f;
    e->vinyl_lp[0] = e->vinyl_lp[1] = 0.0f;
    e->vinyl_hp[0] = e->vinyl_hp[1] = 0.0f;
    e->vinyl_env = 0.0f;
    e->active_order = e->params.chain_order < RS_PEDAL_ORDER_COUNT ? e->params.chain_order : 0;
    e->fade_remaining = 0;
    if (e->cap_left && e->cap_right) {
        memset(e->cap_left, 0, e->cap_capacity * sizeof(float));
        memset(e->cap_right, 0, e->cap_capacity * sizeof(float));
    }
    e->cap_write = 0;
    e->cap_read = 0;
    e->cap_loop_len = e->cap_capacity / 2;
    e->cap_active = false;
    e->cap_mix = 0.0f;
}

bool rs_pedal_set(rs_pedal_engine *e, const rs_pedal_params *params) {
    if (!e || !params) return false;
    rs_pedal_params p = *params;
    p.char_mode = p.char_mode < RS_PEDAL_CHAR_COUNT ? p.char_mode : 0;
    p.move_mode = p.move_mode < RS_PEDAL_MOVE_COUNT ? p.move_mode : 0;
    p.diff_mode = p.diff_mode < RS_PEDAL_DIFF_COUNT ? p.diff_mode : 0;
    p.text_mode = p.text_mode < RS_PEDAL_TEXT_COUNT ? p.text_mode : 0;
    p.chain_order = p.chain_order < RS_PEDAL_ORDER_COUNT ? p.chain_order : 0;

    p.char_amount = clampf(p.char_amount, 0.0f, 1.0f);
    p.move_amount = clampf(p.move_amount, 0.0f, 1.0f);
    p.diff_amount = clampf(p.diff_amount, 0.0f, 1.0f);
    p.text_amount = clampf(p.text_amount, 0.0f, 1.0f);
    p.mix = clampf(p.mix, 0.0f, 1.0f);
    p.tilt = clampf(p.tilt, 0.0f, 1.0f);
    p.drift = clampf(p.drift, 0.0f, 1.0f);
    p.sens = clampf(p.sens, 0.0f, 1.0f);
    p.echo_time = clampf(p.echo_time, 0.0f, 1.0f);
    p.out_level = clampf(p.out_level, 0.0f, 1.0f);

    p.char_alt = clampf(p.char_alt, 0.0f, 1.0f);
    p.move_alt = clampf(p.move_alt, 0.0f, 1.0f);
    p.diff_alt = clampf(p.diff_alt, 0.0f, 1.0f);
    p.text_alt = clampf(p.text_alt, 0.0f, 1.0f);
    p.width_alt = clampf(p.width_alt, 0.0f, 1.0f);
    p.filter_alt = clampf(p.filter_alt, 0.0f, 1.0f);
    p.noise_alt = clampf(p.noise_alt, 0.0f, 1.0f);
    p.squash_alt = clampf(p.squash_alt, 0.0f, 1.0f);
    p.grain_alt = clampf(p.grain_alt, 0.0f, 1.0f);
    p.pad_alt = clampf(p.pad_alt, 0.0f, 1.0f);

    if (e->prepared && p.chain_order != e->active_order && e->fade_remaining == 0) {
        e->fade_remaining = e->fade_length;
    }

    e->params = p;
    if (e->prepared) {
        return apply_module_params(e);
    }
    return true;
}

static void process_tremolo(rs_pedal_engine *e, float *left, float *right, size_t n) {
    const float depth = e->params.move_amount;
    if (depth <= 0.001f) return;
    const float rate_hz = 0.6f + e->params.move_alt * 11.4f;
    const float step = 6.283185307179586f * rate_hz / e->sample_rate;
    const float stereo_offset = 1.5707963267948966f * (0.25f + e->params.width_alt * 0.75f);
    for (size_t i = 0; i < n; ++i) {
        float lfo_l = 0.5f + 0.5f * sinf(e->trem_phase);
        float lfo_r = 0.5f + 0.5f * sinf(e->trem_phase + stereo_offset);
        left[i] *= (1.0f - depth * (1.0f - lfo_l));
        right[i] *= (1.0f - depth * (1.0f - lfo_r));
        e->trem_phase += step;
        if (e->trem_phase >= 6.283185307179586f) {
            e->trem_phase -= 6.283185307179586f;
        }
    }
}

static void process_vinyl_noise(rs_pedal_engine *e, float *left, float *right, size_t n,
                                float amount, float tone) {
    if (amount <= 0.001f) return;
    const float lp_coeff = 0.06f + tone * 0.55f;
    const float crackle_prob = 0.0004f + amount * 0.0025f;
    const float gain = amount * 0.055f;

    for (size_t i = 0; i < n; ++i) {
        float sig = 0.5f * (fabsf(left[i]) + fabsf(right[i]));
        e->vinyl_env += (sig - e->vinyl_env) * 0.003f;
        float follow = 0.35f + clampf(e->vinyl_env * 3.5f, 0.0f, 1.0f);

        for (unsigned c = 0; c < 2; ++c) {
            float w = next_white(&e->vinyl_rng);
            float crackle = 0.0f;
            float u = 0.5f * (next_white(&e->vinyl_rng) + 1.0f);
            if (u < crackle_prob) {
                crackle = next_white(&e->vinyl_rng) * 3.2f;
            }
            e->vinyl_lp[c] += lp_coeff * (w + crackle - e->vinyl_lp[c]);
            e->vinyl_hp[c] += 0.02f * (e->vinyl_lp[c] - e->vinyl_hp[c]);
            float colored = (e->vinyl_lp[c] - e->vinyl_hp[c]) * gain * follow;
            if (c == 0) left[i] += colored;
            else right[i] += colored;
        }
    }
}

static void process_slot(rs_pedal_engine *e, unsigned slot, float *left, float *right, size_t n) {
    const rs_pedal_params *p = &e->params;
    switch (slot) {
        case RS_PEDAL_SLOT_CHAR:
            if (p->char_mode != RS_PEDAL_CHAR_OFF && p->char_amount > 0.001f) {
                rs_dist_v2_tube_process(e->dist, left, right, n);
            }
            break;

        case RS_PEDAL_SLOT_MOVE:
            if (p->move_mode == RS_PEDAL_MOVE_TREMOLO) {
                process_tremolo(e, left, right, n);
            } else if (p->move_mode != RS_PEDAL_MOVE_OFF && p->move_amount > 0.001f) {
                retro_wobble_process(e->wobble, left, right, left, right, n);
            }
            break;

        case RS_PEDAL_SLOT_DIFF:
            if ((p->diff_mode == RS_PEDAL_DIFF_ROOM || p->diff_mode == RS_PEDAL_DIFF_HALL) &&
                p->diff_amount > 0.001f) {
                retro_space_process(e->space, left, right, n);
            } else if (p->diff_mode >= RS_PEDAL_DIFF_ECHO && p->diff_amount > 0.001f) {
                rs_master_echo_params ep = {
                    .amount = p->diff_amount,
                    .feedback = 0.05f + p->diff_alt * 0.85f,
                    .time_l = 0.04f + p->echo_time * 1.16f,
                    .time_r = 0.04f + p->echo_time * 1.16f * (0.94f + p->width_alt * 0.12f),
                    .width = p->width_alt * 2.0f,
                    .ping = p->width_alt > 0.6f ? (p->width_alt - 0.6f) * 2.0f : 0.0f,
                    .duck = 0.0f,
                    .smooth = 0.25f,
                    .low = 80.0f,
                    .high = 3200.0f + p->tilt * 10000.0f,
                    .scrub = 0.0f,
                    .flux_scale = p->drift * 0.6f,
                    .grains = p->diff_mode == RS_PEDAL_DIFF_COLLAGE
                                  ? (0.25f + p->grain_alt * 0.75f)
                                  : (p->diff_mode == RS_PEDAL_DIFF_REVERSE ? 0.85f : 0.0f),
                    .pitch = p->diff_mode == RS_PEDAL_DIFF_COLLAGE ? ((p->grain_alt - 0.5f) * 12.0f) : 0.0f,
                    .reverse = p->diff_mode == RS_PEDAL_DIFF_REVERSE,
                    .invert = false,
                    .enabled = true,
                    .sync = false,
                    .sync_r = false,
                    .link = false,
                    .solo = false,
                    .throw_gate = false,
                    .clear_gate = false,
                };
                rs_master_compressor_targets comp = {0};
                rs_master_echo_process(&e->echo, &ep, e->echo_dist, comp, 120.0, left, right, n);
            }
            break;

        case RS_PEDAL_SLOT_TEXT:
            if (p->text_mode == RS_PEDAL_TEXT_CASSETTE || p->text_mode == RS_PEDAL_TEXT_BROKEN) {
                if (p->text_amount > 0.001f) {
                    (void)rs_magnetic_v2_process(e->magnetic, left, right, n, 1);
                }
            } else if (p->text_mode == RS_PEDAL_TEXT_BITCOLOR ||
                       p->text_mode == RS_PEDAL_TEXT_INTERFERENCE) {
                if (p->text_amount > 0.001f) {
                    retro_digital_process(&e->digital, left, right, left, right, n);
                }
            } else if (p->text_mode == RS_PEDAL_TEXT_VINYL) {
                process_vinyl_noise(e, left, right, n, p->text_amount, p->text_alt);
            }
            break;

        default:
            break;
    }
}

static void process_capture(rs_pedal_engine *e, float *left, float *right, size_t n) {
    if (!e->cap_left || !e->cap_right || !e->cap_capacity) return;

    if (e->params.capture && !e->cap_active) {
        /* Engage capture: loop the most recent ~0.5..1.5s based on echo_time */
        size_t target_len = (size_t)(e->sample_rate * (0.25f + e->params.echo_time * 1.25f));
        if (target_len < 1024) target_len = 1024;
        if (target_len > e->cap_capacity) target_len = e->cap_capacity;
        e->cap_loop_len = target_len;
        e->cap_read = (e->cap_write + e->cap_capacity - e->cap_loop_len) % e->cap_capacity;
        e->cap_active = true;
    } else if (!e->params.capture && e->cap_active) {
        e->cap_active = false;
    }

    const float target_mix = e->cap_active ? 1.0f : 0.0f;
    const float slew = 1.0f / (float)PEDAL_CAPTURE_XFADE;

    for (size_t i = 0; i < n; ++i) {
        if (!e->cap_active) {
            e->cap_left[e->cap_write] = left[i];
            e->cap_right[e->cap_write] = right[i];
            e->cap_write = (e->cap_write + 1) % e->cap_capacity;
        }
        if (e->cap_mix < target_mix) {
            e->cap_mix += slew;
            if (e->cap_mix > 1.0f) e->cap_mix = 1.0f;
        } else if (e->cap_mix > target_mix) {
            e->cap_mix -= slew;
            if (e->cap_mix < 0.0f) e->cap_mix = 0.0f;
        }
        if (e->cap_mix > 0.0f) {
            /* Crossfade loop seam softly */
            size_t loop_start = (e->cap_write + e->cap_capacity - e->cap_loop_len) % e->cap_capacity;
            size_t offset = (e->cap_read + e->cap_capacity - loop_start) % e->cap_capacity;
            float cl = e->cap_left[e->cap_read];
            float cr = e->cap_right[e->cap_read];
            if (offset < PEDAL_CAPTURE_XFADE && e->cap_loop_len > PEDAL_CAPTURE_XFADE * 2) {
                float a = (float)offset / (float)PEDAL_CAPTURE_XFADE;
                size_t tail_idx = (e->cap_write + e->cap_capacity - PEDAL_CAPTURE_XFADE + offset) % e->cap_capacity;
                cl = cl * a + e->cap_left[tail_idx] * (1.0f - a);
                cr = cr * a + e->cap_right[tail_idx] * (1.0f - a);
            }
            left[i] = left[i] * (1.0f - e->cap_mix) + cl * e->cap_mix;
            right[i] = right[i] * (1.0f - e->cap_mix) + cr * e->cap_mix;
            e->cap_read = loop_start + ((offset + 1) % e->cap_loop_len);
            if (e->cap_read >= e->cap_capacity) e->cap_read -= e->cap_capacity;
        }
    }
}

void rs_pedal_process(rs_pedal_engine *e,
                      const float *in_left, const float *in_right,
                      float *out_left, float *out_right,
                      size_t frames) {
    if (!e || !e->prepared || !in_left || !in_right || !out_left || !out_right || !frames) {
        return;
    }

    if (e->params.bypass) {
        if (in_left != out_left) memmove(out_left, in_left, frames * sizeof(float));
        if (in_right != out_right) memmove(out_right, in_right, frames * sizeof(float));
        return;
    }

    float dry_l[PEDAL_BLOCK], dry_r[PEDAL_BLOCK];
    float wet_l[PEDAL_BLOCK], wet_r[PEDAL_BLOCK];

    /* Input sensitivity: -12 dB .. +12 dB around 0.5 */
    const float sens_gain = powf(10.0f, ((e->params.sens - 0.5f) * 24.0f) * 0.05f);
    /* Output level: -18 dB .. +12 dB around 0.5 */
    const float out_gain = powf(10.0f, ((e->params.out_level - 0.5f) * 30.0f) * 0.05f);
    /* Hardware -12 dB pad simulation + matching +12 dB digital makeup */
    const bool pad_on = e->params.pad_alt >= 0.5f;
    const float pad_in = pad_on ? 0.25118864f : 1.0f;
    const float pad_makeup = pad_on ? 3.9810717f : 1.0f;

    size_t offset = 0;
    while (offset < frames) {
        size_t n = frames - offset;
        if (n > PEDAL_BLOCK) n = PEDAL_BLOCK;

        /* Advance global drift & organic tape wear/dropout LFOs once per 64-frame block */
        e->drift_value = rs_noisegen_get_value(&e->drift_gen);
        e->wear_value = rs_noisegen_get_value(&e->wear_gen);
        e->drop_value = rs_noisegen_get_value(&e->drop_gen);
        apply_module_params(e);

        for (size_t i = 0; i < n; ++i) {
            float l = in_left[offset + i] * pad_in * pad_makeup;
            float r = in_right[offset + i] * pad_in * pad_makeup;
            dry_l[i] = l;
            dry_r[i] = r;
            wet_l[i] = l * sens_gain;
            wet_r[i] = r * sens_gain;
        }

        /* Optional background vinyl/tape dust floor (ALT Drift knob) */
        if (e->params.noise_alt > 0.001f) {
            process_vinyl_noise(e, wet_l, wet_r, n, e->params.noise_alt, 0.5f);
        }

        /* Capture / freeze buffer sits right before the 4 reorderable slots */
        process_capture(e, wet_l, wet_r, n);

        /* Run the 4 reorderable slots */
        unsigned order[RS_PEDAL_SLOT_COUNT];
        rs_pedal_order_slots(e->active_order, order);
        for (unsigned s = 0; s < RS_PEDAL_SLOT_COUNT; ++s) {
            process_slot(e, order[s], wet_l, wet_r, n);
        }

        /* Anti-click gain dip when switching chain order */
        if (e->fade_remaining > 0) {
            for (size_t i = 0; i < n; ++i) {
                if (e->fade_remaining > 0) {
                    float half = 0.5f * (float)e->fade_length;
                    float pos = (float)(e->fade_length - e->fade_remaining);
                    float g = fabsf(pos - half) / half;
                    wet_l[i] *= g;
                    wet_r[i] *= g;
                    --e->fade_remaining;
                    if (e->fade_remaining == e->fade_length / 2) {
                        e->active_order = e->params.chain_order;
                    }
                }
            }
        }

        /* Master EQ, Stereo Width, Dynamics, Soft Clipper */
        rs_master_eq_process(&e->eq, wet_l, wet_r, n);
        rs_stereo_width_process(&e->width, wet_l, wet_r, n);
        if (e->params.squash_alt > 0.001f) {
            for (size_t i = 0; i < n; ++i) {
                rs_master_dynamics_v2_process1(&e->dynamics, &wet_l[i], &wet_r[i]);
            }
        }
        rs_master_clip_process(&e->clip, true, wet_l, wet_r, n);

        /* Dry/Wet latency alignment (prevents comb filtering when oversampling + mix < 100%) */
        unsigned wet_latency = e->clip.oversampling.latency;
        if (e->params.char_mode != RS_PEDAL_CHAR_OFF && e->params.char_amount > 0.001f) {
            wet_latency += rs_dist_v2_tube_latency(e->dist);
        }
        if (wet_latency > 0) {
            rs_dist_delay_process(&e->dry_delay, wet_latency, dry_l, dry_r, n);
        }

        /* Dry/Wet Mix + Master Output Level */
        const float mix = e->params.mix;
        const float dry_mix = 1.0f - mix;
        for (size_t i = 0; i < n; ++i) {
            out_left[offset + i] = (dry_l[i] * dry_mix + wet_l[i] * mix) * out_gain;
            out_right[offset + i] = (dry_r[i] * dry_mix + wet_r[i] * mix) * out_gain;
        }

        offset += n;
    }
}
