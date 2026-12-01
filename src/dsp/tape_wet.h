#ifndef RS_TAPE_WET_H
#define RS_TAPE_WET_H

#include "tape_compand.h"
#include "tape_crossover.h"
#include "tape_head.h"
#include "tape_play.h"

typedef struct {
    float drive, width, saturation;
    float compand_amount, comp_exp_mix, tilt;
    float bump_frequency, bump_db;
} rs_tape_wet_controls;

typedef struct {
    rs_tape_play play[2];
    rs_tape_head head;
    rs_tape_compand compand;
    rs_tape_crossover crossover;
    rs_tape_phase_history bands;
    float rate, drive, low_gain, high_gain, dc_feedback, dc_feed;
    float dc_input[2], dc_output[2];
} rs_tape_wet;

bool rs_tape_wet_reset(rs_tape_wet *state, float rate, float cutoff, const rs_tape_wet_controls *controls);
bool rs_tape_wet_set(rs_tape_wet *state, const rs_tape_wet_controls *controls);
void rs_tape_wet_process(rs_tape_wet *state, float *left, float *right, size_t frames);

#endif
