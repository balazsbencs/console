#include "pedal_controls.h"

#include <math.h>
#include <string.h>

enum {
    HOLD_TICKS_SWAP = 18,    /* ~360 ms @ 50 Hz */
    HOLD_TICKS_SAVE = 50,    /* ~1.0 s @ 50 Hz */
    HOLD_TICKS_GESTURE = 20, /* ~400 ms @ 50 Hz */
    CAL_DURATION_TICKS = 75  /* ~1.5 s @ 50 Hz */
};

static const float k_catch_window = 0.035f;

static float clamp01(float x) {
    if (!isfinite(x)) return 0.0f;
    return x < 0.0f ? 0.0f : (x > 1.0f ? 1.0f : x);
}

static float *primary_ptr(rs_pedal_params *p, unsigned idx) {
    switch (idx) {
        case 0: return &p->char_amount;
        case 1: return &p->move_amount;
        case 2: return &p->diff_amount;
        case 3: return &p->text_amount;
        case 4: return &p->mix;
        case 5: return &p->tilt;
        case 6: return &p->drift;
        case 7: return &p->sens;
        case 8: return &p->echo_time;
        case 9: return &p->out_level;
        default: return NULL;
    }
}

static float *alt_ptr(rs_pedal_params *p, unsigned idx) {
    switch (idx) {
        case 0: return &p->char_alt;
        case 1: return &p->move_alt;
        case 2: return &p->diff_alt;
        case 3: return &p->text_alt;
        case 4: return &p->width_alt;
        case 5: return &p->filter_alt;
        case 6: return &p->noise_alt;
        case 7: return &p->squash_alt;
        case 8: return &p->grain_alt;
        case 9: return &p->pad_alt;
        default: return NULL;
    }
}

static void uncatch_all_pots(rs_pedal_controls *c) {
    for (unsigned i = 0; i < RS_CTRL_POT_COUNT; ++i) {
        c->pot_caught[i] = false;
    }
}

static unsigned find_order_index(const unsigned slots[RS_PEDAL_SLOT_COUNT]) {
    unsigned cand[RS_PEDAL_SLOT_COUNT];
    for (unsigned idx = 0; idx < RS_PEDAL_ORDER_COUNT; ++idx) {
        rs_pedal_order_slots(idx, cand);
        if (cand[0] == slots[0] && cand[1] == slots[1] &&
            cand[2] == slots[2] && cand[3] == slots[3]) {
            return idx;
        }
    }
    return 0;
}

static void swap_slots_in_order(rs_pedal_controls *c, unsigned slot_a, unsigned slot_b) {
    if (slot_a == slot_b || slot_a >= RS_PEDAL_SLOT_COUNT || slot_b >= RS_PEDAL_SLOT_COUNT) {
        return;
    }
    unsigned slots[RS_PEDAL_SLOT_COUNT];
    rs_pedal_order_slots(c->params.chain_order, slots);
    unsigned pos_a = 0, pos_b = 0;
    for (unsigned i = 0; i < RS_PEDAL_SLOT_COUNT; ++i) {
        if (slots[i] == slot_a) pos_a = i;
        if (slots[i] == slot_b) pos_b = i;
    }
    unsigned tmp = slots[pos_a];
    slots[pos_a] = slots[pos_b];
    slots[pos_b] = tmp;
    c->params.chain_order = find_order_index(slots);
    c->order_flash_ticks = 40;
}

void rs_pedal_controls_init(rs_pedal_controls *c) {
    if (!c) return;
    memset(c, 0, sizeof(*c));
    c->params = rs_pedal_defaults();
    for (unsigned i = 0; i < RS_CTRL_PRESET_COUNT; ++i) {
        c->presets[i] = rs_pedal_defaults();
    }
    /* Seed a few contrasting factory presets */
    c->presets[1].char_mode = RS_PEDAL_CHAR_HEAVY;
    c->presets[1].char_amount = 0.65f;
    c->presets[1].diff_mode = RS_PEDAL_DIFF_HALL;
    c->presets[1].diff_amount = 0.55f;
    c->presets[1].chain_order = 12; /* Diff>Char>Move>Text (shoegaze) */

    c->presets[2].char_mode = RS_PEDAL_CHAR_TAPE;
    c->presets[2].move_mode = RS_PEDAL_MOVE_WARPED;
    c->presets[2].move_amount = 0.50f;
    c->presets[2].diff_mode = RS_PEDAL_DIFF_COLLAGE;
    c->presets[2].diff_amount = 0.45f;
    c->presets[2].text_mode = RS_PEDAL_TEXT_BROKEN;
    c->presets[2].text_amount = 0.45f;

    c->reorder_anchor = -1;
}

void rs_pedal_controls_tick(rs_pedal_controls *c,
                            const float pots[RS_CTRL_POT_COUNT],
                            const bool btns[RS_CTRL_BTN_COUNT],
                            bool fs2,
                            float input_peak) {
    if (!c || !pots || !btns) return;
    ++c->tick_counter;
    if (c->order_flash_ticks > 0) --c->order_flash_ticks;
    if (c->save_flash_ticks > 0) --c->save_flash_ticks;

    /* 1. Auto-pad calibration (ALT + PRE held together) */
    if (btns[RS_BTN_ALT] && btns[RS_BTN_PRE] && !c->calibrating_pad &&
        c->btn_hold_ticks[RS_BTN_PRE] >= HOLD_TICKS_SWAP) {
        c->calibrating_pad = true;
        c->cal_ticks = CAL_DURATION_TICKS;
        c->cal_peak = 0.0f;
        c->hardware_pad_active = false; /* Measure unpadded first */
        c->params.pad_alt = 0.0f;
        c->btn_consumed[RS_BTN_ALT] = true;
        c->btn_consumed[RS_BTN_PRE] = true;
    }
    if (c->calibrating_pad) {
        if (input_peak > c->cal_peak) c->cal_peak = input_peak;
        if (c->cal_ticks > 0) {
            --c->cal_ticks;
        } else {
            /* If peak exceeded -3 dBFS (~0.707) unpadded, engage hardware -12 dB line pad */
            c->hardware_pad_active = (c->cal_peak > 0.707f);
            c->params.pad_alt = c->hardware_pad_active ? 1.0f : 0.0f;
            c->calibrating_pad = false;
            c->save_flash_ticks = 25;
            c->preset_dirty = true;
        }
    }

    /* 2. Track ALT button (hold for momentary ALT; tap to toggle latch) */
    bool prev_alt_active = c->alt_held || c->alt_latched;
    c->alt_held = btns[RS_BTN_ALT];
    if (!btns[RS_BTN_ALT] && c->btn_prev[RS_BTN_ALT] && !c->btn_consumed[RS_BTN_ALT]) {
        if (c->btn_hold_ticks[RS_BTN_ALT] < HOLD_TICKS_SWAP) {
            c->alt_latched = !c->alt_latched;
        }
    }
    bool alt_active = c->alt_held || c->alt_latched;
    if (alt_active != prev_alt_active) {
        uncatch_all_pots(c);
    }

    /* 3. Track 4 Slot buttons (tap = cycle mode, hold + tap other = swap order) */
    for (unsigned s = 0; s < RS_PEDAL_SLOT_COUNT; ++s) {
        bool down = btns[s];
        bool was_down = c->btn_prev[s];

        if (down && !was_down) {
            c->btn_hold_ticks[s] = 0;
            c->btn_consumed[s] = false;
            if (c->reorder_anchor >= 0 && (unsigned)c->reorder_anchor != s) {
                swap_slots_in_order(c, (unsigned)c->reorder_anchor, s);
                c->btn_consumed[(unsigned)c->reorder_anchor] = true;
                c->btn_consumed[s] = true;
            }
        } else if (down) {
            if (c->btn_hold_ticks[s] < 60000) ++c->btn_hold_ticks[s];
            if (c->btn_hold_ticks[s] == HOLD_TICKS_SWAP && c->reorder_anchor < 0) {
                c->reorder_anchor = (int8_t)s;
            }
        } else if (was_down) {
            if (c->reorder_anchor == (int8_t)s) {
                c->reorder_anchor = -1;
            }
            if (!c->btn_consumed[s] && c->btn_hold_ticks[s] < HOLD_TICKS_SWAP) {
                if (s == RS_BTN_CHAR) c->params.char_mode = (c->params.char_mode + 1u) % RS_PEDAL_CHAR_COUNT;
                if (s == RS_BTN_MOVE) c->params.move_mode = (c->params.move_mode + 1u) % RS_PEDAL_MOVE_COUNT;
                if (s == RS_BTN_DIFF) c->params.diff_mode = (c->params.diff_mode + 1u) % RS_PEDAL_DIFF_COUNT;
                if (s == RS_BTN_TEXT) c->params.text_mode = (c->params.text_mode + 1u) % RS_PEDAL_TEXT_COUNT;
            }
        }
    }

    /* 4. Track PRE button (tap = next preset, hold = save current preset) */
    {
        bool down = btns[RS_BTN_PRE];
        bool was_down = c->btn_prev[RS_BTN_PRE];
        if (down && !was_down) {
            c->btn_hold_ticks[RS_BTN_PRE] = 0;
            c->btn_consumed[RS_BTN_PRE] = false;
        } else if (down) {
            if (c->btn_hold_ticks[RS_BTN_PRE] < 60000) ++c->btn_hold_ticks[RS_BTN_PRE];
            if (!btns[RS_BTN_ALT] && c->btn_hold_ticks[RS_BTN_PRE] == HOLD_TICKS_SAVE &&
                !c->btn_consumed[RS_BTN_PRE]) {
                c->presets[c->active_preset] = c->params;
                c->save_flash_ticks = 30;
                c->btn_consumed[RS_BTN_PRE] = true;
                c->preset_dirty = true;
            }
        } else if (was_down && !c->btn_consumed[RS_BTN_PRE]) {
            c->active_preset = (uint8_t)((c->active_preset + 1u) % RS_CTRL_PRESET_COUNT);
            c->params = c->presets[c->active_preset];
            c->hardware_pad_active = c->params.pad_alt >= 0.5f;
            uncatch_all_pots(c);
        }
    }

    /* 5. Update ALT hold counter + button history */
    if (btns[RS_BTN_ALT]) {
        if (!c->btn_prev[RS_BTN_ALT]) {
            c->btn_hold_ticks[RS_BTN_ALT] = 0;
            c->btn_consumed[RS_BTN_ALT] = false;
        } else if (c->btn_hold_ticks[RS_BTN_ALT] < 60000) {
            ++c->btn_hold_ticks[RS_BTN_ALT];
        }
    }
    for (unsigned i = 0; i < RS_CTRL_BTN_COUNT; ++i) {
        c->btn_prev[i] = btns[i];
    }

    /* 6. Footswitch 2: Tap = toggle Capture freeze; Hold = record Gesture knob loop */
    if (fs2 && !c->fs2_prev) {
        c->fs2_hold_ticks = 0;
    } else if (fs2) {
        if (c->fs2_hold_ticks < 60000) ++c->fs2_hold_ticks;
        if (c->fs2_hold_ticks == HOLD_TICKS_GESTURE) {
            c->gesture_recording = true;
            c->gesture_playing = false;
            c->gesture_len = 0;
            c->gesture_pos = 0;
        }
    } else if (c->fs2_prev) {
        if (c->gesture_recording) {
            c->gesture_recording = false;
            c->gesture_playing = (c->gesture_len > 4);
            c->gesture_pos = 0;
        } else if (c->gesture_playing && alt_active) {
            /* ALT + tap FS2 clears active gesture */
            c->gesture_playing = false;
            c->gesture_len = 0;
        } else {
            c->params.capture = !c->params.capture;
        }
    }
    c->fs2_prev = fs2;

    /* 7. Potentiometers with EMA smoothing + soft-takeover catch */
    for (unsigned i = 0; i < RS_CTRL_POT_COUNT; ++i) {
        float raw = clamp01(pots[i]);
        if (!c->pots_initialized) {
            c->pot_filtered[i] = raw;
            c->pot_last_raw[i] = raw;
            c->pot_caught[i] = false;
            continue;
        }
        c->pot_filtered[i] += 0.25f * (raw - c->pot_filtered[i]);
        float val = c->pot_filtered[i];
        float *target = alt_active ? alt_ptr(&c->params, i) : primary_ptr(&c->params, i);
        if (!target) continue;

        if (!c->pot_caught[i]) {
            float prev = c->pot_last_raw[i];
            bool crossed = (prev <= *target && val >= *target) || (prev >= *target && val <= *target);
            if (fabsf(val - *target) <= k_catch_window || crossed) {
                c->pot_caught[i] = true;
            }
        }
        if (c->pot_caught[i]) {
            *target = val;
            if (alt_active && i == 9) {
                c->hardware_pad_active = (*target >= 0.5f);
            }
        }
        c->pot_last_raw[i] = val;
    }
    c->pots_initialized = true;

    /* 8. Gesture record / playback (Primary 10 knobs @ 50 Hz) */
    if (c->gesture_recording) {
        if (c->gesture_len < RS_CTRL_GESTURE_MAX_FRAMES) {
            for (unsigned i = 0; i < RS_CTRL_POT_COUNT; ++i) {
                c->gesture_primary[c->gesture_len][i] = *primary_ptr(&c->params, i);
            }
            ++c->gesture_len;
        } else {
            c->gesture_recording = false;
            c->gesture_playing = true;
            c->gesture_pos = 0;
        }
    } else if (c->gesture_playing && c->gesture_len > 0 && !alt_active) {
        for (unsigned i = 0; i < RS_CTRL_POT_COUNT; ++i) {
            *primary_ptr(&c->params, i) = c->gesture_primary[c->gesture_pos][i];
        }
        c->gesture_pos = (uint16_t)((c->gesture_pos + 1u) % c->gesture_len);
    }
}

static rs_rgb mode_color(unsigned mode) {
    /* 0=Off, 1=Amber, 2=Cyan, 3=Emerald, 4=Violet, 5=Crimson */
    static const rs_rgb k_palette[6] = {
        {0, 0, 0},
        {255, 130, 20},
        {20, 210, 255},
        {30, 240, 100},
        {180, 60, 255},
        {255, 35, 50},
    };
    return k_palette[mode < 6 ? mode : 0];
}

void rs_pedal_controls_leds(const rs_pedal_controls *c, rs_rgb leds[6]) {
    if (!c || !leds) return;
    unsigned modes[4] = {
        c->params.char_mode, c->params.move_mode,
        c->params.diff_mode, c->params.text_mode
    };
    for (unsigned s = 0; s < 4; ++s) {
        leds[s] = mode_color(modes[s]);
    }

    /* Sequential white pulse in active chain order after reordering */
    if (c->order_flash_ticks > 0) {
        unsigned slots[4];
        rs_pedal_order_slots(c->params.chain_order, slots);
        unsigned step = (40u - c->order_flash_ticks) / 10u;
        if (step < 4) {
            leds[slots[step]] = (rs_rgb){255, 255, 255};
        }
    }

    /* LED 4: ALT layer (blue when active, yellow blink during pad calibration) */
    if (c->calibrating_pad) {
        bool on = ((c->tick_counter / 4u) & 1u) != 0;
        leds[4] = on ? (rs_rgb){255, 200, 0} : (rs_rgb){0, 0, 0};
    } else if (c->alt_held || c->alt_latched) {
        leds[4] = (rs_rgb){40, 120, 255};
    } else {
        leds[4] = (rs_rgb){0, 0, 0};
    }

    /* LED 5: PRE / Capture / Gesture status */
    if (c->save_flash_ticks > 0) {
        bool on = ((c->tick_counter / 3u) & 1u) != 0;
        leds[5] = on ? (rs_rgb){0, 255, 80} : (rs_rgb){0, 0, 0};
    } else if (c->gesture_recording) {
        leds[5] = (rs_rgb){255, 20, 20};
    } else if (c->params.capture) {
        leds[5] = (rs_rgb){0, 255, 220};
    } else if (c->gesture_playing) {
        bool pulse = ((c->tick_counter / 8u) & 1u) != 0;
        leds[5] = pulse ? (rs_rgb){220, 80, 255} : (rs_rgb){70, 20, 90};
    } else {
        /* Subtle preset color */
        leds[5] = mode_color((unsigned)(c->active_preset % 5u) + 1u);
        leds[5].r /= 4;
        leds[5].g /= 4;
        leds[5].b /= 4;
    }
}
