#ifndef RS_NOISE_SUPPLIER_V2_H
#define RS_NOISE_SUPPLIER_V2_H
#include <stdint.h>
/* Absolute source reads return at most count frames; zero means unavailable/end.
 * Source/stack ownership and readiness are external to this numeric supplier. */
typedef unsigned (*rs_noise_supplier_v2_read)(const void *,uint32_t,unsigned,float *,float *);
typedef uint32_t (*rs_noise_supplier_v2_seek_source)(const void *,uint32_t);
typedef struct {
    float *pcm;
    uint32_t frames;
    float rate;
} rs_noise_pcm_v2;
typedef struct {
 double phase,step;
 uint32_t source_frames,scaled_frames,output_position,available;
 int unity,loop;
 float ring[2][128];
 rs_noise_supplier_v2_read read;
 const void *context;
} rs_noise_supplier_v2;
int rs_noise_supplier_v2_prepare(rs_noise_supplier_v2 *,double output_rate,
 float source_rate,double speed,uint32_t source_frames,int loop,
 rs_noise_supplier_v2_read read,const void *context);
/* Whole-source loop with two contiguous planes, as used by the shipped Noise
 * stacks. The caller retains the immutable PCM for the supplier's lifetime. */
int rs_noise_supplier_v2_prepare_looped(rs_noise_supplier_v2 *, double output_rate,
                                      const rs_noise_pcm_v2 *);
/* Original supplied-context 0x569410, including64-frame direct-read shortcut,
 * cached128-frame histories and short-read return/zero fill. count<=64. */
unsigned rs_noise_supplier_v2_process(rs_noise_supplier_v2 *,unsigned count,float *,float *);
/* Seeks in output-rate frames, primes interpolation from the accepted source
 * cursor, and preserves the supplier's independent loop output counter. */
int rs_noise_supplier_v2_seek(rs_noise_supplier_v2 *,uint32_t output_frame,
                             rs_noise_supplier_v2_seek_source);
#endif
