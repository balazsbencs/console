#ifndef RETRO_WOBBLE_RATE_H
#define RETRO_WOBBLE_RATE_H
/* Array order: channel, layer (Wow, Flutter). Per-channel scales are retained
 * because the native oscillator objects each own their scale. */
typedef struct { float hz[2][2], increment[2][2], scale[2][2]; } retro_wobble_rate;
/* Updates scales without changing cached Hz/increments. Requires finite rate > 0. */
int retro_wobble_rate_prepare(retro_wobble_rate *s, float sample_rate);
/* Apply supplied settled physical rates to selected layers (bit 0 Wow, bit 1
 * Flutter). Unselected layers retain their caches. Atomic on invalid inputs. */
int retro_wobble_rate_apply(retro_wobble_rate *s, const float hz[2], unsigned layers);
/* Shipped Lua free-rate curves, distinct from constructor fallback metadata. */
int retro_wobble_rate_from_normalized(const float normalized[2], float hz[2]);
/* Isolated sync math. Position and rate numerator are supplied in the
 * original BarSync domain; this API does not infer a host transport mapping. */
typedef struct { double rate, cycle; float period; } retro_wobble_sync;
int retro_wobble_sync_calculate(unsigned layer, float note_period,
    double position, double rate_numerator, retro_wobble_sync *output);
#endif
