#ifndef RS_NOISE_FLUX_V2_H
#define RS_NOISE_FLUX_V2_H
#include "noisegen.h"
typedef struct { rs_noisegen generator[2]; float output[2]; } rs_noise_flux_v2;
typedef struct { float magnitude, amount, flux, tone; int enabled; } rs_noise_flux_v2_controls;
typedef struct { float gain[2], smooth[2]; } rs_noise_flux_v2_settings;
typedef struct { float level, tone; } rs_noise_flux_v2_targets;
int rs_noise_flux_v2_reset(rs_noise_flux_v2 *s, int32_t seed_offset);
int rs_noise_flux_v2_configure(const rs_noise_flux_v2_controls *p, rs_noise_flux_v2_settings *out);
int rs_noise_flux_v2_tick(rs_noise_flux_v2 *s, float rate, const rs_noise_flux_v2_settings *settings);
int rs_noise_flux_v2_apply(const rs_noise_flux_v2 *s, const rs_noise_flux_v2_controls *p,
    rs_noise_flux_v2_targets *out);
#endif
