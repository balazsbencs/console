#ifndef RS_VARISPEED_H
#define RS_VARISPEED_H

#include <stdbool.h>
#include <stddef.h>

typedef struct {
    float *history;
    size_t capacity, head, available;
    float sample_rate, max_delay, delay, rate, target_rate, rate_step;
    float play_gain, mix, target_mix, fade, fade_step;
    double beat, tempo, tempo_inc, last_grid;
    unsigned remaining;
    bool initial, initial_mix, fading, playing;
} rs_varispeed;

bool rs_varispeed_prepare(rs_varispeed *state, float sample_rate);
void rs_varispeed_reset(rs_varispeed *state);
void rs_varispeed_process(rs_varispeed *state, unsigned octave, float magnitude, float mix,
                          double resync_beats, float *left, float *right, size_t count);

#endif
