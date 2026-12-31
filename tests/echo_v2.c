#include "echo_grain_v2.h"
#include "echo_throw_v2.h"
#include <assert.h>
#include <math.h>
#include <string.h>
int main(void){
 float samples[4096];for(unsigned i=0;i<4096;++i)samples[i]=.25f;
 rs_echo_ring_v2 ring={samples,4095,1000,0};
 rs_echo_scheduler_v2 s={0};s.random[0]=42;
 for(unsigned i=1;i<624;++i)s.random[i]=1812433253u*(s.random[i-1]^(s.random[i-1]>>30))+i;
 s.random_low=-1;s.random_high=1;s.voices=10;s.spread_fraction=.1f;s.interval=.001f;
 s.invert_probability=.3f;s.rate=48000;s.max_delay=4095;
 int spawned=0;
 for(unsigned i=0;i<10000;++i){float l,r;rs_echo_scheduler_v2_tick(&s,&ring,&ring,&l,&r,1500,1700,-1.25f);
  assert(isfinite(l)&&isfinite(r));spawned|=s.grain[0].active;}
 assert(spawned);
 rs_echo_throw_v2 state={.rate=48000,.dt=64.0f/48000};
 rs_echo_throw_controls_v2 p={.base_send=1,.throw_send=2,.return_gain=.25f,.release_scale=1.6f,.hold_seconds=6,.throw_only=1,.duck_release=1.5f};
 rs_echo_throw_v2_tick(&state,&p,.25f,1);assert(state.stage==1&&state.entered&&state.rising);
 for(unsigned i=0;i<10000;++i)rs_echo_throw_v2_tick(&state,&p,.25f,0);
 assert(state.stage==0);return 0;
}
