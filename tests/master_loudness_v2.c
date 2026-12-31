#include "master_loudness_v2.h"
#include <assert.h>
#include <math.h>
#include <string.h>
int main(void){
 rs_master_loudness_v2 a,b;
 assert(rs_master_loudness_v2_prepare(&a,48000,2,3,4));b=a;
 float l[1024],r[1024];for(unsigned i=0;i<1024;++i){l[i]=sinf(i*.07f)*.2f;r[i]=cosf(i*.11f)*.3f;}
 const float *channels[]={l,r};rs_master_loudness_v2_process(&a,channels,1024,1);
 for(unsigned at=0;at<1024;){unsigned n=at%43+1;if(n>1024-at)n=1024-at;const float *p[]={l+at,r+at};rs_master_loudness_v2_process(&b,p,n,1);at+=n;}
 assert(!memcmp(&a,&b,sizeof(a)));assert(isfinite(rs_master_loudness_v2_read(&a,0)));
 assert(rs_master_loudness_v2_read(&a,1)>=rs_master_loudness_v2_read(&a,0));
 rs_master_loudness_v2_drain(&a,1024);assert(isfinite(a.energy));
 rs_master_loudness_v2_reset(&a);assert(a.energy==1e-25f&&a.peak==0);
 return 0;
}
