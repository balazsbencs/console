#ifndef RS_TAPE_PLAY_H
#define RS_TAPE_PLAY_H

#include <stdbool.h>

typedef struct {
    double drive, width, saturation;
} rs_tape_play_controls;

typedef struct {
    rs_tape_play_controls current, target;
    double output_gain, saturation_level, field_scale, pinning, reversible;
    double derivative_alpha, field, derivative, magnetization, anhysteretic;
} rs_tape_play;

/* Drive is a linear gain. Width, saturation and derivative alpha are normalized. */
bool rs_tape_play_reset(rs_tape_play *state, const rs_tape_play_controls *controls,
                        double derivative_alpha);
bool rs_tape_play_set(rs_tape_play *state, const rs_tape_play_controls *controls);
double rs_tape_play_process(rs_tape_play *state, double sample);

#endif
