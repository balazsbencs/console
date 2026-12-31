#include "codec_stft_v2.h"
#include <assert.h>
#include <math.h>
#include <string.h>
int main(void) {
 enum { N=4096 };float a[N]={1},b[N]={1};
 rs_codec_stft_v2 *s=rs_codec_stft_v2_create(1024);assert(s);
 rs_codec_stft_v2_process(s,a,N);
 for(unsigned i=0;i<1024;++i)assert(fabsf(a[i])<1e-6f);
 assert(fabsf(a[1024]-.9992309808731079f)<2e-6f);
 rs_codec_stft_v2_reset(s);
 for(unsigned at=0;at<N;){unsigned n=at%173+1;if(n>N-at)n=N-at;rs_codec_stft_v2_process(s,b+at,n);at+=n;}
 assert(!memcmp(a,b,sizeof(a)));rs_codec_stft_v2_destroy(s);return 0;
}
