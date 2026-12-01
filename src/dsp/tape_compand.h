#ifndef RS_TAPE_COMPAND_H
#define RS_TAPE_COMPAND_H

#include <stdbool.h>
#include <stddef.h>

typedef struct {
    float threshold_db, floor_db, slope;
    float attack, release, envelope;
} rs_tape_compand_gain;

typedef struct {
    rs_tape_compand_gain compressor[2], expander[2];
} rs_tape_compand;

bool rs_tape_compand_reset(rs_tape_compand *state, float rate, float amount, float tilt);
bool rs_tape_compand_set(rs_tape_compand *state, float amount, float tilt);
float rs_tape_compand_process(rs_tape_compand_gain *state, float detector);
void rs_tape_compress(rs_tape_compand *state, float drive, float *low[2], float *high[2], size_t frames);
void rs_tape_expand(rs_tape_compand *state, float drive, float *low[2], float *high[2], size_t frames);

#endif
