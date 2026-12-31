#include "master_echo.h"

#include "curves.h"
#include "relations.h"
#include <math.h>
#include <stdlib.h>
#include <string.h>

static void clear_grains(rs_master_echo *state) {
    memset(state->grains, 0, sizeof(state->grains));
    memset(state->native_grains.grain, 0, sizeof(state->native_grains.grain));
    state->native_grains.elapsed = 0;
    state->return_filled = 0;
    state->grain_elapsed = 0;
    state->grain_mix = 0;
}

void rs_master_echo_reset(rs_master_echo *state) {
    if (state->reset_loop)
        state->reset_loop(state->loop_context);
    state->head = state->filled = 0;
    clear_grains(state);
    state->grain_index = 0;
    state->grain_random[0] = 42;
    for (unsigned i = 1; i < RS_ECHO_RANDOM_WORDS; ++i) {
        uint32_t previous = state->grain_random[i - 1];
        state->grain_random[i] = 1812433253u * (previous ^ (previous >> 30)) + i;
    }
    memset(&state->native_grains, 0, sizeof(state->native_grains));
    memcpy(state->native_grains.random, state->grain_random, sizeof(state->grain_random));
    state->native_grains.random_low = -1; state->native_grains.random_high = 1;
    state->native_grains.rate = state->rate; state->native_grains.max_delay = 8 * state->rate;
    state->flux_remaining = 0;
    memset(state->scrub_smooth, 0, sizeof(state->scrub_smooth));
    rs_noisegen_reset(&state->drift[0], 17);
    rs_noisegen_reset(&state->drift[1], 18);
    state->initial = true;
    state->throw_hold = state->throw_release = 0;
    rs_echo_throw_v2_prepare(&state->native_throw,state->rate);
    state->native_throw_remaining=0;state->native_throw_gate=0;state->native_throw_return=0;
    state->throw_send = 1;
    state->throw_return = state->throw_duck = state->throw_mute = 0;
    state->throw_only = state->throwing = state->clear_held = false;
    memset(state->throw_window, 0, sizeof(state->throw_window));
    memset(state->cut, 0, sizeof(state->cut));
    memset(state->smooth_peak, 0, sizeof(state->smooth_peak));
    rs_noise_comp_reset(&state->duck);
    rs_master_compressor_prepare(&state->compressor, state->rate);
    rs_master_dynamics_v2_reset(&state->compressor_v2);
}

bool rs_master_echo_prepare(rs_master_echo *state, float rate) {
    if (!state || !isfinite(rate) || rate < 1000.0f || rate > 1536000.0f)
        return false;
    size_t capacity = (size_t)ceilf(8.02f * rate) + 2;
    if (state->native_grain_mode) {
        size_t rounded = 1;
        while (rounded < capacity) rounded *= 2;
        capacity = rounded;
    }
    size_t planes = state->native_grain_mode ? 3 : 2;
    float *line = realloc(state->line, planes * capacity * sizeof(float));
    if (!line)
        return false;
    memset(line, 0, planes * capacity * sizeof(float));
    state->line = line;
    state->capacity = capacity;
    state->rate = rate;
    rs_noise_comp_prepare(&state->duck, rate);
    if (!rs_master_dynamics_v2_prepare(&state->compressor_v2, rate))
        return false;
    rs_master_echo_reset(state);
    return true;
}

static float delayed(const rs_master_echo *state, unsigned channel, float delay) {
    const size_t whole = (size_t)delay;
    const float fraction = delay - (float)whole;
    const size_t index = (state->head + state->capacity - whole) % state->capacity;
    const float *line = state->line + channel * state->capacity;
    const float a = whole <= state->filled ? line[index] : 0;
    const float b = whole < state->filled ? line[index ? index - 1 : state->capacity - 1] : 0;
    return a + (b - a) * fraction;
}

static float grain_random(rs_master_echo *state) {
    const unsigned i = state->grain_index;
    const unsigned next = (i + 1) % RS_ECHO_RANDOM_WORDS;
    const unsigned other = (i + 397) % RS_ECHO_RANDOM_WORDS;
    uint32_t x = (state->grain_random[i] & 0x80000000u) | (state->grain_random[next] & 0x7fffffffu);
    x = state->grain_random[other] ^ (x >> 1) ^ ((0u - (x & 1u)) & 0x9908b0dfu);
    state->grain_random[i] = x;
    state->grain_index = next;
    x ^= x >> 11;
    x ^= (x << 7) & 0x9d2c5680u;
    x ^= (x << 15) & 0xefc60000u;
    x ^= x >> 18;
    return (float)x * 0x1p-32f;
}

static void read_grains(rs_master_echo *state, const rs_master_echo_params *params,
                        float playback, unsigned voices, float interval, const float delay[2],
                        float cloud[2]) {
    if (state->native_grain_mode) {
        const float seconds = fmaxf(state->delay[0], state->delay[1]) / state->rate;
        float knob = rs_relation_from_to(seconds, 0, .129f, .09f, .5f, .5f);
        rs_echo_scheduler_v2 *bank = &state->native_grains;
        bank->voices = voices; bank->interval = interval;
        bank->spread_fraction = ((1048576.0f / 48000) * (.001f + .099f * knob)) / 8;
        bank->invert_probability = params->invert ? .3f : 0;
        uint32_t unwritten = (uint32_t)(state->capacity - state->filled);
        rs_echo_ring_v2 l = {state->line, (uint32_t)(state->capacity - 1), (uint32_t)state->head, unwritten};
        rs_echo_ring_v2 r = {state->line + state->capacity, (uint32_t)(state->capacity - 1), (uint32_t)state->head, unwritten};
        rs_echo_scheduler_v2_tick(bank, &l, &r, cloud, cloud + 1, delay[0], delay[1], playback);
        return;
    }
    const float max_delay = 8 * state->rate;
    for (unsigned i = 0; i < voices; ++i) {
        rs_echo_grain *grain = &state->grains[i];
        if (grain->phase_step == 0) {
            if (state->grain_elapsed <= interval)
                continue;
            const float seconds = fmaxf(state->delay[0], state->delay[1]) / state->rate;
            const float spread_knob = rs_relation_from_to(seconds, 0, .129f, .09f, .5f, .5f);
            const float span = (1048576.0f / 48000) * state->rate * (.001f + .099f * spread_knob) * .5f;
            const float offset = (2 * grain_random(state) - 1) * span;
            if (delay[0] + offset < 1 || delay[1] + offset < 1 ||
                delay[0] + offset >= max_delay || delay[1] + offset >= max_delay)
                continue;
            *grain = (rs_echo_grain){
                .offset = offset, .phase_step = 1 / fmaxf(span, 2 * interval * state->rate / max_delay),
                .pan = 2 * grain_random(state) - 1,
            };
            grain->invert = grain_random(state) < (params->invert ? .3f : 0);
            state->grain_elapsed = 0;
        }
        const float step = 1 - (grain->invert ? 1 / playback : playback);
        const float shift = grain->offset + step * (grain->phase / grain->phase_step);
        if (delay[0] + shift < 1 || delay[1] + shift < 1 ||
            delay[0] + shift > max_delay || delay[1] + shift > max_delay) {
            grain->phase_step = 0;
            continue;
        }
        const float p = grain->phase * (1 - grain->phase);
        const float envelope = p * (3.14158392f + p * (3.14189196f + p * (1.11212301f + .219850868f * p)));
        float sample[2];
        for (unsigned c = 0; c < 2; ++c) {
            const float offset = delay[c] + shift;
            const float edge = fminf(1, fminf(offset, max_delay - offset) / 128);
            sample[c] = delayed(state, c, offset) * edge;
        }
        const float pan_l = fmaxf(0, -grain->pan);
        const float pan_r = fmaxf(0, grain->pan);
        cloud[0] += envelope * (sample[0] * (1 - pan_r) + sample[1] * pan_l);
        cloud[1] += envelope * (sample[1] * (1 - pan_l) + sample[0] * pan_r);
        grain->phase += grain->phase_step;
        if (grain->phase >= 1)
            grain->phase_step = 0;
    }
}

static void update_scrub(rs_master_echo *state, const rs_master_echo_params *params) {
    const float gain = params->flux_scale * .081964284181595f;
    for (unsigned c = 0; c < 2; ++c) {
        rs_noisegen_set_params(&state->drift[c], gain, .28571429848671f, .875f,
                               .89732140302658f, true, state->rate / 64);
        const float noise = 16 * rs_noisegen_get_value(&state->drift[c]);
        state->scrub_target[c] = .25f * state->rate *
            rs_relation_modulate(4 * params->scrub, noise, .85000002384186f);
    }
    state->flux_remaining = 64;
}

static float slew(float current, float target, float seconds, float rate) {
    const float step = 1 / (seconds * rate);
    const float delta = target - current;
    return fabsf(delta) <= step ? target : current + copysignf(step, delta);
}

static void begin_throw(rs_master_echo *state, const rs_master_echo_params *params,
                        rs_dist_v2_tube *loop_distort) {
    const float round_trip = fmaxf(state->delay[0], state->delay[1]) / state->rate;
    if (params->throw_gate && !state->throwing) {
        const bool idle = state->throw_hold <= 0 && state->throw_release <= 0;
        if (idle) {
            state->throw_only = params->amount == 0;
            state->throw_mute = fmaxf(0, round_trip - .015f);
            if (state->native_grain_mode) for (unsigned c=0;c<2;++c) {
                unsigned *w=state->throw_window[c];
                w[0]=(unsigned)(state->delay[c]+1);w[1]=0;
                w[2]=(unsigned)(.015f*state->rate);w[3]=(unsigned)(.020f*state->rate);
                for(unsigned j=2;j<4;++j){if(w[j]>w[0]/3)w[j]=w[0]/3;if(!w[j])w[j]=1;}
            }
            if (state->throw_only) {
                state->throw_send = 0;
                if (state->reset_loop)
                    state->reset_loop(state->loop_context);
                state->filled = 0;
                clear_grains(state);
                memset(state->cut, 0, sizeof(state->cut));
                memset(state->smooth_peak, 0, sizeof(state->smooth_peak));
                rs_noise_comp_reset(&state->duck);
                rs_master_compressor_prepare(&state->compressor, state->rate);
                rs_dist_v2_tube_reset(loop_distort);
            }
        }
        state->throw_hold = state->native_grain_mode ? .08f : 6;
        state->throw_release = 0;
    }
    if (!params->throw_gate && state->throwing && state->throw_hold <= 0)
        state->throw_release = fmaxf(.3f, fminf(16, (state->native_grain_mode ? 6.0f : 1.6f) * round_trip));
    state->throwing = params->throw_gate;
}

void rs_master_echo_native_return(rs_master_echo *state, float width, float *left, float *right) {
    if (!state || !left || !right || !state->native_grain_mode ||
        !state->line || !state->capacity || state->rate <= 0.0f || !isfinite(width)) {
        return;
    }
    const float rate = state->rate;
    (*left) *= state->native_throw.ret;
    (*right) *= state->native_throw.ret;
    const float coefficient = expf((-6.2831854820251465f) * (10.0f / rate));
    float w = state->native_width * coefficient + (1.0f - coefficient) * width + 1e-4f;
    w = w - 1e-4f;
    if (fabsf(w - width) < 1e-5f) {
        w = width;
    }
    state->native_width = w;
    float *haas = state->line + 2 * state->capacity;
    const size_t h = (state->head + state->capacity - 1) % state->capacity;
    haas[h] = (*left);
    float delay = fmaxf(0.0f, ((w - 1.0f) * 10.0f) * 2.0f) * rate / 1000.0f;
    const float max_delay = (float)(state->capacity - 1);
    if (delay > max_delay) {
        delay = max_delay;
    }
    const size_t whole = (size_t)delay;
    const size_t index = (h + state->capacity - whole) % state->capacity;
    if (state->return_filled < state->capacity) {
        ++state->return_filled;
    }
    const float a = whole < state->return_filled ? haas[index] : 0.0f;
    const float b = whole + 1 < state->return_filled ? haas[index ? index - 1 : state->capacity - 1] : 0.0f;
    (*left) = a + (b - a) * (delay - (float)whole);
    if (w < 1.0f) {
        const float mid = ((*left) + (*right)) * 0.5f;
        const float side = w * ((*left) - (*right)) * 0.5f;
        (*left) = mid + side;
        (*right) = mid - side;
    }
}

void rs_master_echo_process(rs_master_echo *state, const rs_master_echo_params *params,
                            rs_dist_v2_tube *loop_distort, rs_master_compressor_targets compress,
                            double tempo, float *left, float *right, size_t count) {
    if (!state || !params || !left || !right || !count ||
        !state->line || !state->capacity || state->rate <= 0.0f)
        return;
    if (!params->enabled) {
        if (!state->initial) {
            rs_master_echo_reset(state);
            rs_dist_v2_tube_reset(loop_distort);
        }
        return;
    }
    const float rate = state->rate;
    const float beat_seconds = (float)(60 / (tempo > 0 ? tempo : 120));
    const float scale_l = params->sync ? beat_seconds : 1;
    const float scale_r = (params->link ? params->sync : params->sync_r) ? beat_seconds : 1;
    const float compensation = (float)(rs_dist_v2_tube_latency(loop_distort)+state->extra_loop_latency);
    const float left_time = params->time_l;
    const float right_time = params->link ? left_time : params->time_r;
    const float target[] = {
        fminf(8 * rate, fmaxf(1, left_time * scale_l * rate - compensation)),
        fminf(8 * rate, fmaxf(1, right_time * scale_r * rate - compensation)),
    };
    if (state->initial) {
        memcpy(state->delay, target, sizeof(target));
        rs_echo_delay_v2_prepare(&state->native_delay[0],rate,left_time*scale_l,compensation);
        rs_echo_delay_v2_prepare(&state->native_delay[1],rate,right_time*scale_r,compensation);
        for (unsigned c = 0; c < 2; ++c)
            state->scrub_smooth[c][0] = state->scrub_smooth[c][1] = params->scrub * rate;
        state->native_width=params->width;
        state->initial = false;
    }
    const float delay_feed = 1 - expf(-1 / (.02f * rate));
    const float low_feed = 1 - expf(-6.2831855f * fminf(.49f, fmaxf(0.0f, params->low / rate)));
    const float high_feed = 1 - expf(-6.2831855f * fminf(.49f, fmaxf(0.0f, params->high / rate)));
    const float attack = 1 - expf(-1 / (.02f * rate));
    const float release = 1 - expf(-1 / (.08f * rate));
    const float dry_gain = !params->solo && params->amount < 1 ?
        powf(10, retro_scale_fit3(1 - params->amount, -120, 0, -3) * .05f) : 0;
    const float wet_gain = params->amount > 0 ?
        powf(10, retro_scale_fit3(params->amount, -120, 0, -3) * .05f) : 0;
    if (params->clear_gate) {
        if (!state->clear_held) {
            rs_master_echo_reset(state);
            rs_dist_v2_tube_reset(loop_distort);
            state->clear_held = true;
        }
        for (size_t i = 0; i < count; ++i) {
            left[i] *= dry_gain;
            right[i] *= dry_gain;
        }
        return;
    }
    state->clear_held = false;
    if (!state->native_grain_mode) begin_throw(state, params, loop_distort);
    const double sample_seconds = 1.0 / rate;
    rs_noise_comp_params duck = rs_noise_comp_defaults();
    duck.enable = params->duck > 0;
    duck.threshold = params->duck;
    rs_noise_comp_set(&state->duck, &duck);
    const float ping = fabsf(params->ping);
    const float steer_left = fmaxf(0, -params->ping);
    const float steer_right = fmaxf(0, params->ping);
    const float playback = (params->reverse ? -1 : 1) * exp2f(params->pitch / 12);
    const float grains_clamped = isfinite(params->grains) ? fminf(1.0f, fmaxf(0.0f, params->grains)) : 0.0f;
    const unsigned voices = 1 + (unsigned)(9.0f * grains_clamped);
    const float interval = .01f + .02f * grains_clamped;
    const float cloud_level = rs_relation_from_to(grains_clamped, 0, 1, 0, 1, .7f);
    const float scrub_feed = 1 - expf(-62.831853f / rate);
    if (state->native_grain_mode)
        rs_master_dynamics_v2_set(&state->compressor_v2, state->compress_amount);
    for (size_t i = 0; i < count; ++i) {
        if (state->native_grain_mode) {
            /* Original cached postIn is 64 frames old and its head is the last
             * written sample: native taps subtract 65. Our inline loop uses
             * the next write head, so physical delay uses no such adjustment. */
            state->delay[0] = fmaxf(0.0f, rs_echo_delay_v2_tick(&state->native_delay[0], left_time * scale_l, compensation) * rate);
            state->delay[1] = fmaxf(0.0f, rs_echo_delay_v2_tick(&state->native_delay[1], right_time * scale_r, compensation) * rate);
        } else {
            state->delay[0] += (target[0] - state->delay[0]) * delay_feed;
            state->delay[1] += (target[1] - state->delay[1]) * delay_feed;
        }
        if (!state->flux_remaining)
            update_scrub(state, params);
        --state->flux_remaining;
        if (state->native_grain_mode && !state->native_throw_remaining) {
            rs_echo_throw_v2_control(&state->native_throw,
                fmaxf(0.0f, fmaxf(state->delay[0], state->delay[1])) / rate, params->throw_gate,
                &state->native_throw_gate, params->amount == 0, 2, 6, 1.6f, 1.5f);
            state->native_throw_remaining = 64;
            const float d = state->native_throw.duck;
            state->native_throw_return = state->native_throw.active ? fmaxf(.001f, (3 - (d + d)) * (d * d)) : 0;
            if (state->native_throw.entered) for (unsigned c = 0; c < 2; ++c) {
                unsigned *w = state->throw_window[c];
                float clamped_delay = fmaxf(0.0f, state->delay[c]);
                w[0] = (unsigned)(clamped_delay + 1.0f);
                w[1] = 0;
                w[2] = (unsigned)(.015f * rate);
                w[3] = (unsigned)(.020f * rate);
                for (unsigned j = 2; j < 4; ++j) {
                    if (w[j] > w[0] / 3) w[j] = w[0] / 3;
                    if (!w[j]) w[j] = 1;
                }
            }
            if(state->native_throw.rising){
                if(state->reset_loop)state->reset_loop(state->loop_context);
                state->filled=0;clear_grains(state);
                memset(state->cut,0,sizeof(state->cut));memset(state->smooth_peak,0,sizeof(state->smooth_peak));
                rs_noise_comp_reset(&state->duck);rs_master_compressor_prepare(&state->compressor,rate);
                rs_master_dynamics_v2_reset(&state->compressor_v2);
                rs_dist_v2_tube_reset(loop_distort);
            }
        }
        if(state->native_grain_mode)--state->native_throw_remaining;
        float tap[2];
        for (unsigned c = 0; c < 2; ++c) {
            float *smooth = state->scrub_smooth[c];
            smooth[0] += (state->scrub_target[c] - smooth[0]) * scrub_feed;
            smooth[1] += (smooth[0] - smooth[1]) * scrub_feed;
            tap[c] = fminf(8 * rate, fmaxf(1, state->delay[c] + smooth[1]));
        }
        float echo_l = delayed(state, 0, tap[0]);
        float echo_r = delayed(state, 1, tap[1]);
        state->grain_elapsed = fminf(1, state->grain_elapsed + (float)sample_seconds);
        state->grain_mix = slew(state->grain_mix, cloud_level, .02f, rate);
        if (state->grain_mix > 0) {
            float cloud[2] = {0, 0};
            read_grains(state, params, playback, voices, interval, tap, cloud);
            echo_l += state->grain_mix * (cloud[0] - echo_l);
            echo_r += state->grain_mix * (cloud[1] - echo_r);
        }
        if (state->native_grain_mode) {
            float *tap_out[2]={&echo_l,&echo_r};
            for(unsigned c=0;c<2;++c){unsigned *w=state->throw_window[c];
                if(w[1]<w[0]){float end=(float)(w[0]-w[1]-1)/(float)w[3];
                    float start=(float)(w[1]+1)/(float)w[2];++w[1];
                    float fade=fminf(1,fminf(end,start));
                    *tap_out[c]*=fade*(.25f-1)+1;
                }
            }
        }
        const float input_l = left[i], input_r = right[i];
        if (state->throw_hold > 0) {
            state->throw_hold -= sample_seconds;
            if (state->throw_hold <= 0 && !params->throw_gate) {
                const float round_trip = fmaxf(state->delay[0], state->delay[1]) / rate;
                state->throw_release = fmaxf(.3f, fminf(16, (state->native_grain_mode ? 6.0f : 1.6f) * round_trip));
            }
        }
        const bool active_throw = params->throw_gate || state->throw_hold > 0 || state->throw_release > 0;
        const bool held_send = params->throw_gate || state->throw_hold > 0;
        const bool throw_returning = state->throw_only && state->throw_return > 0;
        const float send_target = held_send ? 2 : active_throw || throw_returning ? 0 : 1;
        state->throw_send = slew(state->throw_send, send_target,
                                 send_target > state->throw_send ?
                                     (held_send || !state->native_grain_mode ? .002f : .15f) : .015f, rate);
        state->throw_duck = slew(state->throw_duck, active_throw && !state->throw_only && !state->native_grain_mode ? .75f : 0,
                                 active_throw ? .02f : .5f, rate);
        state->throw_return = slew(state->throw_return, active_throw && state->throw_only ? 1 : 0,
                                   active_throw ? (state->native_grain_mode ? .02f : .03f) : 1.5f, rate);
        state->throw_release = fmax(0, state->throw_release - sample_seconds);
        if(state->native_grain_mode){
            rs_echo_throw_v2_audio_tick(&state->native_throw);
            state->throw_send=state->native_throw.send;
        }
        const bool feedback_throw=state->native_grain_mode ?
            state->native_throw.stage!=0&&state->native_throw.mute<=0 : active_throw&&state->throw_mute<=0;
        const float feedback = feedback_throw ?
            fmaxf(.7f, params->feedback) : params->feedback;
        state->throw_mute = fmaxf(0, state->throw_mute - sample_seconds);
        float send[] = {
            (input_l * (1 - steer_right) + input_r * steer_left) * state->throw_send +
                feedback * (echo_l + (echo_r - echo_l) * ping) * (1 - state->throw_duck),
            (input_r * (1 - steer_left) + input_l * steer_right) * state->throw_send +
                feedback * (echo_r + (echo_l - echo_r) * ping) * (1 - state->throw_duck),
        };
        if (state->native_grain_mode) {
            rs_master_dynamics_v2_process1(&state->compressor_v2, send, send + 1);
        } else {
            rs_master_compressor_process(&state->compressor, compress, send, send + 1, 1);
        }
        if (!state->replace_loop) rs_dist_v2_tube_process(loop_distort, send, send + 1, 1);
        if (state->process_loop)
            state->process_loop(state->loop_context, send, send + 1);
        for (unsigned c = 0; c < 2; ++c) {
            float x = send[c];
            if (params->low > 20) {
                state->cut[c][0] += (x - state->cut[c][0]) * low_feed;
                x -= state->cut[c][0];
            }
            if (params->high < 20000) {
                state->cut[c][1] += (x - state->cut[c][1]) * high_feed;
                x = state->cut[c][1];
            }
            if (params->smooth > 0) {
                const float amplitude = fabsf(x);
                const float d = amplitude - state->smooth_peak[c];
                state->smooth_peak[c] += d * (d > 0 ? attack : release);
                const float softened = fminf(1, state->smooth_peak[c] / fmaxf(amplitude, 1e-9f));
                x *= 1 + params->smooth * (softened - 1);
            }
            state->line[c * state->capacity + state->head] = fminf(8, fmaxf(-8, x));
        }
        state->head = (state->head + 1) % state->capacity;
        if (state->filled < state->capacity)
            ++state->filled;
        if (state->native_grain_mode) {
            if(state->process_return)state->process_return(state->return_context,&echo_l,&echo_r);
            rs_master_echo_native_return(state,params->width,&echo_l,&echo_r);
        } else if (params->width < 1) {
            const float mid = (echo_l + echo_r) * .5f;
            echo_l = mid + (echo_l - mid) * params->width;
            echo_r = mid + (echo_r - mid) * params->width;
        } else if (params->width > 1) {
            const float offset = .01f * rate * (params->width - 1);
            const float wide = delayed(state, 1, tap[1] + offset + 1);
            if (state->grain_mix == 0)
                echo_r = wide;
            else
                echo_r += (1 - state->grain_mix) * (wide - delayed(state, 1, tap[1] + 1));
        }
        if (!state->native_grain_mode && state->process_return)
            state->process_return(state->return_context, &echo_l, &echo_r);
        rs_noise_comp_process(&state->duck, &echo_l, &echo_r, &input_l, &input_r, 1);
        const float level = state->native_grain_mode ?
            (wet_gain+.5011872f*state->native_throw_return) :
            wet_gain * (active_throw && !state->throw_only ? 1.6f : 1) + .5011872f * state->throw_return;
        left[i] = input_l * dry_gain + echo_l * level;
        right[i] = input_r * dry_gain + echo_r * level;
    }
}
