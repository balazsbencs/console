#ifndef RS_MASTER_MATCH_V2_H
#define RS_MASTER_MATCH_V2_H

#include <stdbool.h>

/* GUI/control-thread events; timestamps are GUI idle seconds, never audio
 * sample counters. Input differences are the handler's published/smoothed dB. */
typedef struct {
    double held;
    double readout;
    double output_db;
    double gone_time;
    double unlock_time;
    bool gated;
    bool has_measurement;
    bool has_output;
    bool has_gone;
    bool locked;
    bool reset_requested;
} rs_master_match_v2;

void rs_master_match_v2_init(rs_master_match_v2 *state);
void rs_master_match_v2_presence(rs_master_match_v2 *state, double peak, double now_sec);
void rs_master_match_v2_difference(rs_master_match_v2 *state, double difference_db, bool is_readout);
void rs_master_match_v2_output(rs_master_match_v2 *state, double unscaled_db, double magnitude);
void rs_master_match_v2_restart(rs_master_match_v2 *state, double now_sec);
void rs_master_match_v2_idle(rs_master_match_v2 *state, double now_sec);

bool rs_master_match_v2_apply(
    rs_master_match_v2 *state,
    double now_sec,
    double magnitude,
    double unscaled_db,
    double minimum_db,
    double maximum_db,
    double *result_db);

#endif
