#ifndef RS_CODEC_FLUX_V2_H
#define RS_CODEC_FLUX_V2_H
#include "noisegen.h"
typedef struct {rs_noisegen generator[2];float output[2];} rs_codec_flux_v2;
typedef struct {float magnitude,amount,flux,balance;int enabled,codec_mode,feedback_gate;} rs_codec_flux_controls_v2;
typedef struct {float threshold_raw,shift_raw,threshold_db,formant_factor,lossy_weight,formant_weight;} rs_codec_flux_targets_v2;
int rs_codec_flux_v2_reset(rs_codec_flux_v2 *s,int seed_offset);
/* Settled Lua relations and one native noisegen tick per64 audio samples. */
int rs_codec_flux_v2_tick(rs_codec_flux_v2 *s,float rate,const rs_codec_flux_controls_v2 *p,rs_codec_flux_targets_v2 *out);
#endif
