#include "engine_prepare.h"
#include <assert.h>
#include <math.h>
#include <string.h>
int main(void) {
    rs_engine_prepared state = {.rate=48000,.inputs=2,.outputs=2,.free_running=1};
    rs_engine_prepared before = state; float effective;
    assert(rs_engine_prepare_needed(&state,48000,2,2,0,&effective)==0 && effective==48000);
    assert(rs_engine_prepare_needed(&state,44100,2,2,0,0)==1);
    assert(rs_engine_prepare_needed(&state,48000,1,2,0,0)==1);
    assert(rs_engine_prepare_needed(&state,48000,2,1,0,0)==1);
    assert(rs_engine_prepare_needed(&state,48000,2,2,1,0)==1);
    assert(rs_engine_prepare_needed(&state,0,2,2,0,&effective)==0 && effective==48000);
    assert(rs_engine_prepare_needed(&state,NAN,2,2,0,0)==-1);
    assert(!memcmp(&state,&before,sizeof(state)));
    state=(rs_engine_prepared){0};
    assert(rs_engine_prepare_needed(&state,0,2,2,0,&effective)==1 && effective==44100);
    assert(rs_engine_prepare_needed(0,48000,2,2,0,0)==-1);return 0;
}
