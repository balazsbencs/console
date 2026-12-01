#include "tape_crossover.h"

#include <math.h>

/* The two complementary second-order filters share a denominator. */
bool rs_tape_crossover_prepare(rs_tape_crossover *crossover, float rate, float cutoff) {
    if (!crossover || !(rate >= 1000 && rate <= 1536000) || !(cutoff >= 20 && cutoff <= 20000))
        return false;
    float radians = fminf(cutoff, rate / 2.01f) * 3.1415927f;
    double analog = radians;
    double warped = analog / tan((double)(radians / rate));
    double cross = (warped + warped) * analog;
    double analog_squared = analog * analog;
    double warped_squared = warped * warped;
    double inverse = 1 / ((analog_squared + warped_squared) + cross);
    *crossover = (rs_tape_crossover){
        .low = {(float)(analog_squared * inverse), (float)((analog_squared + analog_squared) * inverse)},
        .high = {(float)(warped_squared * inverse), (float)((-2 * warped_squared) * inverse)},
        .feedback = {(float)(((analog_squared + analog_squared) - 2 * warped_squared) * inverse),
                     (float)(((warped_squared - cross) + analog_squared) * inverse)},
    };
    return true;
}

static float filter_band(const float coefficients[2], const float feedback[2], float history[2],
                         float input_sum, float previous_input) {
    float output = coefficients[0] * input_sum + coefficients[1] * previous_input;
    output -= feedback[0] * history[0];
    output -= feedback[1] * history[1];
    volatile float biased = output + .0001f;
    output = biased - .0001f;
    history[1] = history[0];
    history[0] = output;
    return output;
}

void rs_tape_crossover_split(const rs_tape_crossover *crossover, rs_tape_split_history *history,
                             float sample, float *low, float *high) {
    float input_sum = history->input[1] + sample;
    *low = filter_band(crossover->low, crossover->feedback, history->low, input_sum, history->input[0]);
    *high = -filter_band(crossover->high, crossover->feedback, history->high, input_sum, history->input[0]);
    history->input[1] = history->input[0];
    history->input[0] = sample;
}

void rs_tape_phase_process(const rs_tape_crossover *crossover, rs_tape_phase_history *history,
                           float *left, float *right, size_t frames) {
    float *channels[] = {left, right};
    for (unsigned c = 0; c < 2; ++c) {
        for (size_t i = 0; i < frames; ++i) {
            float low, high;
            rs_tape_crossover_split(crossover, &history->split[c], channels[c][i], &low, &high);
            rs_tape_crossover_split(crossover, &history->merge[c], low + high, &low, &high);
            channels[c][i] = low + high;
        }
    }
}
