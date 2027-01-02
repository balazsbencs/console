#ifndef RS_PEDAL_CONTROLS_H
#define RS_PEDAL_CONTROLS_H

#include "pedal_engine.h"
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/*
 * Pure C11 hardware UI state machine for the screenless 10-knob Daisy Seed pedal.
 * Handles:
 *  - Primary / ALT / Preset soft-takeover (catch) across all 10 potentiometers
 *  - 4 RGB slot buttons: tap to cycle algorithm, hold + tap another slot to swap order
 *  - ALT hold or double-tap latch
 *  - PRE tap to cycle 16 presets, hold to save current preset
 *  - FS2 Capture / Gesture recording (50 Hz control-rate knob automation loop)
 *  - Automatic 0 dB / -12 dB hardware pad calibration (hold ALT + PRE)
 */

enum {
    RS_CTRL_POT_COUNT = 10,
    RS_CTRL_BTN_COUNT = 6,   /* 0..3 = CHAR/MOVE/DIFF/TEXT, 4 = ALT, 5 = PRE */
    RS_CTRL_PRESET_COUNT = 16,
    RS_CTRL_GESTURE_MAX_FRAMES = 400 /* 8 seconds @ 50 Hz */
};

typedef enum {
    RS_BTN_CHAR = 0,
    RS_BTN_MOVE = 1,
    RS_BTN_DIFF = 2,
    RS_BTN_TEXT = 3,
    RS_BTN_ALT  = 4,
    RS_BTN_PRE  = 5
} rs_pedal_button_id;

typedef struct {
    uint8_t r, g, b;
} rs_rgb;

typedef struct {
    rs_pedal_params params;
    rs_pedal_params presets[RS_CTRL_PRESET_COUNT];
    uint8_t active_preset;

    /* Pot smoothing + soft-takeover catch state */
    float pot_filtered[RS_CTRL_POT_COUNT];
    float pot_last_raw[RS_CTRL_POT_COUNT];
    bool pot_caught[RS_CTRL_POT_COUNT];
    bool pots_initialized;

    /* Layer & button edge/hold state */
    bool alt_held;
    bool alt_latched;
    bool btn_prev[RS_CTRL_BTN_COUNT];
    uint16_t btn_hold_ticks[RS_CTRL_BTN_COUNT];
    bool btn_consumed[RS_CTRL_BTN_COUNT];
    int8_t reorder_anchor; /* -1 = none, 0..3 = held slot waiting for swap tap */

    /* Footswitch 2 (Capture / Gesture) */
    bool fs2_prev;
    uint16_t fs2_hold_ticks;
    bool gesture_recording;
    bool gesture_playing;
    uint16_t gesture_len;
    uint16_t gesture_pos;
    float gesture_primary[RS_CTRL_GESTURE_MAX_FRAMES][RS_CTRL_POT_COUNT];

    /* Auto-pad calibration (0 dB / -12 dB hardware switch on D8) */
    bool calibrating_pad;
    uint16_t cal_ticks;
    float cal_peak;
    bool hardware_pad_active;

    /* Visual confirmation timers (50 Hz ticks) */
    uint8_t order_flash_ticks;
    uint8_t save_flash_ticks;
    uint16_t tick_counter;
    bool preset_dirty; /* Set when a preset or pad calibration should be saved to QSPI */
} rs_pedal_controls;

void rs_pedal_controls_init(rs_pedal_controls *c);

/*
 * Call at 50 Hz (every 20 ms) from the main loop.
 *  - pots[0..9]: normalized 0..1 ADC readings
 *  - btns[0..5]: true when pressed
 *  - fs2: true when Footswitch 2 is pressed
 *  - input_peak: peak |sample| observed in audio callback since last tick
 */
void rs_pedal_controls_tick(rs_pedal_controls *c,
                            const float pots[RS_CTRL_POT_COUNT],
                            const bool btns[RS_CTRL_BTN_COUNT],
                            bool fs2,
                            float input_peak);

/* Compute the 6 RGB LED colors (0..3 = Slots, 4 = ALT, 5 = PRE/Status). */
void rs_pedal_controls_leds(const rs_pedal_controls *c, rs_rgb leds[6]);

#endif
