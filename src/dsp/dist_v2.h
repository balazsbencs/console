#ifndef RS_DIST_V2_H
#define RS_DIST_V2_H

#include <stdbool.h>
#include <stddef.h>

typedef enum {
    RS_DIST_V2_CRUNCH, RS_DIST_V2_HEAVY, RS_DIST_V2_ZAP,
    RS_DIST_V2_TUBE_PAIR, RS_DIST_V2_AIR_PRESSURE, RS_DIST_V2_IRON,
    RS_DIST_V2_TAPE, RS_DIST_V2_CLASSIC_PRE, RS_DIST_V2_PORTA,
    RS_DIST_V2_TYPE_COUNT
} rs_dist_v2_type;

typedef struct {
    float wet_input, dry_mix, makeup_db, dynamic_bias;
    bool wet_enabled;
} rs_dist_v2_targets;

/* Maps settled controls with Flux at zero. Amount already includes Magnitude. */
bool rs_dist_v2_map(rs_dist_v2_type type, float amount, float mix, float overload,
                    bool enabled, rs_dist_v2_targets *out);

typedef struct {
    float rate, low_feed, high_feed, history[2][4];
    bool low_open, high_open, cut;
} rs_dist_v2_focus;

bool rs_dist_v2_focus_prepare(rs_dist_v2_focus *state, float rate);
bool rs_dist_v2_focus_set(rs_dist_v2_focus *state, float low_hz, float high_hz, bool cut);
void rs_dist_v2_focus_reset(rs_dist_v2_focus *state);
/* In-place stereo band output. Optional, independent remainder buffers.
   The caller supplies wet-input gain before the split and adds the remainder
   only in Focus mode. */
void rs_dist_v2_focus_process(rs_dist_v2_focus *state, float *left, float *right,
                              float *remainder_left, float *remainder_right, size_t frames);

#endif
