#include "loss_flux_v2.h"
#include "relations.h"
#include <math.h>
#include <string.h>

static int normalized(float x) { return isfinite(x) && x >= 0 && x <= 1; }
static int valid(const rs_loss_flux_v2_controls *p) {
    return p && normalized(p->magnitude) && normalized(p->flux) && normalized(p->amount) &&
        normalized(p->balance) && normalized(p->dropouts) &&
        (p->module_enabled == 0 || p->module_enabled == 1) &&
        (p->magnetic_mode == 0 || p->magnetic_mode == 1) &&
        (p->feedback_gate == 0 || p->feedback_gate == 1);
}
static int enabled(const rs_loss_flux_v2_controls *p) {
    return p->module_enabled && p->amount * p->magnitude > 0 && p->magnetic_mode && p->feedback_gate;
}
static float scaled_flux(const rs_loss_flux_v2_controls *p) {
    return rs_relation_mul_triple(p->magnitude, p->flux, p->amount, .5f, .5f, .99f);
}
static float dropouts(const rs_loss_flux_v2_controls *p) {
    float multiplier = rs_relation_from_to(p->amount * p->magnitude, 0, .1f, 0, 1, .75f);
    return p->dropouts * (multiplier * p->magnitude);
}
int rs_loss_flux_v2_reset(rs_loss_flux_v2 *s, int32_t seed_offset) {
    if (!s || seed_offset < 0 || seed_offset > INT32_MAX - 14) return 0;
    for (unsigned i = 0; i < 4; ++i) rs_noisegen_reset(&s->generator[i], seed_offset + 11 + (int32_t)i);
    memset(s->output, 0, sizeof(s->output));
    return 1;
}
int rs_loss_flux_v2_configure(const rs_loss_flux_v2_controls *p, rs_loss_flux_v2_settings *out) {
    if (!out || !valid(p)) return 0;
    float flux = scaled_flux(p), gate = enabled(p) ? 1 : 0;
    rs_loss_flux_v2_settings result = {
        {rs_relation_from_to_knob(flux, 0, .17f, .5f, .9f, .5f) * gate,
         .87837785f * gate, .44f * gate, .40f * gate},
        {rs_relation_from_to(flux, 0, 1, .83f, .5f, .5f),
         rs_relation_from_to(dropouts(p), 0, 1, .3f, .05f, .15f),
         rs_relation_from_to(flux, 0, 1, .91f, .4f, .5f), .837f}
    };
    *out = result;
    return 1;
}
int rs_loss_flux_v2_tick(rs_loss_flux_v2 *s, float sample_rate, const rs_loss_flux_v2_settings *settings) {
    static const float chaos[4] = {0, .424324f, 0, 0};
    static const float decay[4] = {.5f, .656756758f, .5f, .5f};
    if (!s || !settings || !isfinite(sample_rate) || sample_rate < 1000 || sample_rate > 1536000) return 0;
    for (unsigned i = 0; i < 4; ++i)
        if (!normalized(settings->gain[i]) || !normalized(settings->smooth[i])) return 0;
    for (unsigned i = 0; i < 4; ++i) {
        rs_noisegen_set_params_v2(&s->generator[i], settings->gain[i], chaos[i],
            settings->smooth[i], decay[i], i != 1, sample_rate * .015625f);
        s->output[i] = rs_noisegen_get_value(&s->generator[i]) * 16;
    }
    return 1;
}
int rs_loss_flux_v2_apply(const rs_loss_flux_v2 *s,
    const rs_loss_flux_v2_controls *p, rs_loss_flux_v2_targets *out) {
    if (!s || !out || !valid(p)) return 0;
    for (unsigned i = 0; i < 4; ++i)
        if (!isfinite(s->output[i]) || fabsf(s->output[i]) > 16) return 0;
    rs_loss_flux_v2_targets result = {0};
    float wear, flutter;
    rs_relation_triangle(p->balance, &wear, &flutter);
    float amount = p->amount * p->magnitude;
    result.depth = flutter * amount;
    result.wear_depth = wear * amount;
    float offset = rs_relation_from_to(scaled_flux(p), 0, .5f, -.5f, 0, .75f);
    result.depth_steer = rs_relation_modulate(.5f, s->output[0], .85f) + offset;
    if (result.depth_steer < 0) result.depth_steer = 0;
    if (result.depth_steer > 1) result.depth_steer = 1;
    result.dropout_steer = rs_relation_modulate(0, s->output[1], .75f);
    result.wear_gain = rs_relation_modulate(0, s->output[2], .85f);
    result.wear_pan = rs_relation_modulate(0, s->output[3], .85f);
    result.dropout_amount = dropouts(p);
    result.dropout_min = rs_relation_from_to(result.dropout_amount, 0, 1, .1f, .68f, .5f);
    result.dropout_max = rs_relation_from_to(result.dropout_amount, 0, 1, .25f, .88f, .5f);
    result.dsp_enabled = enabled(p);
    *out = result;
    return 1;
}
