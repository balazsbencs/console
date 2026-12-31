#ifndef RS_CODEC_STFT_V2_H
#define RS_CODEC_STFT_V2_H
#include <stddef.h>
typedef struct rs_codec_stft_v2 rs_codec_stft_v2;
/* Analysis/synthesis; optional processor receives native packed real spectrum.
 * DC real is at 0, Nyquist real at size/2, other positive-sign FFT imaginary bins at size/2+k. */
typedef void (*rs_codec_spectrum_v2_fn)(void *context,float *spectrum,unsigned size);
rs_codec_stft_v2 *rs_codec_stft_v2_create(unsigned size);
void rs_codec_stft_v2_destroy(rs_codec_stft_v2 *s);
void rs_codec_stft_v2_reset(rs_codec_stft_v2 *s);
/* Prime hop scheduling after reset. offset is measured in samples within one hop. */
int rs_codec_stft_v2_prime(rs_codec_stft_v2 *s,unsigned offset);
void rs_codec_stft_v2_set_processor(rs_codec_stft_v2 *s,rs_codec_spectrum_v2_fn process,void *context);
void rs_codec_stft_v2_process(rs_codec_stft_v2 *s, float *audio, size_t frames);
#endif
