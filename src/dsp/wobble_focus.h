#ifndef RETRO_WOBBLE_FOCUS_H
#define RETRO_WOBBLE_FOCUS_H

/* Native cPlugChain hp6/hp6/lp6/lp6 Focus, sixty-four frames per call.
 * This is a complementary split: the caller rejoins the remainder after
 * processing the band. Wobble has no remainder delay or container bypass. */
typedef struct {
    float target, current, history;
    int bypass;
} retro_wobble_focus_leaf;

typedef struct {
    float rate, slew_feed, low_hz, high_hz;
    retro_wobble_focus_leaf leaf[2][4];
} retro_wobble_focus;

int retro_wobble_focus_prepare(retro_wobble_focus *state, float sample_rate);
int retro_wobble_focus_set(retro_wobble_focus *state, float low_hz, float high_hz);
/* Native SoftResetAudio: zero histories and settle coefficients, retaining
 * the bypass flags established by parameter changes and previous processing. */
void retro_wobble_focus_reset(retro_wobble_focus *state);
/* Band is processed in-place; remainder arrays must be distinct from band.
 * Silent input context forces zero input. Returns band activity 0/1, or -1
 * for invalid pointers/state/activity. Never infers activity from amplitudes. */
int retro_wobble_focus_process(retro_wobble_focus *state, float left[64], float right[64],
    float remainder_left[64], float remainder_right[64], int input_active);

#endif
