#include "pedal_controls.h"

#include <assert.h>
#include <math.h>
#include <stdio.h>
#include <string.h>

static void run_ticks(rs_pedal_controls *c, const float pots[10], const bool btns[6],
                      bool fs2, float peak, int n) {
    for (int i = 0; i < n; ++i) {
        rs_pedal_controls_tick(c, pots, btns, fs2, peak);
    }
}

int main(void) {
    rs_pedal_controls c;
    rs_pedal_controls_init(&c);

    float pots[10] = {0.8f, 0.2f, 0.25f, 0.15f, 1.0f, 0.5f, 0.15f, 0.5f, 0.35f, 0.5f};
    bool btns[6] = {false};

    /* 1. Soft-takeover: pot 0 starts at 0.8 while default char_amount is 0.25 -> must NOT jump */
    run_ticks(&c, pots, btns, false, 0.1f, 5);
    assert(fabsf(c.params.char_amount - 0.25f) < 1e-4f);
    assert(!c.pot_caught[0]);

    /* Sweep pot 0 down past 0.25 -> catches and follows to 0.10 */
    pots[0] = 0.10f;
    run_ticks(&c, pots, btns, false, 0.1f, 25);
    assert(c.pot_caught[0]);
    assert(fabsf(c.params.char_amount - 0.10f) < 0.02f);

    /* 2. Tap CHAR button -> cycles algorithm from Tube (1) to Iron (2) */
    btns[RS_BTN_CHAR] = true;
    run_ticks(&c, pots, btns, false, 0.1f, 3);
    btns[RS_BTN_CHAR] = false;
    run_ticks(&c, pots, btns, false, 0.1f, 2);
    assert(c.params.char_mode == RS_PEDAL_CHAR_IRON);

    /* 3. Hold DIFF button (>360ms) + Tap CHAR button -> swaps slots 0 and 2 */
    assert(c.params.chain_order == 0); /* Char>Move>Diff>Text */
    btns[RS_BTN_DIFF] = true;
    run_ticks(&c, pots, btns, false, 0.1f, 20);
    btns[RS_BTN_CHAR] = true;
    run_ticks(&c, pots, btns, false, 0.1f, 2);
    btns[RS_BTN_CHAR] = false;
    btns[RS_BTN_DIFF] = false;
    run_ticks(&c, pots, btns, false, 0.1f, 2);
    unsigned order[4];
    rs_pedal_order_slots(c.params.chain_order, order);
    assert(order[0] == RS_PEDAL_SLOT_DIFF && order[2] == RS_PEDAL_SLOT_CHAR);
    assert(c.order_flash_ticks > 0);

    /* 4. Hold FS2 -> record Gesture automation, release -> loops recorded knob sweep */
    run_ticks(&c, pots, btns, true, 0.1f, 21);
    assert(c.gesture_recording);
    pots[0] = 0.90f;
    run_ticks(&c, pots, btns, true, 0.1f, 15);
    run_ticks(&c, pots, btns, false, 0.1f, 2);
    assert(!c.gesture_recording && c.gesture_playing);
    assert(c.gesture_len >= 10);

    /* 5. Auto-pad calibration: hold ALT + PRE while hot synth peak (0.95) arrives -> engages -12 dB pad */
    assert(!c.hardware_pad_active);
    btns[RS_BTN_ALT] = true;
    btns[RS_BTN_PRE] = true;
    run_ticks(&c, pots, btns, false, 0.95f, 22);
    assert(c.calibrating_pad);
    btns[RS_BTN_ALT] = false;
    btns[RS_BTN_PRE] = false;
    run_ticks(&c, pots, btns, false, 0.95f, 80);
    assert(!c.calibrating_pad);
    assert(c.hardware_pad_active);
    assert(c.params.pad_alt >= 0.5f);
    assert(c.preset_dirty);

    /* 6. LED palette sanity */
    rs_rgb leds[6];
    rs_pedal_controls_leds(&c, leds);
    assert(leds[0].r + leds[0].g + leds[0].b > 0);

    printf("pedal_controls_test: PASS\n");
    return 0;
}
