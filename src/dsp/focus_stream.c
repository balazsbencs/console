#include "focus_stream.h"
#include <math.h>
#include <string.h>

int rs_focus_stream_prepare(rs_focus_stream *state, float sample_rate) {
    if (!state) {
        return 0;
    }
    memset(state, 0, sizeof(*state));
    return retro_wobble_focus_prepare(&state->focus, sample_rate);
}

int rs_focus_stream_set(rs_focus_stream *state, float low_hz, float high_hz) {
    return state && retro_wobble_focus_set(&state->focus, low_hz, high_hz);
}

void rs_focus_stream_process(
    rs_focus_stream *state,
    float *left,
    float *right,
    float *rem_left,
    float *rem_right,
    size_t frames) {
    if (!state || !state->focus.rate || !left || !right || !rem_left || !rem_right) {
        return;
    }

    for (size_t j = 0; j < frames; ++j) {
        if (!state->remaining) {
            for (unsigned ch = 0; ch < 2; ++ch) {
                for (unsigned i = 0; i < 4; ++i) {
                    retro_wobble_focus_leaf *leaf = &state->focus.leaf[ch][i];
                    state->process[ch][i] = 0;
                    if (leaf->bypass) {
                        leaf->history = 0.0f;
                        continue;
                    }
                    leaf->current = (leaf->target - leaf->current) * state->focus.slew_feed +
                                    leaf->current;
                    int should_bypass = i < 2
                        ? (leaf->current < 9.999999747378752e-06f)
                        : (leaf->current > 0.9998999834060669f);
                    if (should_bypass) {
                        leaf->bypass = 1;
                    } else {
                        state->process[ch][i] = 1;
                    }
                }
            }
            state->remaining = 64;
        }

        float input[2] = {left[j], right[j]};
        float band[2] = {left[j], right[j]};
        for (unsigned ch = 0; ch < 2; ++ch) {
            for (unsigned i = 0; i < 4; ++i) {
                if (state->process[ch][i]) {
                    retro_wobble_focus_leaf *leaf = &state->focus.leaf[ch][i];
                    float sample = band[ch];
                    leaf->history = (sample - leaf->history) * leaf->current + leaf->history;
                    band[ch] = i < 2 ? (sample - leaf->history) : leaf->history;
                }
            }
        }

        left[j] = band[0];
        right[j] = band[1];
        rem_left[j] = input[0] - band[0];
        rem_right[j] = input[1] - band[1];

        if (!--state->remaining) {
            for (unsigned ch = 0; ch < 2; ++ch) {
                for (unsigned i = 0; i < 4; ++i) {
                    if (state->process[ch][i] &&
                        fabsf(state->focus.leaf[ch][i].history) < 9.999999717180685e-10f) {
                        state->focus.leaf[ch][i].history = 0.0f;
                    }
                }
            }
        }
    }
}
