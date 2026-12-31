#include "tape_play.h"

#include <math.h>

static bool valid_controls(const rs_tape_play_controls *controls) {
    return controls && isfinite(controls->drive) && controls->drive >= 1e-6 &&
        controls->width >= 0 && controls->width <= 1 &&
        controls->saturation >= 0 && controls->saturation <= 1;
}

/* Play-specific coefficient updates in the v2 solver dispatcher at 0x5ad0c0. */
static void update_coefficients(rs_tape_play *state) {
    const rs_tape_play_controls *controls = &state->current;
    double saturation_level = (1 - controls->saturation) * 1.5 + .5;
    double reversible = sqrt(1 - controls->width) - (double).01f;
    state->saturation_level = saturation_level;
    state->reversible = reversible;
    state->field_scale = (controls->drive * 6 + (double).01f) / saturation_level;
    state->pinning = (double).0016f / fmax(1 - reversible, (double).01f);
    state->output_gain = ((controls->width * (double).6f + 1) / saturation_level) / controls->drive;
}

bool rs_tape_play_reset(rs_tape_play *state, const rs_tape_play_controls *controls,
                        double derivative_alpha) {
    if (!state || !valid_controls(controls) || !(derivative_alpha >= 0 && derivative_alpha <= 1))
        return false;
    *state = (rs_tape_play){
        .current = *controls, .target = *controls, .derivative_alpha = derivative_alpha,
    };
    update_coefficients(state);
    return true;
}

bool rs_tape_play_set(rs_tape_play *state, const rs_tape_play_controls *controls) {
    if (!state || !valid_controls(controls))
        return false;
    state->target = *controls;
    return true;
}

double rs_tape_play_process(rs_tape_play *state, double sample) {
    rs_tape_play_controls *current = &state->current;
    const rs_tape_play_controls *target = &state->target;
    if (current->drive != target->drive || current->width != target->width ||
        current->saturation != target->saturation) {
        double drive = current->drive;
        double width = current->width;
        double saturation = current->saturation;
        current->drive += (target->drive - drive) * .001;
        current->width += (target->width - width) * .001;
        current->saturation += (target->saturation - saturation) * .001;
        if (current->drive != drive || current->width != width || current->saturation != saturation)
            update_coefficients(state);
    }

    /* Play sample at 0x5ae570. The signed rational curve sets the magnetic target. */
    double delta = sample - state->field;
    double derivative = (delta - state->derivative) * state->derivative_alpha + delta;
    state->field = sample;
    state->derivative = derivative;

    double scaled = sample * state->field_scale;
    double x = fabs(scaled);
    double numerator = x * (x * (x + (double)1.62f) + (double)3.2f);
    double denominator = x * ((x + (double)2.62f) * x + (double)5.368f) + (double)9.6f;
    double anhysteretic = copysign((numerator / denominator) * state->saturation_level, scaled);
    double change = anhysteretic - state->anhysteretic;
    state->anhysteretic = anhysteretic;

    double magnetization = state->magnetization;
    double error = ((double)-.6f * change + anhysteretic) - magnetization;
    if (derivative * error > 0) {
        double resistance = fmax((double).47875f - fabs(error) * state->pinning, (double).0001f);
        double speed = fabs(derivative);
        double move = (.5 * speed) * speed + speed * resistance;
        magnetization += (move / (resistance * resistance + move)) * error;
    }
    state->magnetization = change * state->reversible + magnetization;
    return state->magnetization * state->output_gain;
}
