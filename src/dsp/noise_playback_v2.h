#ifndef RS_NOISE_PLAYBACK_V2_H
#define RS_NOISE_PLAYBACK_V2_H
#include <stdint.h>
typedef struct {
    float start, target, current, step, max_step, min_step;
    int batches, count, position;
} rs_noise_level_v2;
int rs_noise_level_v2_prepare(rs_noise_level_v2 *s, float rate);
void rs_noise_level_v2_reset(rs_noise_level_v2 *s);
/* Native once-per-64-frame gain, supplied linear target [0,1]. */
float rs_noise_level_v2_tick(rs_noise_level_v2 *s, float target);
/* Original seeded start position, quantized to 64 supplier output frames. The seed
 * is supplied by the Store getter at construction, not a Flux seed. */
uint32_t rs_noise_seek_v2(int32_t constructor_seed, uint32_t scaled_frames);
#endif
