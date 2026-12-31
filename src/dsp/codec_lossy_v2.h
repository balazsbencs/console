#ifndef RS_CODEC_LOSSY_V2_H
#define RS_CODEC_LOSSY_V2_H
#include <stddef.h>
#include <stdint.h>
typedef struct { int first,last;float center,floor_energy,tilt; } rs_codec_band_v2;
typedef struct { unsigned band;float weight; } rs_codec_mask_v2;
typedef struct { unsigned first,count; } rs_codec_mask_range_v2;
typedef struct {
 float rate,threshold_db,tilt_db,phase_random,phase_motion,low_hz,high_hz;
 int quantize_levels,bin_filter,difference;
 uint32_t rng;
} rs_codec_lossy_params_v2;
/* Prepare outside the audio callback. Capacities include all bands/mask links;
 * counts are returned on success. No allocation or binary data is required. */
int rs_codec_lossy_v2_tables(float rate,size_t fft_size,size_t kept_bins,
 rs_codec_band_v2 *bands,size_t band_capacity,size_t *band_count,
 rs_codec_mask_range_v2 *ranges,rs_codec_mask_v2 *masks,size_t mask_capacity,size_t *mask_count);
/* Packed native real spectrum: imaginary component is offset fft_size/2.
 * Bands/masks/phases are supplied prepared tables; creation is separate. */
int rs_codec_lossy_v2_process(float *spectrum,size_t fft_size,
 const rs_codec_band_v2 *bands,size_t band_count,const rs_codec_mask_range_v2 *ranges,
 const rs_codec_mask_v2 *masks,size_t mask_count,const float *phases,rs_codec_lossy_params_v2 *p);
#endif
