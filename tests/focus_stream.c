#include "focus_stream.h"
#include <assert.h>
#include <math.h>
#include <string.h>
int main(void){
 rs_focus_stream s;retro_wobble_focus reference;
 assert(rs_focus_stream_prepare(&s,48000));assert(retro_wobble_focus_prepare(&reference,48000));
 assert(rs_focus_stream_set(&s,100,7000));assert(retro_wobble_focus_set(&reference,100,7000));
 for(unsigned k=0;k<256;++k){
  float a[2][64],b[2][64],ar[2][64],br[2][64];
  for(unsigned c=0;c<2;++c)for(unsigned i=0;i<64;++i)a[c][i]=b[c][i]=sinf((float)(k*64+i)*.071f+c);
  assert(retro_wobble_focus_process(&reference,b[0],b[1],br[0],br[1],1)>=0);
  for(unsigned i=0;i<64;){unsigned n=i%11+1;if(n>64-i)n=64-i;rs_focus_stream_process(&s,a[0]+i,a[1]+i,ar[0]+i,ar[1]+i,n);i+=n;}
  assert(!memcmp(a,b,sizeof(a)));assert(!memcmp(ar,br,sizeof(ar)));
 }
 return 0;
}
