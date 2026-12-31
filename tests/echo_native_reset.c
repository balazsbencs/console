#include "master_echo.h"
#include <assert.h>
#include <stdlib.h>
#include <string.h>

int main(void) {
    rs_master_echo s = {.native_grain_mode = true};
    rs_dist_v2_tube *tube = rs_dist_v2_tube_create();
    assert(tube);
    assert(rs_master_echo_prepare(&s, 48000));
    rs_dist_v2_tube_prepare(tube, 48000);
    rs_master_echo_params p={.enabled=true,.throw_gate=true,
        .time_l=.2f,.time_r=.3f,.width=1,.low=20,.high=20000};
    float l=0,r=0;
    float zeros_l[64]={0},zeros_r[64]={0};
    rs_master_echo_process(&s,&p,tube,rs_master_compressor_map(0),120,zeros_l,zeros_r,64);
    /* Throw-only clears a previously active cloud, preserving RNG continuity. */
    for (size_t i=0;i<2*s.capacity;++i) s.line[i]=.25f;
    s.native_grains.grain[0].active=1;
    s.native_grains.elapsed=.3f;
    s.native_grains.random[12]=123456;
    rs_master_echo_process(&s,&p,tube,rs_master_compressor_map(0),120,&l,&r,1);
    assert(l==0 && r==0);
    assert(s.filled==1 && s.return_filled==1);
    assert(s.line[100]==.25f);
    assert(!s.native_grains.grain[0].active);
    assert(s.native_grains.elapsed==0);
    assert(s.native_grains.random[12]==123456);
    s.native_grains.grain[3].active=1;
    s.line[100]=1;
    p.clear_gate=true;
    rs_master_echo_process(&s,&p,tube,rs_master_compressor_map(0),120,&l,&r,1);
    assert(s.line[100]==1 && !s.native_grains.grain[3].active);
    assert(s.filled==0 && s.return_filled==0);
    p.clear_gate=p.throw_gate=false;
    p.amount=p.grains=1;
    p.width=2;
    for (unsigned i=0;i<256;++i) {
        rs_master_echo_process(&s,&p,tube,rs_master_compressor_map(0),120,zeros_l,zeros_r,64);
        for (unsigned j=0;j<64;++j)
            assert(zeros_l[j]==0 && zeros_r[j]==0);
    }
    rs_dist_v2_tube_destroy(tube);
    free(s.line);
    return 0;
}
