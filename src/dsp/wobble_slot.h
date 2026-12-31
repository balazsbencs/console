#ifndef RS_WOBBLE_SLOT_H
#define RS_WOBBLE_SLOT_H
#include "wobble.h"
#include "wobble_focus.h"
#include "wobble_flux_v2.h"

typedef struct {
    rs_wobble_flux_v2_controls controls;
    float mix, rate[2], low_hz, high_hz;
    unsigned shape[2];
    int waveform;
} rs_wobble_slot_params;

typedef struct {
    retro_wobble *dsp;
    retro_wobble_focus focus;
    rs_wobble_flux_v2 bank;
    rs_wobble_slot_params params;
    float sample_rate;
    int32_t seed_offset;
    unsigned remaining;
    int process_leaf[2][4];
} rs_wobble_slot;

rs_wobble_slot_params rs_wobble_slot_defaults(void);
rs_wobble_slot *rs_wobble_slot_create(void);
void rs_wobble_slot_destroy(rs_wobble_slot *slot);
int rs_wobble_slot_prepare(rs_wobble_slot *slot, float sample_rate, int32_t seed_offset);
void rs_wobble_slot_reset(rs_wobble_slot *slot);
/* One admitted model-sync tick before audio, with settled supplied controls.
 * Does not render audio or reset seeds; complete original constructor ordering
 * is outside this helper. Call only at an idle 64-frame slot boundary. */
int rs_wobble_slot_prime(rs_wobble_slot *slot, int drive_enabled);
/* Validated targets latch at the next internal 64-frame boundary. No clock
 * reset on ordinary parameter edits. Parent may set transport on slot->dsp. */
int rs_wobble_slot_set(rs_wobble_slot *slot, const rs_wobble_slot_params *params);
/* In-place active-context composition with no buffering latency. Focus and
 * Flux advance on their original 64-frame cadence even for single-sample
 * feedback calls. This adapter does not classify silence or reproduce the
 * original pull graph's wake/suspend behavior; active input is explicit. */
void rs_wobble_slot_process(rs_wobble_slot *slot, float *left, float *right, size_t frames);
/* Native 64-frame batch composition with explicit input activity (0 or 1).
 * Routes Focus activity into Wobble's native silence/wake path and returns
 * the resulting output activity (0 or 1, or -1 on invalid arguments). */
int rs_wobble_slot_process_batch64(rs_wobble_slot *slot, float left[64], float right[64], int input_active);
#endif
