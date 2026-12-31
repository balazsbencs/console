#ifndef RS_MASTER_LOUDNESS_V2_H
#define RS_MASTER_LOUDNESS_V2_H

#include <stddef.h>

typedef struct {
    float coefficient[2][7];
    float history[2][8][4];
    float rate;
    int channels;
    float integration_frames;
    float feedback;
    float energy;
    float peak;
} rs_master_loudness_v2;

int rs_master_loudness_v2_prepare(
    rs_master_loudness_v2 *state,
    float sample_rate,
    int channels,
    float integration_seconds,
    float shelf_db);

void rs_master_loudness_v2_reset(rs_master_loudness_v2 *state);

/* Native accumulation; energy is unnormalized, readout/publish belongs to caller. */
void rs_master_loudness_v2_process(
    rs_master_loudness_v2 *state,
    const float *const *channels,
    size_t frames,
    float gain);

void rs_master_loudness_v2_drain(rs_master_loudness_v2 *state, size_t frames);
float rs_master_loudness_v2_read(const rs_master_loudness_v2 *state, int read_peak);

/* Original meter-node numeric block (0x530440), exactly 64 frames.
 * activity is the graph buffer marker, not a measured amplitude. Silent input
 * above the meter floor is materialized to zero and marked active for draining.
 * seconds changes preserve histories and accumulated energy. Returns publication. */
float rs_master_loudness_v2_block(
    rs_master_loudness_v2 *state,
    float *const *channels,
    float *activity,
    float integration_seconds);

#endif
