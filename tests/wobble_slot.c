#include "wobble_slot.h"
#include <assert.h>
#include <limits.h>
#include <math.h>
#include <string.h>

enum { N = 8192 };
static float source[2][N], expected[2][N], output[2][N], baseline[2][N];
static const unsigned edit_time[] = {177, 801, 1370, 4099, 6500};
static void edit(rs_wobble_slot_params *p, unsigned event) {
    if (event == 0) { p->low_hz = 400; p->high_hz = 3000; p->controls.warp = .8f; }
    if (event == 1) { p->controls.module_enabled = 0; p->controls.flux = .9f; }
    if (event == 2) { p->controls.module_enabled = 1; p->controls.stereo = 0; p->shape[1] = 10; }
    if (event == 3) { p->low_hz = 20; p->high_hz = 20000; p->controls.amount = .9f; p->controls.morph = .7f; }
    if (event == 4) { p->low_hz = 5000; p->high_hz = 200; p->controls.stereo = 1; p->waveform = 0; }
}
static void core_targets(retro_wobble *s, rs_wobble_flux_v2 *bank, const rs_wobble_slot_params *p, float rate) {
    float gains[6];
    assert(rs_wobble_flux_v2_gains(&p->controls, gains));
    assert(rs_wobble_flux_v2_tick(bank, rate, gains));
    rs_wobble_flux_v2_targets target;
    assert(rs_wobble_flux_v2_apply(bank, &p->controls, &target));
    retro_wobble_params params = {target.depth_normalized[0], target.depth_normalized[1],
        p->rate[0], p->rate[1], target.stereo_phase, p->mix, target.lfo_noise,
        target.noise_scale, (float)target.dsp_enabled};
    assert(retro_wobble_set(s, &params));
    retro_wobble_wave_params wave = {.shape = {p->shape[0], p->shape[1]}};
    for (unsigned c = 0; c < 2; ++c) for (unsigned i = 0; i < 2; ++i) {
        wave.warp[c][i] = target.warp[c]; wave.morph[c][i] = target.morph[c];
    }
    assert(retro_wobble_set_waveform(s, p->waveform ? &wave : NULL));
}
static void reference(float rate, int offset, int sync, const rs_wobble_slot_params *initial) {
    retro_wobble *core = retro_wobble_create(); assert(core);
    assert(retro_wobble_set_v2_controls(core, 1) && retro_wobble_prepare(core, rate));
    retro_wobble_transport transport = {.layers = 3, .note_period = {.25f, .03125f},
        .latency_samples = 127, .position = -.25, .numerator = .5};
    if (sync) assert(retro_wobble_set_transport(core, &transport));
    retro_wobble_focus focus;
    assert(retro_wobble_focus_prepare(&focus, rate));
    assert(retro_wobble_focus_set(&focus, initial->low_hz, initial->high_hz));
    retro_wobble_focus_reset(&focus);
    rs_wobble_flux_v2 bank; assert(rs_wobble_flux_v2_reset(&bank, offset));
    rs_wobble_slot_params p = *initial;
    unsigned event = 0;
    for (unsigned at = 0; at < N; at += 64) {
        while (event < sizeof(edit_time) / sizeof(*edit_time) && edit_time[event] <= at) edit(&p, event++);
        float left[64], right[64], rest[2][64];
        memcpy(left, source[0] + at, sizeof(left)); memcpy(right, source[1] + at, sizeof(right));
        assert(retro_wobble_focus_set(&focus, p.low_hz, p.high_hz));
        assert(retro_wobble_focus_process(&focus, left, right, rest[0], rest[1], 1) == 1);
        core_targets(core, &bank, &p, rate);
        retro_wobble_process(core, left, right, left, right, 64);
        for (unsigned i = 0; i < 64; ++i) {
            expected[0][at+i] = left[i] + rest[0][i]; expected[1][at+i] = right[i] + rest[1][i];
        }
    }
    retro_wobble_destroy(core);
}
static void render(rs_wobble_slot *s, const rs_wobble_slot_params *initial, unsigned partition, int sync) {
    assert(rs_wobble_slot_set(s, initial)); rs_wobble_slot_reset(s);
    retro_wobble_transport transport = {.layers = 3, .note_period = {.25f, .03125f},
        .latency_samples = 127, .position = -.25, .numerator = .5};
    assert(retro_wobble_set_transport(s->dsp, sync ? &transport : NULL));
    memcpy(output, source, sizeof(output));
    rs_wobble_slot_params p = *initial;
    unsigned event = 0;
    for (unsigned at = 0; at < N;) {
        while (event < sizeof(edit_time) / sizeof(*edit_time) && edit_time[event] == at) {
            edit(&p, event++); assert(rs_wobble_slot_set(s, &p));
        }
        unsigned n = partition == 0 ? N : partition == 1 ? 1 : (at % 79) + 1;
        if (n > N-at) n = N-at;
        if (event < sizeof(edit_time) / sizeof(*edit_time) && n > edit_time[event]-at) n = edit_time[event]-at;
        assert(n);
        rs_wobble_slot_process(s, output[0]+at, output[1]+at, n); at += n;
    }
}
static void prime_contract(void) {
    rs_wobble_slot *slot = rs_wobble_slot_create(); assert(slot);
    assert(rs_wobble_slot_prepare(slot, 48000, 0));
    rs_wobble_flux_v2 before = slot->bank, expected = before;
    float gains[6]; assert(rs_wobble_flux_v2_gains(&slot->params.controls, gains));
    assert(rs_wobble_flux_v2_tick(&expected, 48000, gains));
    assert(rs_wobble_slot_prime(slot, 1));
    assert(!memcmp(&expected, &slot->bank, sizeof(expected)));
    assert(memcmp(&before, &slot->bank, sizeof(before)) != 0);
    before = slot->bank;
    assert(rs_wobble_slot_prime(slot, 0) && !memcmp(&before, &slot->bank, sizeof(before)));
    assert(!rs_wobble_slot_prime(slot, 2));
    float l = 0, r = 0; rs_wobble_slot_process(slot, &l, &r, 1);
    before = slot->bank;
    assert(!rs_wobble_slot_prime(slot, 1) && !memcmp(&before, &slot->bank, sizeof(before)));
    rs_wobble_slot_destroy(slot);
}
int main(void) {
    prime_contract();
    for (unsigned i=0;i<N;++i) {
        source[0][i] = i>=2048 && i<4096 ? 0 : sinf((float)i*.071f)*.5f;
        source[1][i] = i>=2048 && i<4096 ? 0 : cosf((float)i*.053f)*.4f;
    }
    rs_wobble_slot_params p = rs_wobble_slot_defaults();
    p.controls.amount=.7f; p.controls.flux=.6f; p.controls.stereo=1;
    p.controls.morph=.5f; p.mix=.65f; p.shape[1]=2;
    p.low_hz=200; p.high_hz=5000;
    const float rates[] = {32000,44100,48000,88200,96000,176400,192000};
    for (unsigned r=0;r<sizeof(rates)/sizeof(*rates);++r) for (unsigned offset=0;offset<2;++offset)
        for (unsigned sync=0;sync<2;++sync) {
            rs_wobble_slot *s=rs_wobble_slot_create(); assert(s);
            assert(rs_wobble_slot_set(s,&p) && rs_wobble_slot_prepare(s,rates[r],offset?100:0));
            reference(rates[r],offset?100:0,(int)sync,&p);
            for (unsigned partition=0;partition<3;++partition) {
                render(s,&p,partition,(int)sync);
                assert(memcmp(expected,output,sizeof(output))==0);
                if (!partition) memcpy(baseline,output,sizeof(output));
                else assert(memcmp(baseline,output,sizeof(output))==0);
            }
            rs_wobble_slot_params saved=s->params;
            rs_wobble_slot_params invalid=p; invalid.low_hz=NAN;
            assert(!rs_wobble_slot_set(s,&invalid));
            invalid=p; invalid.controls.module_enabled=2; assert(!rs_wobble_slot_set(s,&invalid));
            invalid=p; invalid.shape[1]=12; assert(!rs_wobble_slot_set(s,&invalid));
            assert(memcmp(&saved,&s->params,sizeof(saved))==0);
            assert(!rs_wobble_slot_prepare(s,48000,INT_MAX));
            assert(s->sample_rate==rates[r]);
            render(s,&p,2,(int)sync); assert(memcmp(baseline,output,sizeof(output))==0);
            rs_wobble_slot_destroy(s);
        }
    assert(!rs_wobble_slot_prepare(NULL,48000,0));
    /* Native 64-frame batch activity/Focus path matches active stream and propagates silence. */
    rs_wobble_slot *b = rs_wobble_slot_create(); assert(b);
    assert(rs_wobble_slot_set(b, &p) && rs_wobble_slot_prepare(b, 48000, 0));
    float bl[64], br[64];
    memset(bl, 0, sizeof(bl)); memset(br, 0, sizeof(br));
    assert(rs_wobble_slot_process_batch64(b, bl, br, 0) == 0);
    for (unsigned i = 0; i < 64; ++i) assert(bl[i] == 0.0f && br[i] == 0.0f);
    for (unsigned i = 0; i < 64; ++i) { bl[i] = source[0][i]; br[i] = source[1][i]; }
    assert(rs_wobble_slot_process_batch64(b, bl, br, 1) == 1);
    assert(rs_wobble_slot_process_batch64(b, bl, br, 2) == -1);
    rs_wobble_slot_destroy(b);
    return 0;
}
