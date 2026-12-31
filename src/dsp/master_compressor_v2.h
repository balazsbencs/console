#ifndef RS_MASTER_COMPRESSOR_V2_H
#define RS_MASTER_COMPRESSOR_V2_H

/* Native envelope object offsets preserved for supplied-state comparison.
 * Prepared coefficients are separate from dynamic state. */
typedef struct {
    float value[24];
} rs_master_compressor_v2_envelope;

typedef struct {
    float coefficient[15];
} rs_master_compressor_v2_envelope_plan;

/* Rebuild attack/release coefficient pairs with native 90%-settling times and
 * octave modifiers. Remaining plan fields retain caller configuration. */
int rs_master_compressor_v2_envelope_prepare(
    rs_master_compressor_v2_envelope *envelope,
    rs_master_compressor_v2_envelope_plan *plan,
    float sample_rate,
    float attack_sec,
    float release_sec,
    float attack_mod,
    float release_mod);

float rs_master_compressor_v2_envelope_tick(
    rs_master_compressor_v2_envelope *envelope,
    const rs_master_compressor_v2_envelope_plan *plan,
    float input,
    int decreasing_attack);

typedef struct {
    rs_master_compressor_v2_envelope envelope[4];
    float reduction_db;
} rs_master_compressor_v2;

typedef struct {
    rs_master_compressor_v2_envelope_plan envelope[4];
    float threshold_db;
    float ratio;
    float knee_db;
    float shape;
    float linear_log_mix;
    float pre_post_mix;
} rs_master_compressor_v2_params;

/* Native feed-forward downward gain path, 64 samples, no upward gate/RMS or
 * feedback recursion. Detector and output makeup remain the caller's job. */
void rs_master_compressor_v2_gain64(
    rs_master_compressor_v2 *state,
    const rs_master_compressor_v2_params *params,
    float levels[64]);

typedef struct {
    float low[2];
    float previous[2];
    float high[2];
} rs_master_compressor_v2_detector;

typedef struct {
    float low_feed[2];
    float low_feedback[2];
    float high_feed[2];
    float high_feedback[2];
    float saturation;
} rs_master_compressor_v2_detector_plan;

float rs_master_compressor_v2_detect(
    rs_master_compressor_v2_detector *detector,
    const rs_master_compressor_v2_detector_plan *plan,
    float left,
    float right);

#endif
