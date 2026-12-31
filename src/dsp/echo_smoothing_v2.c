#include "echo_smoothing_v2.h"
#include <math.h>

static float adapt_coeff(float base_coeff, float mod_coeff, float delta,
                         const float controls[15]) {
    if (base_coeff != mod_coeff && controls[9] > 0.0f) {
        float weight = fabsf(delta) / (controls[9] * controls[8] + 1e-12f);
        if (weight > 1.0f) {
            weight = 1.0f;
        }
        if (weight < 0.0f) {
            weight = 0.0f;
        }
        return (base_coeff - mod_coeff) * weight + mod_coeff;
    }
    return base_coeff;
}

float rs_echo_smoothing_v2_tick(float input, float state[22], const float controls[15]) {
    float prior = state[1];
    float delta = input - prior;
    float smoothed = 0.0f;

    if (controls[10] < 1.0f) {
        float coeff = input <= prior
            ? adapt_coeff(controls[2], controls[3], delta, controls)
            : adapt_coeff(controls[0], controls[1], delta, controls);
        smoothed = (1.0f - controls[10]) * ((prior - input) * coeff + input);
    }

    if (controls[10] > 0.0f) {
        float hold_coeff = adapt_coeff(controls[6], controls[7], delta, controls);
        float peak = (state[5] - input) * hold_coeff + input;
        float bounded = peak <= input ? input : peak;
        float release_coeff = adapt_coeff(controls[4], controls[5], delta, controls);
        smoothed = smoothed + controls[10] * ((prior - bounded) * release_coeff + bounded);
        state[5] = peak;
    }

    float result = smoothed;
    if (controls[13] != 0.0f) {
        float overshoot = controls[13] * ((state[21] - (smoothed - prior)) * controls[14] +
                                          (smoothed - prior));
        if (overshoot > controls[12]) {
            overshoot = controls[12];
        }
        if (overshoot < controls[11]) {
            overshoot = controls[11];
        }
        result = overshoot + smoothed;
        state[21] = overshoot;
    }

    state[1] = smoothed;
    return result;
}
