#ifndef RETRO_DIGITAL_FLUX_H
#define RETRO_DIGITAL_FLUX_H
#include "noisegen.h"

/* Caller owns the 64-frame clock. Controls are finite normalized [0,1],
   sample_rate is positive. In v1 seeds are serialized relation indices;
   v2 can declare explicit seeds. The rack uses 8/9 and its Echo copy 108/109. */
typedef struct {
    rs_noisegen bits, rate;
    float bit_output, rate_output;
} rs_digital_flux;

void rs_digital_flux_reset(rs_digital_flux *s, int32_t bit_seed, int32_t rate_seed);
void rs_digital_flux_tick(rs_digital_flux *s, float sample_rate,
                          float magnitude, float flux, float amount);
/* v2 float-power NoiseGen parameters; callers supply the v2 declared seeds. */
void rs_digital_flux_tick_v2(rs_digital_flux *s, float sample_rate,
                             float magnitude, float flux, float amount);
void rs_digital_flux_targets(const rs_digital_flux *s, float magnitude,
                             float amount, float balance, float *bits, float *rate);
#endif
