#include "master_echo.h"
#include <assert.h>
#include <math.h>
#include <stdlib.h>
#include <string.h>
static void render(float *out,int split,float amount){
 rs_master_echo s={.native_grain_mode=true};rs_dist_v2_tube *tube=rs_dist_v2_tube_create();assert(tube);
 assert(rs_master_echo_prepare(&s,48000));assert(rs_dist_v2_tube_prepare(tube,48000));
 rs_master_echo_params p={.enabled=true,.amount=amount,.time_l=.017f,.time_r=.027f,.width=1,
  .low=20,.high=20000,.feedback=.4f,.grains=.5f,.pitch=7,.invert=true};
 unsigned at=0;float l[64],r[64];
 while(at<480000){unsigned n=split?1+at%61:64;if(n>480000-at)n=480000-at;
  /* Gate boundaries are render boundaries in both partition modes. */
  unsigned edge=at<640?640:at<4096?4096:480000;if(n>edge-at)n=edge-at;
  p.throw_gate=at>=640&&at<4096;
  for(unsigned i=0;i<n;++i){l[i]=.01f*sinf((float)(at+i)*.037f);r[i]=.02f*cosf((float)(at+i)*.043f);}
  rs_master_echo_process(&s,&p,tube,rs_master_compressor_map(0),120,l,r,n);
  for(unsigned i=0;i<n;++i){assert(isfinite(l[i])&&isfinite(r[i]));out[2*(at+i)]=l[i];out[2*(at+i)+1]=r[i];}at+=n;
 }
 free(s.line);rs_dist_v2_tube_destroy(tube);
}
int main(void){float *a=malloc(960000*sizeof(float)),*b=malloc(960000*sizeof(float));assert(a&&b);for(unsigned mode=0;mode<3;++mode){float amount=mode==0?0:mode==1?.6f:1;render(a,0,amount);render(b,1,amount);assert(!memcmp(a,b,960000*sizeof(float)));}free(a);free(b);return 0;}
