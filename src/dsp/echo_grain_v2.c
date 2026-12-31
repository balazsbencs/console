#include "echo_grain_v2.h"
#include <stddef.h>

_Static_assert(sizeof(rs_echo_grain_v2) == 48, "Native grain layout");

static float edge_window(float delay_samples, float max_delay) {
    if (delay_samples >= 128.0f) {
        if (delay_samples <= max_delay - 128.0f) {
            return 1.0f;
        }
        delay_samples = max_delay - delay_samples;
    }
    delay_samples = delay_samples * 0.0078125f;
    if (delay_samples < 0.0f) {
        return 0.0f;
    }
    return delay_samples <= 1.0f ? delay_samples : 1.0f;
}

static float ring_tap(const rs_echo_ring_v2 *ring, uint32_t age) {
    age &= ring->mask;
    if (ring->unwritten && (!age || age > ring->mask + 1 - ring->unwritten)) {
        return 0.0f;
    }
    return ring->samples[(ring->head - age) & ring->mask];
}

static float ring_read_linear(const rs_echo_ring_v2 *ring, float delay_samples) {
    uint32_t idx = (uint32_t)delay_samples;
    float s0 = ring_tap(ring, idx);
    return (ring_tap(ring, idx + 1) - s0) * (delay_samples - (float)idx) + s0;
}

void rs_echo_grain_v2_read(
    rs_echo_grain_v2 *grain,
    const rs_echo_ring_v2 *ring_left,
    const rs_echo_ring_v2 *ring_right,
    float *out_left,
    float *out_right,
    float delay_left,
    float delay_right,
    float playback_rate,
    float max_delay) {
    delay_left = delay_left + grain->offset;
    delay_right = grain->offset + delay_right;
    if (delay_left < 0.0f || delay_right > max_delay ||
        delay_left > max_delay || delay_right < 0.0f) {
        grain->active = 0;
        return;
    }

    float shift = ((1.0f - playback_rate) * grain->phase) * grain->rate;
    delay_left = delay_left + shift;
    delay_right = delay_right + shift;

    float edge_l = edge_window(delay_left, max_delay);
    float edge_r = edge_window(delay_right, max_delay);
    if (edge_l == 0.0f && edge_r == 0.0f) {
        grain->active = 0;
        return;
    }

    float sample_l = edge_l > 0.0f ? edge_l * ring_read_linear(ring_left, delay_left) : 0.0f;
    float sample_r = edge_r > 0.0f ? edge_r * ring_read_linear(ring_right, delay_right) : 0.0f;

    float norm_phase = grain->phase * grain->inverse_duration;
    norm_phase = (1.0f - norm_phase) * norm_phase;
    float envelope = (((0.21985086798667908f * norm_phase + 1.1121230125427246f) * norm_phase +
                       3.1418919563293457f) * norm_phase + 3.1415839195251465f) * norm_phase;

    *out_left = (grain->pan[2] * sample_r + grain->pan[0] * sample_l) * envelope;
    *out_right = (sample_r * grain->pan[3] + sample_l * grain->pan[1]) * envelope;

    grain->phase = grain->phase_step + grain->phase;
    if (grain->phase >= grain->duration) {
        grain->active = 0;
    }
}

_Static_assert(offsetof(rs_echo_scheduler_v2, index) == 0xba0, "Native scheduler layout");

static float next_random(rs_echo_scheduler_v2 *scheduler) {
    uint64_t idx = scheduler->index % 624;
    uint64_t next = (idx + 1) % 624;
    uint64_t other = (idx + 397) % 624;
    uint32_t word = (scheduler->random[idx] & 0x80000000u) |
                    (scheduler->random[next] & 0x7fffffffu);
    word = scheduler->random[other] ^ (word >> 1) ^ ((0u - (word & 1u)) & 0x9908b0dfu);
    scheduler->random[idx] = word;
    scheduler->index = next;

    word ^= word >> 11;
    word ^= (word << 7) & 0x9d2c5680u;
    word ^= (word << 15) & 0xefc60000u;
    word ^= word >> 18;
    return (float)word * 0x1p-32f * (scheduler->random_high - scheduler->random_low) +
           scheduler->random_low;
}

void rs_echo_scheduler_v2_tick(
    rs_echo_scheduler_v2 *scheduler,
    const rs_echo_ring_v2 *ring_left,
    const rs_echo_ring_v2 *ring_right,
    float *out_left,
    float *out_right,
    float delay_left,
    float delay_right,
    float playback_rate) {
    if (!scheduler || !ring_left || !ring_right || !out_left || !out_right ||
        !(scheduler->rate > 0.0f)) {
        return;
    }
    scheduler->elapsed = 1.0f / scheduler->rate + scheduler->elapsed;
    float sum_left = 0.0f;
    float sum_right = 0.0f;
    uint64_t voice_count = scheduler->voices <= 10 ? scheduler->voices : 10;

    for (uint64_t i = 0; i < voice_count; ++i) {
        rs_echo_grain_v2 *grain = &scheduler->grain[i];
        float voice_left = 0.0f;
        float voice_right = 0.0f;

        if (!grain->active) {
            if (scheduler->interval >= scheduler->elapsed) {
                continue;
            }
            float span = scheduler->spread_fraction * scheduler->max_delay * 0.5f;
            float offset = next_random(scheduler) * span;
            float tap_l = offset + delay_left;
            float tap_r = offset + delay_right;
            if (!(tap_l > 0.0f && tap_l < scheduler->max_delay &&
                  tap_r > 0.0f && tap_r < scheduler->max_delay)) {
                continue;
            }

            float pan = next_random(scheduler);
            float inv_draw = next_random(scheduler) * 0.5f + 0.5f;
            float duration = span / scheduler->rate;
            float min_duration = (scheduler->interval + scheduler->interval) /
                                 (float)voice_count;
            if (duration < min_duration) {
                duration = min_duration;
            }
            float one_sample = 1.0f / scheduler->rate;
            if (duration < one_sample) {
                duration = one_sample;
            }

            *grain = (rs_echo_grain_v2){
                .active = 1,
                .rate = scheduler->rate,
                .offset = offset,
                .duration = duration,
                .inverted = inv_draw < scheduler->invert_probability,
                .phase_step = 1.0f / scheduler->rate,
                .inverse_duration = 1.0f / duration,
                .pan = {1.0f, 0.0f, 0.0f, 1.0f}
            };
            if (pan > 0.0f) {
                grain->pan[1] = pan;
                grain->pan[0] = 1.0f - pan;
            } else if (pan < 0.0f) {
                grain->pan[2] = -pan;
                grain->pan[3] = 1.0f + pan;
            }
            scheduler->elapsed = 0.0f;
        }

        float rate = (grain->inverted && playback_rate != 0.0f)
            ? (1.0f / playback_rate)
            : playback_rate;
        rs_echo_grain_v2_read(
            grain, ring_left, ring_right, &voice_left, &voice_right,
            delay_left, delay_right, rate, scheduler->max_delay);
        sum_left += voice_left;
        sum_right += voice_right;
    }

    *out_left = sum_left;
    *out_right = sum_right;
}
