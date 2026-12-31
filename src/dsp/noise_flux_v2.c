#include "noise_flux_v2.h"
#include "relations.h"
#include <math.h>
#include <string.h>
static int unit(float x) { return isfinite(x) && x >= 0 && x <= 1; }
static int valid(const rs_noise_flux_v2_controls *p) {
    return p && unit(p->magnitude) && unit(p->amount) && unit(p->flux) && unit(p->tone) &&
        (p->enabled == 0 || p->enabled == 1);
}
int rs_noise_flux_v2_reset(rs_noise_flux_v2 *s, int32_t offset) {
    if (!s || offset < 0 || offset > INT32_MAX - 2) return 0;
    for (unsigned i = 0; i < 2; ++i) rs_noisegen_reset(&s->generator[i], offset + (int)i + 1);
    memset(s->output, 0, sizeof(s->output)); return 1;
}
int rs_noise_flux_v2_configure(const rs_noise_flux_v2_controls *p, rs_noise_flux_v2_settings *out) {
    if (!out || !valid(p)) return 0;
    float scaled = rs_relation_mul_triple(p->magnitude, p->flux, p->amount, .5f, .5f, .99f);
    float gain = (scaled * .1f) * (float)p->enabled;
    *out = (rs_noise_flux_v2_settings){{gain, gain},
        {rs_relation_from_to_knob(scaled, .82929f, .82929f, .21f, .5f, .5f), .79840725806491f}};
    return 1;
}
int rs_noise_flux_v2_tick(rs_noise_flux_v2 *s, float rate, const rs_noise_flux_v2_settings *p) {
    if (!s || !p || !isfinite(rate) || rate < 1000 || rate > 1536000) return 0;
    for (unsigned i = 0; i < 2; ++i) if (!unit(p->gain[i]) || !unit(p->smooth[i])) return 0;
    for (unsigned i = 0; i < 2; ++i) {
        rs_noisegen_set_params_v2(&s->generator[i], p->gain[i], 0, p->smooth[i], 0, true, rate * .015625f);
        s->output[i] = rs_noisegen_get_value(&s->generator[i]) * 16;
    }
    return 1;
}
int rs_noise_flux_v2_apply(const rs_noise_flux_v2 *s, const rs_noise_flux_v2_controls *p,
    rs_noise_flux_v2_targets *out) {
    if (!s || !out || !valid(p)) return 0;
    for (unsigned i = 0; i < 2; ++i) if (!isfinite(s->output[i]) || fabsf(s->output[i]) > 16) return 0;
    *out = (rs_noise_flux_v2_targets){rs_relation_modulate(p->amount * p->magnitude, s->output[0], .75f),
        rs_relation_modulate(p->tone, s->output[1], .75f)};
    return 1;
}
