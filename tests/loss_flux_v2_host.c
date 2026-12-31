#include "loss_flux_v2.h"
#include <assert.h>
#include <math.h>
#include <string.h>
int main(void) {
    rs_loss_flux_v2 s = {0}, before;
    rs_loss_flux_v2_controls p = {1, 0, .5f, .5f, 1, 1, 1, 1};
    rs_loss_flux_v2_settings cfg;
    rs_loss_flux_v2_targets target;
    assert(rs_loss_flux_v2_reset(&s, 0));
    assert(rs_loss_flux_v2_configure(&p, &cfg));
    assert(cfg.gain[0] == 0 && cfg.gain[1] > 0);
    for (unsigned i = 0; i < 1000; ++i) {
        assert(rs_loss_flux_v2_tick(&s, 48000, &cfg));
        assert(rs_loss_flux_v2_apply(&s, &p, &target));
        assert(target.depth_steer == 0 && target.dropout_amount == 1);
        assert(target.depth == .5f && target.wear_depth == .5f);
        assert(target.dsp_enabled);
    }
    p.amount = .05f;
    assert(rs_loss_flux_v2_apply(&s, &p, &target));
    assert(fabsf(target.dropout_amount - .75f) < 1e-6f);
    p.magnitude = .5f;
    assert(rs_loss_flux_v2_apply(&s, &p, &target));
    assert(fabsf(target.dropout_amount - .25f) < 1e-6f);
    p.magnetic_mode = 0;
    assert(rs_loss_flux_v2_configure(&p, &cfg));
    for (unsigned i = 0; i < 4; ++i) assert(cfg.gain[i] == 0);
    assert(rs_loss_flux_v2_apply(&s, &p, &target) && !target.dsp_enabled);
    before = s;
    cfg.smooth[3] = NAN;
    assert(!rs_loss_flux_v2_tick(&s, 48000, &cfg) && !memcmp(&s, &before, sizeof(s)));
    assert(!rs_loss_flux_v2_reset(&s, -1) && !memcmp(&s, &before, sizeof(s)));
    assert(!rs_loss_flux_v2_reset(&s, INT32_MAX - 13));
    p.amount = NAN;
    rs_loss_flux_v2_targets copy = target;
    assert(!rs_loss_flux_v2_apply(&s, &p, &target) && !memcmp(&target, &copy, sizeof(target)));
    return 0;
}
