#ifndef RS_FOCUS_STREAM_H
#define RS_FOCUS_STREAM_H
#include "wobble_focus.h"
#include <stddef.h>
typedef struct {retro_wobble_focus focus;unsigned remaining;unsigned char process[2][4];} rs_focus_stream;
int rs_focus_stream_prepare(rs_focus_stream *s,float rate);
int rs_focus_stream_set(rs_focus_stream *s,float low,float high);
void rs_focus_stream_process(rs_focus_stream *s,float *l,float *r,float *rl,float *rr,size_t frames);
#endif
