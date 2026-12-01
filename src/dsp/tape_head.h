#ifndef RS_TAPE_HEAD_H
#define RS_TAPE_HEAD_H

#include <stdbool.h>
#include <stddef.h>

typedef struct {
    float b0, b1, b2, a1, a2;
} rs_tape_peak;

typedef struct {
    double input[2], output[2];
} rs_tape_peak_history;

typedef struct {
    rs_tape_peak peak[2];
    rs_tape_peak_history history[2][2];
} rs_tape_head;

bool rs_tape_head_set(rs_tape_head *head, float rate, float frequency, float gain_db);
void rs_tape_head_process(rs_tape_head *head, float *left, float *right, size_t frames);

#endif
