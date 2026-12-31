#include "master_echo.h"
#include <stdlib.h>
void *make(float fs,float width,float ret,float target,float step){rs_master_echo *s=calloc(1,sizeof(*s));s->native_grain_mode=true;if(!rs_master_echo_prepare(s,fs))abort();s->native_width=width;s->native_throw.ret=ret;s->native_throw.ret_target=target;s->native_throw.ret_step=step;s->head=2;return s;}
void run(void *context,float width,float *l,float *r){rs_master_echo *s=context;for(unsigned i=0;i<64;++i){rs_echo_throw_v2_audio_tick(&s->native_throw);rs_master_echo_native_return(s,width,l+i,r+i);s->head=(s->head+1)%s->capacity;}}
void destroy(void *context){rs_master_echo *s=context;free(s->line);free(s);}
