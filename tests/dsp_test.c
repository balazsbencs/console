#include "bitcolor.h"
#include "classic.h"
#include "classic_chain.h"
#include "dist_v2.h"
#include <assert.h>
#include <math.h>
#include <stdio.h>
#include <string.h>

static void check_partition(retro_digital_params p) {
    retro_digital a = {0}, b = {0};
    assert(retro_digital_set(&a, &p) && retro_digital_set(&b, &p));
    assert(retro_digital_prepare(&a, 44100) && retro_digital_prepare(&b, 44100));
    enum { N = 8192 };
    float left[N], right[N], out[2][N], split[2][N];
    for (unsigned i = 0; i < N; ++i) {
        left[i] = (float)sin(i * 0.03); right[i] = (float)cos(i * 0.073);
    }
    retro_digital_process(&a, left, right, out[0], out[1], N);
    const unsigned lengths[] = {1, 7, 63, 64, 65, 127, 511};
    unsigned offset = 0, block = 0;
    while (offset < N) {
        unsigned size = lengths[block++ % 7]; if (size > N - offset) size = N - offset;
        retro_digital_process(&b, left + offset, right + offset, split[0] + offset, split[1] + offset, size);
        offset += size;
    }
    assert(memcmp(out, split, sizeof(out)) == 0);
    retro_digital_reset(&b);
    memcpy(split[0], left, sizeof(left)); memcpy(split[1], right, sizeof(right));
    retro_digital_process(&b, split[0], split[1], split[0], split[1], N);
    assert(memcmp(out, split, sizeof(out)) == 0);
    retro_digital_params before = b.params; p.bits = NAN;
    assert(!retro_digital_set(&b, &p) && memcmp(&b.params, &before, sizeof(before)) == 0);
    assert(!retro_digital_prepare(&b, INFINITY));
}

static void check_classic_contract(unsigned character,float rate,int crossed) {
    enum {N=4096};
    retro_classic *a=retro_classic_create(),*b=retro_classic_create();assert(a && b);
    retro_classic_params p=retro_classic_defaults();
    p.amount=73;p.character=(float)character;p.mix=64;p.dist_db=-3;p.pass_db=1;p.reference_db=-15;
    p.low_hz=crossed?9000:220;p.high_hz=crossed?700:6500;p.output_hz=4700;
    assert(retro_classic_set(a,&p) && retro_classic_set(b,&p));
    assert(retro_classic_prepare(a,rate) && retro_classic_prepare(b,rate));
    assert(!retro_classic_set(a,NULL) && !retro_classic_set(NULL,&p));
    const float invalid_rates[]={NAN,INFINITY,999,1536001};
    for(unsigned i=0;i<sizeof(invalid_rates)/sizeof(*invalid_rates);++i)
        assert(!retro_classic_prepare(a,invalid_rates[i]));
    float input[2][N],whole[2][N],split[2][N];
    for(unsigned i=0;i<N;++i) {
        input[0][i]=.6f*(float)sin(i*.071);input[1][i]=.4f*(float)cos(i*.093);
    }
    memcpy(whole,input,sizeof(whole));memcpy(split,input,sizeof(split));
    retro_classic_process(a,whole[0],whole[1],N);
    const unsigned lengths[]={1,7,63,64,65,127,511};
    unsigned offset=0,block=0;
    while(offset<N) {
        /* Reject every public parameter family with histories populated. */
        if(offset) for(unsigned field=0;field<9;++field) {
            retro_classic_params invalid=p;
            if(field==0)invalid.amount=NAN;
            else if(field==1)invalid.character=.5f;
            else if(field==2)invalid.low_hz=19;
            else if(field==3)invalid.high_hz=20001;
            else if(field==4)invalid.dist_db=101;
            else if(field==5)invalid.pass_db=-101;
            else if(field==6)invalid.mix=101;
            else if(field==7)invalid.output_hz=INFINITY;
            else invalid.reference_db=NAN;
            assert(!retro_classic_set(b,&invalid));
        }
        unsigned size=lengths[block++%7];if(size>N-offset)size=N-offset;
        retro_classic_process(b,split[0]+offset,split[1]+offset,size);offset+=size;
    }
    assert(memcmp(whole,split,sizeof(whole))==0);
    for(unsigned c=0;c<2;++c)for(unsigned i=0;i<N;++i)assert(isfinite(whole[c][i]));
    retro_classic_reset(b);memcpy(split,input,sizeof(split));
    retro_classic_process(b,split[0],split[1],N);
    assert(memcmp(whole,split,sizeof(whole))==0);
    p.mix=0;assert(retro_classic_set(b,&p));retro_classic_reset(b);memcpy(split,input,sizeof(split));
    retro_classic_process(b,split[0],split[1],N);
    assert(memcmp(input,split,sizeof(input))==0);
    retro_classic_destroy(a);retro_classic_destroy(b);
}

static void check_classic_chain_contract(unsigned character,float rate,int crossed) {
    enum {N=4096};
    retro_classic_chain *a=retro_classic_chain_create(),*b=retro_classic_chain_create();assert(a && b);
    retro_classic_chain_params p=retro_classic_chain_defaults();
    p.amount=.73f;p.character=(float)character;p.mix=.64f;p.magnitude=.68f;p.flux=.91f;p.seed=123;
    p.low_hz=crossed?9000:220;p.high_hz=crossed?700:6500;
    assert(retro_classic_chain_set(a,&p) && retro_classic_chain_set(b,&p));
    assert(retro_classic_chain_prepare(a,rate) && retro_classic_chain_prepare(b,rate));
    assert(!retro_classic_chain_set(a,NULL) && !retro_classic_chain_set(NULL,&p));
    const float invalid_rates[]={NAN,INFINITY,999,1536001};
    for(unsigned i=0;i<sizeof(invalid_rates)/sizeof(*invalid_rates);++i)
        assert(!retro_classic_chain_prepare(a,invalid_rates[i]));
    float input[2][N],whole[2][N],split[2][N];
    for(unsigned i=0;i<N;++i) {
        input[0][i]=.6f*(float)sin(i*.071);input[1][i]=.4f*(float)cos(i*.093);
    }
    memcpy(whole,input,sizeof(whole));memcpy(split,input,sizeof(split));
    retro_classic_chain_process(a,whole[0],whole[1],N);
    const unsigned lengths[]={1,7,63,64,65,127,511};unsigned offset=0,block=0;
    while(offset<N) {
        if(offset)for(unsigned field=0;field<9;++field) {
            retro_classic_chain_params invalid=p;
            if(field==0)invalid.amount=NAN;
            else if(field==1)invalid.character=.5f;
            else if(field==2)invalid.mix=1.1f;
            else if(field==3)invalid.magnitude=-1;
            else if(field==4)invalid.flux=INFINITY;
            else if(field==5)invalid.seed=.5f;
            else if(field==6)invalid.low_hz=19;
            else if(field==7)invalid.high_hz=20001;
            else invalid.enable=.5f;
            assert(!retro_classic_chain_set(b,&invalid));
        }
        unsigned size=lengths[block++%7];if(size>N-offset)size=N-offset;
        retro_classic_chain_process(b,split[0]+offset,split[1]+offset,size);offset+=size;
    }
    assert(memcmp(whole,split,sizeof(whole))==0);
    for(unsigned c=0;c<2;++c)for(unsigned i=0;i<N;++i)assert(isfinite(whole[c][i]));
    retro_classic_chain_reset(b);memcpy(split,input,sizeof(split));
    retro_classic_chain_process(b,split[0],split[1],N);
    assert(memcmp(whole,split,sizeof(whole))==0);
    retro_classic_chain_destroy(a);retro_classic_chain_destroy(b);
}

static void check_dist_v2(void) {
    rs_dist_v2_targets targets;
    assert(rs_dist_v2_map(RS_DIST_V2_TUBE_PAIR, .5f, .8f, 1, true, &targets));
    assert(targets.wet_enabled && targets.wet_input == .8f);
    assert(fabsf(targets.makeup_db - -4.5f) < 1e-5f && targets.dynamic_bias == .1f);
    assert(rs_dist_v2_map(RS_DIST_V2_PORTA, 0, 1, 1, true, &targets));
    assert(!targets.wet_enabled && targets.wet_input == 0 && targets.dry_mix == 1);
    assert(targets.makeup_db == 0 && fabsf(targets.dynamic_bias - .001f) < 1e-8f);
    assert(rs_dist_v2_map(RS_DIST_V2_IRON, 1, 1, 1, false, &targets));
    assert(!targets.wet_enabled && targets.wet_input == 0 && targets.dry_mix == 1);
    assert(!rs_dist_v2_map(RS_DIST_V2_TYPE_COUNT, 0, 1, 0, true, &targets));

    rs_dist_v2_focus focus;
    const float input[2][4] = {{1, .2f, -.3f, 0}, {.2f, 0, 1, 0}};
    float band[2][4], remainder[2][4], cut[2][4];
    memcpy(band, input, sizeof(band));
    assert(rs_dist_v2_focus_prepare(&focus, 48000));
    rs_dist_v2_focus_process(&focus, band[0], band[1], remainder[0], remainder[1], 4);
    assert(memcmp(band, input, sizeof(band)) == 0);
    assert(remainder[0][0] == 0 && remainder[1][2] == 0);
    assert(rs_dist_v2_focus_set(&focus, 250, 3000, false));
    rs_dist_v2_focus_process(&focus, band[0], band[1], remainder[0], remainder[1], 4);
    for (unsigned c = 0; c < 2; ++c)
        for (unsigned i = 0; i < 4; ++i)
            assert(fabsf(band[c][i] + remainder[c][i] - input[c][i]) < 1e-7f);
    assert(rs_dist_v2_focus_set(&focus, 250, 3000, true));
    rs_dist_v2_focus_reset(&focus);
    memcpy(cut, input, sizeof(cut));
    rs_dist_v2_focus_process(&focus, cut[0], cut[1], NULL, NULL, 4);
    assert(fabsf(cut[0][0]) < fabsf(band[0][0]));
}

static void check_v2_digital_coefficients(void) {
    retro_digital_params p = retro_digital_defaults();
    p.normalized = 1; p.bits = .3216089904308319f; p.rate = .4297219216823578f;
    p.smooth = .2986818552017212f;
    retro_digital legacy = {0}, v2 = {0};
    assert(retro_digital_set(&legacy, &p) && retro_digital_set(&v2, &p));
    assert(retro_digital_prepare(&legacy, 32000) && retro_digital_prepare(&v2, 32000));
    retro_digital_preamp preamp = {0};
    retro_digital_preamp_map(&preamp, 0, 1, 32000);
    float sample = 0, out_l, out_r;
    retro_digital_process(&legacy, &sample, &sample, &out_l, &out_r, 1);
    retro_digital_process_preamp(&v2, &preamp, &sample, &sample, &out_l, &out_r, 1);
    /* Native v2 fixture; tolerate a final libm rounding bit across platforms. */
    assert(fabsf(v2.output_feed - .9405633807182312f) < 1e-7f);
    assert(fabsf(legacy.output_feed - .9405632019042969f) < 1e-7f);
    assert(v2.output_feed != legacy.output_feed);
}

static void check_v2_digital_output_gain_order(void) {
    retro_digital d = {0};
    retro_digital_params p = retro_digital_defaults();
    assert(retro_digital_set(&d, &p) && retro_digital_prepare(&d, 48000));
    d.control_remaining = 64;
    d.mix_state = d.mix_pole = d.gain_state = 1;
    d.mix_feed = 0;
    d.channels[0].filtered = d.channels[1].filtered = .127f;
    retro_digital_preamp preamp = {.gain=1, .compensation=.75f, .out_gain=.85f,
        .knee=.35f, .slew=10000, .smooth_pole=1};
    float sample = 0, left, right;
    retro_digital_process_preamp(&d, &preamp, &sample, &sample, &left, &right, 1);
    /* Native sequence multiplies the wet sample by each gain in turn. */
    assert(left == .08096250146627426f && right == left);
}

int main(void) {
    check_v2_digital_coefficients();
    check_v2_digital_output_gain_order();
    check_dist_v2();
    retro_digital_params p = retro_digital_defaults();
    p.smooth = 0.67f; p.feedback = 0.81f; p.rate = 127.0f;
    check_partition(p);
    p.focus = 0; p.low = 700; p.high = 2300;
    check_partition(p);
    p.normalized = 1; p.bits = 0.23f; p.rate = 0.71f;
    p.mod_rate = 0.87f; p.mod_depth = 0.94f;
    check_partition(p);
    p.focus = 1;
    check_partition(p);
    const float classic_rates[]={1000,44100,96000,384000};
    for(unsigned r=0;r<sizeof(classic_rates)/sizeof(*classic_rates);++r)
        for(unsigned character=0;character<3;++character)
            for(int crossed=0;crossed<2;++crossed) {
                check_classic_contract(character,classic_rates[r],crossed);
                check_classic_chain_contract(character,classic_rates[r],crossed);
            }
    puts("DSP block partitioning, reset, in-place rendering and invalid controls passed");
    return 0;
}
