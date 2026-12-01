#include "dist_v2.h"
#include "curves.h"
#include "relations.h"

#include <math.h>
#include <string.h>

static bool normalized(float value) {
    return value >= 0.0f && value <= 1.0f;
}

bool rs_dist_v2_map(rs_dist_v2_type type, float amount, float mix, float overload,
                    bool enabled, rs_dist_v2_targets *out) {
    static const float makeup[6][3] = {
        {-1.0f, -6.0f, -6.8f}, {0, -3.0f, -4.0f}, {0, -8.0f, -8.1f},
        {0, -4.5f, -4.6f}, {0, -5.5f, -7.0f}, {0, -4.0f, -5.0f},
    };
    static const float bias_scale[] = {1, 1, 1, 1, 1, .05f, .02f, .02f, .01f};
    unsigned index = (unsigned)type;
    if (!out || index >= RS_DIST_V2_TYPE_COUNT ||
        !normalized(amount) || !normalized(mix) || !normalized(overload))
        return false;

    float wet_mix = mix * rs_relation_from_to(amount, 0, .1f, 0, 1, .75f);
    *out = (rs_dist_v2_targets){
        .wet_input = enabled ? wet_mix : 0,
        .dry_mix = enabled ? 1 - wet_mix : 1,
        .makeup_db = index < 6 ?
            retro_scale_fit3(amount, makeup[index][0], makeup[index][2], makeup[index][1]) : 0,
        .dynamic_bias = rs_relation_from_to(overload, 0, 1, 0, .1f, .5f) * bias_scale[index],
        .wet_enabled = enabled && amount > 0,
    };
    return true;
}

bool rs_dist_v2_focus_prepare(rs_dist_v2_focus *state, float rate) {
    if (!state || !isfinite(rate) || rate < 1000 || rate > 1536000)
        return false;
    *state = (rs_dist_v2_focus){ .rate = rate, .low_open = true, .high_open = true };
    return true;
}

static float pole_feed(float hz, float rate) {
    return 1.0f - expf(fminf(hz / rate, .49999f) * -6.2831855f);
}

bool rs_dist_v2_focus_set(rs_dist_v2_focus *state, float low_hz, float high_hz, bool cut) {
    if (!state || !state->rate || !(low_hz >= 20 && low_hz <= 20000) ||
        !(high_hz >= 20 && high_hz <= 20000))
        return false;
    state->low_feed = pole_feed(low_hz, state->rate);
    state->high_feed = pole_feed(high_hz, state->rate);
    state->low_open = low_hz == 20;
    state->high_open = high_hz == 20000;
    state->cut = cut;
    return true;
}

void rs_dist_v2_focus_reset(rs_dist_v2_focus *state) {
    if (state)
        memset(state->history, 0, sizeof(state->history));
}

static float lowpass(float input, float feed, float *history) {
    volatile float biased = (input - *history) + .0001f;
    *history = (biased - .0001f) * feed + *history;
    return *history;
}

void rs_dist_v2_focus_process(rs_dist_v2_focus *state, float *left, float *right,
                              float *remainder_left, float *remainder_right, size_t frames) {
    if (!state || !state->rate || !left || !right)
        return;
    float *band[] = {left, right}, *remainder[] = {remainder_left, remainder_right};
    for (unsigned channel = 0; channel < 2; ++channel) {
        float *history = state->history[channel];
        for (size_t i = 0; i < frames; ++i) {
            float input = band[channel][i], filtered = input;
            if (!state->low_open) {
                filtered -= lowpass(filtered, state->low_feed, &history[0]);
                if (state->cut)
                    filtered -= lowpass(filtered, state->low_feed, &history[1]);
            }
            if (!state->high_open) {
                filtered = lowpass(filtered, state->high_feed, &history[2]);
                if (state->cut)
                    filtered = lowpass(filtered, state->high_feed, &history[3]);
            }
            band[channel][i] = filtered;
            if (remainder[channel])
                remainder[channel][i] = input - filtered;
        }
    }
}
