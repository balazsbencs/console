#include "master_match_v2.h"
#include <math.h>

static double clamp_range(double value, double min_val, double max_val) {
    return fmin(max_val, fmax(min_val, value));
}

void rs_master_match_v2_init(rs_master_match_v2 *state) {
    if (!state) {
        return;
    }
    *state = (rs_master_match_v2){.gated = true};
}

void rs_master_match_v2_restart(rs_master_match_v2 *state, double now_sec) {
    if (!state || !isfinite(now_sec)) {
        return;
    }
    state->locked = true;
    state->unlock_time = now_sec + 3.0;
    state->reset_requested = true;
}

void rs_master_match_v2_idle(rs_master_match_v2 *state, double now_sec) {
    if (!state || !isfinite(now_sec)) {
        return;
    }
    if (state->locked && now_sec >= state->unlock_time) {
        state->locked = false;
    }
}

void rs_master_match_v2_presence(rs_master_match_v2 *state, double peak, double now_sec) {
    if (!state || !isfinite(now_sec)) {
        return;
    }
    bool is_gated = (!isfinite(peak) || peak <= 0.0)
        ? true
        : (20.0 * log10(peak) < (state->gated ? -27.0 : -30.0));
    if (!is_gated && !state->has_measurement) {
        state->has_measurement = true;
    }
    if (is_gated == state->gated) {
        return;
    }
    if (is_gated) {
        state->gone_time = now_sec;
        state->has_gone = true;
    } else if (state->has_gone && now_sec - state->gone_time > 1.0) {
        rs_master_match_v2_restart(state, now_sec);
    }
    state->gated = is_gated;
}

void rs_master_match_v2_difference(rs_master_match_v2 *state, double difference_db,
                                   bool is_readout) {
    if (!state || !isfinite(difference_db)) {
        return;
    }
    if (!state->gated) {
        if (is_readout) {
            state->readout = clamp_range(difference_db, -12.0, 12.0);
        } else {
            state->held = clamp_range(difference_db, -12.0, 12.0);
        }
    }
}

void rs_master_match_v2_output(rs_master_match_v2 *state, double unscaled_db, double magnitude) {
    if (!state || !isfinite(unscaled_db) || !isfinite(magnitude)) {
        return;
    }
    double scaled_db = unscaled_db * magnitude;
    if (state->has_output && state->gated) {
        double delta_db = scaled_db - state->output_db;
        state->held = clamp_range(state->held + delta_db, -12.0, 12.0);
        state->readout = clamp_range(state->readout + delta_db, -12.0, 12.0);
    }
    state->output_db = scaled_db;
    state->has_output = true;
}

bool rs_master_match_v2_apply(
    rs_master_match_v2 *state,
    double now_sec,
    double magnitude,
    double unscaled_db,
    double minimum_db,
    double maximum_db,
    double *result_db) {
    if (!state || state->locked || !state->has_measurement || !result_db ||
        !isfinite(now_sec) || !isfinite(magnitude) || !isfinite(unscaled_db) ||
        !isfinite(minimum_db) || !isfinite(maximum_db) || minimum_db > maximum_db) {
        return false;
    }
    double weight = fmax(magnitude, 0.1);
    *result_db = clamp_range(unscaled_db - state->held / weight, minimum_db, maximum_db);
    rs_master_match_v2_restart(state, now_sec);
    state->has_measurement = false;
    return true;
}
