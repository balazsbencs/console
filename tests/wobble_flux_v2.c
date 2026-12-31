#include "wobble_flux_v2.h"
#include <assert.h>
#include <math.h>
#include <string.h>

int main(void) {
    rs_wobble_flux_v2 s = {0};
    const float gains[6] = {.1f, .2f, .3f, .4f, .5f, .6f};
    float outputs[32][6];
    assert(rs_wobble_flux_v2_reset(&s, 0));
    for (unsigned tick = 0; tick < 32; ++tick) {
        assert(rs_wobble_flux_v2_tick(&s, 48000, gains));
        memcpy(outputs[tick], s.output, sizeof(s.output));
        for (unsigned i = 0; i < 6; ++i) assert(isfinite(s.output[i]) && fabsf(s.output[i]) <= 16);
    }
    assert(rs_wobble_flux_v2_reset(&s, 0));
    for (unsigned tick = 0; tick < 32; ++tick) {
        assert(rs_wobble_flux_v2_tick(&s, 48000, gains));
        assert(memcmp(outputs[tick], s.output, sizeof(s.output)) == 0);
    }
    rs_wobble_flux_v2 saved = s;
    float invalid[6] = {.1f, .2f, .3f, .4f, .5f, NAN};
    assert(!rs_wobble_flux_v2_tick(&s, 48000, invalid));
    assert(!rs_wobble_flux_v2_tick(&s, INFINITY, gains));
    assert(!rs_wobble_flux_v2_reset(&s, INT32_MAX));
    assert(memcmp(&saved, &s, sizeof(s)) == 0);
    const float zero[6] = {0};
    uint32_t previous_rng = s.generator[0].rng_y;
    assert(rs_wobble_flux_v2_tick(&s, 48000, zero));
    for (unsigned i = 0; i < 6; ++i) assert(s.output[i] == 0);
    assert(s.generator[0].rng_y != previous_rng);
    assert(rs_wobble_flux_v2_reset(&s, 0));
    uint32_t main_seed = s.generator[0].rng_y;
    assert(s.generator[1].rng_y != s.generator[4].rng_y);
    assert(rs_wobble_flux_v2_reset(&s, 100));
    assert(s.generator[0].rng_y != main_seed);
    rs_wobble_flux_v2_controls controls = {.magnitude = 1, .flux = 1, .amount = .5f,
        .balance = .5f, .warp = .5f, .morph = 0, .module_enabled = 1, .stereo = 0, .feedback_gate = 1};
    float calculated[6];
    assert(rs_wobble_flux_v2_gains(&controls, calculated));
    assert(calculated[0] > 0 && calculated[1] > 0 && calculated[4] == 0 && calculated[5] == 0);
    rs_wobble_flux_v2_targets target;
    memset(s.output, 0, sizeof(s.output));
    assert(rs_wobble_flux_v2_apply(&s, &controls, &target));
    assert(target.dsp_enabled == 1);
    assert(fabsf(target.depth_physical[0] - .12f) < 1e-7f);
    assert(fabsf(target.depth_physical[1] - .03f) < 1e-7f);
    assert(target.warp[0] == .5f && target.warp[1] == .5f);
    controls.stereo = 1;
    assert(rs_wobble_flux_v2_gains(&controls, calculated));
    assert(calculated[4] == calculated[1] && calculated[5] == calculated[2]);
    controls.feedback_gate = 0;
    assert(rs_wobble_flux_v2_gains(&controls, calculated));
    for (unsigned i = 0; i < 6; ++i) assert(calculated[i] == 0);
    assert(rs_wobble_flux_v2_apply(&s, &controls, &target));
    assert(target.dsp_enabled == 0);
    rs_wobble_flux_v2_targets saved_target = target;
    controls.amount = NAN;
    assert(!rs_wobble_flux_v2_apply(&s, &controls, &target));
    assert(!rs_wobble_flux_v2_gains(&controls, calculated));
    assert(memcmp(&saved_target, &target, sizeof(target)) == 0);
    for (unsigned i = 0; i < 6; ++i) assert(calculated[i] == 0);
    return 0;
}
