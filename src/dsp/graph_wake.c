#include "graph_wake.h"
#include <math.h>
#include <string.h>

float rs_graph_gain_product(const rs_graph_gain_term *terms, size_t count) {
    float gain = 1.0f;
    for (size_t i = 0; i < count; ++i) {
        float value = terms[i].value;
        if (terms[i].invert) value = 1.0f - value;
        if (terms[i].polarity_switch) {
            if (value >= 0.5f) gain = -gain;
        } else {
            gain *= value;
        }
    }
    return gain;
}

int rs_graph_gain_drive(float current, float previous, int driver_index,
                        uint8_t *link_marked) {
    if (*link_marked || (driver_index != -1 && current == 0.0f && previous == 0.0f))
        return 0;
    *link_marked = 1;
    return 1;
}

rs_graph_port_action rs_graph_port_begin(rs_graph_port_clock *clock,
                                         int32_t timestamp) {
    if (clock->timestamp == timestamp)
        return clock->evaluating ? RS_GRAPH_PORT_CYCLE_ZERO_ACTIVE : RS_GRAPH_PORT_REPLAY;
    clock->timestamp = timestamp;
    clock->evaluating = 1;
    return RS_GRAPH_PORT_PULL;
}

void rs_graph_port_end(rs_graph_port_clock *clock) { clock->evaluating = 0; }
uint8_t rs_graph_link_activity(float activity) { return activity != 0.0f; }

rs_graph_gain_notification rs_graph_gain_notify(uint8_t *cached,
    uint8_t input_active, int changed_key, int timestamp_key) {
    if (changed_key == timestamp_key) return RS_GRAPH_GAIN_NOTIFY_TIMESTAMP;
    *cached = 0;
    return input_active ? RS_GRAPH_GAIN_NOTIFY_DRIVE : RS_GRAPH_GAIN_NOTIFY_NONE;
}

int rs_graph_gain_conn_prepare(rs_graph_gain_conn *c, float sample_rate, int driver_index) {
    if (!c || !isfinite(sample_rate) || sample_rate <= 0.0f) return 0;
    float ratio = 20.0f / sample_rate;
    float arg = ratio < 0.49998998641967773f ? (-6.2831854820251465f * ratio) : -3.1415297985076904f;
    c->coeff = 1.0f - expf(arg);
    c->driver_index = driver_index;
    c->previous = 0.0f;
    c->silent_start = 1;
    c->driver_marked = 0;
    return 1;
}

void rs_graph_gain_conn_reset(rs_graph_gain_conn *c, float initial_gain) {
    if (!c) return;
    c->previous = fabsf(initial_gain) < 9.999999717180685e-10f ? 0.0f : initial_gain;
    c->silent_start = 1;
    c->driver_marked = 0;
}

float rs_graph_gain_conn_process64(rs_graph_gain_conn *c, float expr_gain,
    float input_activity, float left[64], float right[64]) {
    if (!c || !left || !right) return 0.0f;
    if (!isfinite(expr_gain)) expr_gain = 0.0f;
    if (!isfinite(input_activity) || input_activity == 0.0f) {
        c->previous = 0.0f;
        c->driver_marked = 0;
        c->silent_start = 1;
        return 0.0f;
    }
    float target = expr_gain * input_activity;
    if (fabsf(target) < 9.999999717180685e-10f) target = 0.0f;
    float out_activity = 1.0f;
    if (c->silent_start || fabsf(c->previous - target) <= 9.999999747378752e-05f) {
        c->previous = target;
        out_activity = target;
        if (c->driver_index == -1 && target == 0.0f && !isnan(target)) {
            memset(left, 0, 64 * sizeof(float));
            memset(right, 0, 64 * sizeof(float));
        } else if (target != 0.0f && target != 1.0f) {
            for (unsigned i = 0; i < 64; ++i) {
                left[i] *= target;
                right[i] *= target;
            }
        }
    } else {
        if (fabsf(c->previous) < 9.999999717180685e-10f) c->previous = 0.0f;
        for (unsigned k = 0; k < 32; ++k) {
            c->previous = (target - c->previous) * c->coeff + c->previous;
            left[2 * k] *= c->previous;
            right[2 * k] *= c->previous;
            left[2 * k + 1] *= c->previous;
            right[2 * k + 1] *= c->previous;
        }
        out_activity = 1.0f;
    }
    c->driver_marked = (out_activity == 0.0f && !isnan(out_activity)) ? 1 : 0;
    c->silent_start = (input_activity == 0.0f) ? 1 : 0;
    return out_activity;
}

float rs_graph_port_merge64(float dst_left[64], float dst_right[64], float dst_activity,
    const float *src_left, const float *src_right, float src_activity) {
    if (!dst_left || !dst_right || !src_left) return dst_activity;
    if (src_activity == 0.0f && !isnan(src_activity)) return dst_activity;
    const float *sr = src_right ? src_right : src_left;
    if (dst_activity == 0.0f && !isnan(dst_activity)) {
        memcpy(dst_left, src_left, 64 * sizeof(float));
        memcpy(dst_right, sr, 64 * sizeof(float));
    } else {
        for (unsigned i = 0; i < 64; ++i) {
            dst_left[i] += src_left[i];
            dst_right[i] += sr[i];
        }
    }
    return 1.0f;
}
