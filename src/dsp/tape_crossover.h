#ifndef RS_TAPE_CROSSOVER_H
#define RS_TAPE_CROSSOVER_H

#include <stdbool.h>
#include <stddef.h>

typedef struct {
    float low[2], high[2], feedback[2];
} rs_tape_crossover;

typedef struct {
    float input[2], low[2], high[2];
} rs_tape_split_history;

typedef struct {
    rs_tape_split_history split[2], merge[2];
} rs_tape_phase_history;

bool rs_tape_crossover_prepare(rs_tape_crossover *crossover, float rate, float cutoff);

/* The high band carries the polarity inversion used in Tape's split and sum. */
void rs_tape_crossover_split(const rs_tape_crossover *crossover, rs_tape_split_history *history,
                             float sample, float *low, float *high);
void rs_tape_phase_process(const rs_tape_crossover *crossover, rs_tape_phase_history *history,
                           float *left, float *right, size_t frames);

#endif
