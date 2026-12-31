#ifndef RS_SPACE_IR_V2_H
#define RS_SPACE_IR_V2_H
#include <stddef.h>
typedef struct { float *pcm; size_t frames; } rs_space_ir_v2;
/* Decoded planar stereo input. Original loader assumes captures based at48k.
 * Preparation-only allocation. Initialize result to zero before first use;
 * caller frees result with clear. Failed preparation preserves prior result. */
int rs_space_ir_v2_prepare(rs_space_ir_v2 *out,const float *l,const float *r,size_t frames,
 float rate,float stretch,float fade_start,float fade_end);
void rs_space_ir_v2_clear(rs_space_ir_v2 *s);
#endif
