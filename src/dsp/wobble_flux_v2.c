#include "wobble_flux_v2.h"
#include "relations.h"
#include "curves.h"
#include <math.h>
#include <string.h>

int rs_wobble_flux_v2_reset(rs_wobble_flux_v2 *s, int32_t seed_offset) {
    static const int32_t seeds[6] = {3, 4, 5, 6, 19, 20};
    if (!s || seed_offset < 0 || seed_offset > INT32_MAX - 20) return 0;
    for (unsigned i = 0; i < 6; ++i) rs_noisegen_reset(&s->generator[i], seed_offset + seeds[i]);
    memset(s->output, 0, sizeof(s->output));
    return 1;
}
int rs_wobble_flux_v2_tick(rs_wobble_flux_v2 *s, float sample_rate, const float gains[6]) {
    static const float chaos[6] = {.43783780f, .51339286565781f, .11607142537832f,
                                   .43783f, .51339286565781f, .11607142537832f};
    static const float smooth[6] = {.90f, .79464286565781f, .48214286565781f,
                                    .8324f, .79464286565781f, .48214286565781f};
    static const float decay[6] = {.9054f, .79464286565781f, .13839285075665f,
                                   .986486f, .79464286565781f, .13839285075665f};
    if (!s || !gains || !isfinite(sample_rate) || sample_rate < 1000 || sample_rate > 1536000) return 0;
    float targets[6];
    for (unsigned i = 0; i < 6; ++i) {
        if (!isfinite(gains[i]) || gains[i] < 0 || gains[i] > 1) return 0;
        targets[i] = gains[i];
    }
    float rate = sample_rate * .015625f;
    for (unsigned i = 0; i < 6; ++i) {
        rs_noisegen_set_params_v2(&s->generator[i], targets[i], chaos[i], smooth[i], decay[i], true, rate);
        s->output[i] = rs_noisegen_get_value(&s->generator[i]) * 16;
    }
    return 1;
}

static int valid_controls(const rs_wobble_flux_v2_controls *p) {
    if (!p) return 0;
    const float v[] = {p->magnitude, p->flux, p->amount, p->balance, p->warp, p->morph};
    for (unsigned i = 0; i < 6; ++i)
        if (!isfinite(v[i]) || v[i] < 0 || v[i] > 1) return 0;
    return (p->module_enabled == 0 || p->module_enabled == 1) &&
        (p->stereo == 0 || p->stereo == 1) && (p->feedback_gate == 0 || p->feedback_gate == 1);
}
static float flux_scaled(const rs_wobble_flux_v2_controls *p) {
    return rs_relation_mul_triple(p->magnitude, p->flux, p->amount, .5f, .5f, .99f);
}
static int enabled(const rs_wobble_flux_v2_controls *p) {
    return p->module_enabled && p->amount * p->magnitude > 0 && p->feedback_gate;
}
int rs_wobble_flux_v2_gains(const rs_wobble_flux_v2_controls *p, float gains[6]) {
    static const float weight[4] = {.18918f, .14107142388821f, .12499998509884f, .2f};
    if (!gains || !valid_controls(p)) return 0;
    float scaled = flux_scaled(p), gate = enabled(p) ? 1 : 0;
    float result[6];
    for (unsigned i = 0; i < 4; ++i) result[i] = (scaled * weight[i]) * gate;
    result[4] = result[1] * (float)p->stereo;
    result[5] = result[2] * (float)p->stereo;
    memcpy(gains, result, sizeof(result));
    return 1;
}
int rs_wobble_flux_v2_apply(const rs_wobble_flux_v2 *s,
    const rs_wobble_flux_v2_controls *p, rs_wobble_flux_v2_targets *out) {
    if (!s || !out || !valid_controls(p)) return 0;
    for (unsigned i = 0; i < 6; ++i)
        if (!isfinite(s->output[i]) || fabsf(s->output[i]) > 16) return 0;
    rs_wobble_flux_v2_targets result = {0};
    float wow, flutter;
    rs_relation_triangle(p->balance, &wow, &flutter);
    float amount = p->amount * p->magnitude;
    result.depth_normalized[0] = wow * amount;
    result.depth_normalized[1] = rs_relation_modulate(flutter * amount, s->output[3], .95f);
    result.depth_physical[0] = retro_scale_fit3(result.depth_normalized[0], 0, .6f, .12f);
    result.depth_physical[1] = retro_scale_fit3(result.depth_normalized[1], 0, .15f, .03f);
    result.lfo_noise = rs_relation_modulate(0, s->output[0], .85f);
    result.noise_scale = flux_scaled(p) * wow;
    for (unsigned c = 0; c < 2; ++c) {
        unsigned w = c && p->stereo ? 4 : 1;
        unsigned m = c && p->stereo ? 5 : 2;
        float normalized = rs_relation_modulate(p->warp, s->output[w], .75f);
        result.warp[c] = 1 - (.98f * normalized + .01f);
        result.morph[c] = rs_relation_modulate(p->morph, s->output[m], .75f);
    }
    result.stereo_phase = (float)p->stereo * .4f;
    result.dsp_enabled = enabled(p);
    *out = result;
    return 1;
}
