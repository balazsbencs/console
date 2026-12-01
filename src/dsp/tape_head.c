#include "tape_head.h"

#include <math.h>

static rs_tape_peak make_peak(float normalized_frequency, float gain_db)
{
    const float angle = normalized_frequency > 0.49f ? 3.0787609f : normalized_frequency * 6.2831855f;
    const float alpha = sinf(angle) * 0.5f;
    const float middle = cosf(angle) * -2.0f;
    const float amplitude = expf(gain_db * 0.025f * 2.3025851f);
    const float numerator_alpha = alpha * amplitude;
    const float denominator_alpha = (1.0f / amplitude) * alpha;
    const float inverse_a0 = 1.0f / (1.0f + denominator_alpha);
    return (rs_tape_peak){
        (1.0f + numerator_alpha) * inverse_a0,
        middle * inverse_a0,
        (1.0f - numerator_alpha) * inverse_a0,
        middle * inverse_a0,
        (1.0f - denominator_alpha) * inverse_a0,
    };
}

bool rs_tape_head_set(rs_tape_head *head, float rate, float frequency, float gain_db)
{
    if (!(rate > 0.0f) || !(frequency > 0.0f) || !isfinite(rate) || !isfinite(frequency) ||
        !isfinite(gain_db)) {
        return false;
    }

    head->peak[0] = make_peak(frequency / rate, gain_db);
    head->peak[1] = make_peak((frequency + frequency) / rate, gain_db * -0.5f);
    return true;
}

static double process_peak(const rs_tape_peak *peak, rs_tape_peak_history *history, double input)
{
    const double feed = (double)peak->b0 * input + (double)peak->b1 * history->input[0];
    const double output = ((feed + (double)peak->b2 * history->input[1])
        - (double)peak->a1 * history->output[0]) - (double)peak->a2 * history->output[1];
    history->input[1] = history->input[0];
    history->input[0] = input;
    history->output[1] = history->output[0];
    history->output[0] = output;
    return output;
}

void rs_tape_head_process(rs_tape_head *head, float *left, float *right, size_t frames)
{
    float *const channels[] = {left, right};
    for (size_t i = 0; i < frames; ++i) {
        for (int channel = 0; channel < 2; ++channel) {
            double output = channels[channel][i];
            for (int stage = 0; stage < 2; ++stage) {
                output = process_peak(&head->peak[stage], &head->history[stage][channel], output);
            }
            channels[channel][i] = (float)output;
        }
    }
}
