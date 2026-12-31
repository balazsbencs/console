#ifndef RS_CODEC_FORMANT_V2_H
#define RS_CODEC_FORMANT_V2_H
#include <stddef.h>
typedef struct rs_codec_formant_v2 rs_codec_formant_v2;
rs_codec_formant_v2 *rs_codec_formant_v2_create(unsigned size);
void rs_codec_formant_v2_destroy(rs_codec_formant_v2 *s);
/* Native physical targets: smoothing 0..1, frequency factor and exponent >0.
 * envelope can be NULL; otherwise it receives size/2 smoothed log magnitudes. */
int rs_codec_formant_v2_process(rs_codec_formant_v2 *s,float *spectrum,
 float smoothing,float frequency_factor,float exponent,float *envelope);
#endif
