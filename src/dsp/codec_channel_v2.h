#ifndef RS_CODEC_CHANNEL_V2_H
#define RS_CODEC_CHANNEL_V2_H
#include "codec_lossy_v2.h"
typedef struct rs_codec_channel_v2 rs_codec_channel_v2;
typedef struct {
 float envelope_smoothing,formant_factor,formant_exponent;
 int lossy_enable;
 int soft_filter;
 int freeze_enable;float freeze_probability,freeze_length;
 float soft_max_normalized; /* supplied native clamp, e.g. .49 */
 rs_codec_lossy_params_v2 lossy;
} rs_codec_channel_params_v2;
/* Physical channel core, fixed FFT/4 hop, latency FFT size. Allocate off audio
 * thread. Seed is supplied by caller; native outer seed identity is separate. */
rs_codec_channel_v2 *rs_codec_channel_v2_create(unsigned size,float rate,unsigned seed);
/* Original outer prepare uses this size rule and passes a fixed 512-bin cap. */
unsigned rs_codec_v2_fft_size(float rate);
rs_codec_channel_v2 *rs_codec_channel_v2_create_prepared(float rate,unsigned seed);
void rs_codec_channel_v2_destroy(rs_codec_channel_v2 *s);
int rs_codec_channel_v2_valid(const rs_codec_channel_v2 *s,const rs_codec_channel_params_v2 *p);
int rs_codec_channel_v2_set(rs_codec_channel_v2 *s,const rs_codec_channel_params_v2 *p);
void rs_codec_channel_v2_reset(rs_codec_channel_v2 *s);
/* After reset or creation, align the next hop to the original batch phase.
 * timestamp is the first 64-frame batch's sample timestamp. */
int rs_codec_channel_v2_prime(rs_codec_channel_v2 *s,unsigned phase,uint32_t timestamp);
void rs_codec_channel_v2_process(rs_codec_channel_v2 *s,float *audio,size_t frames);
unsigned rs_codec_channel_v2_rng(const rs_codec_channel_v2 *s,int freeze);
#endif
