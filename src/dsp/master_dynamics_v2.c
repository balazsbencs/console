#include "master_dynamics_v2.h"
#include "curves.h"
#include "relations.h"
#include <math.h>
#include <string.h>

static void configure_plans(rs_master_dynamics_v2 *s, float amount) {
    if (!isfinite(amount)) amount = 0.0f;
    if (amount < 0.0f) amount = 0.0f;
    if (amount > 1.0f) amount = 1.0f;
    s->amount = amount;
    s->wet = rs_relation_from_to(amount, 0.0f, 0.01f, 0.0f, 1.0f, 0.5f);
    s->comp_params.threshold_db = -60.0f;
    s->comp_params.ratio = 1.0f + amount;
    s->comp_params.knee_db = 30.0f;
    s->comp_params.shape = 0.5f;
    s->comp_params.linear_log_mix = 0.0f;
    s->comp_params.pre_post_mix = 0.0f;
    s->makeup = powf(10.0f, retro_scale_fit3(amount, 0.0f, 24.0f, 16.0f) * 0.05f);

    s->limiter_params.stages = 1;
    s->limiter_params.channels = 2;
    s->limiter_params.input_gain = 1.0f;
    s->limiter_params.output_gain = 1.0f;
    s->limiter_params.drive = 1.0f;
    s->limiter_params.shape_gain = 1.0f;
    s->limiter_params.shape_mix = 0.0f;
    s->limiter_params.shape = 0.0f;
    s->limiter_params.shape_ceiling = 1.0f;
    s->limiter_params.ceiling = powf(10.0f, retro_scale_fit3(1.0f - amount, -5.0f, 0.0f, -4.0f) * 0.05f);
    s->limiter_params.wet = rs_relation_from_to(amount, 0.0f, 1.0f, 0.0f, 1.0f, 0.9f);
    s->limiter_params.release = s->rate > 0.0f ? expf(-1.0f / (0.002f * s->rate)) : 0.0f;
}

static void reset_dynamic_state(rs_master_dynamics_v2 *s) {
    memset(&s->comp, 0, sizeof(s->comp));
    s->comp.envelope[2].value[0] = 1.0f;
    s->comp.envelope[2].value[1] = 1.0f;
    s->comp.envelope[2].value[5] = 1.0f;
    rs_master_maximizer_v2_reset(&s->limiter);
    s->active = 0;
}

void rs_master_dynamics_v2_reset(rs_master_dynamics_v2 *s) {
    if (!s) return;
    reset_dynamic_state(s);
    if (s->rate >= 1000.0f) {
        for (unsigned i = 0; i < 4; ++i) {
            memset(&s->comp_params.envelope[i], 0, sizeof(s->comp_params.envelope[i]));
            (void)rs_master_compressor_v2_envelope_prepare(
                &s->comp.envelope[i], &s->comp_params.envelope[i],
                s->rate, 0.005f, 0.1f, 1.0f, 1.0f);
        }
    }
}

int rs_master_dynamics_v2_prepare(rs_master_dynamics_v2 *s, float rate) {
    if (!s || !isfinite(rate) || rate < 1000.0f || rate > 1536000.0f) return 0;
    memset(s, 0, sizeof(*s));
    if (!rs_master_maximizer_v2_plan(&s->limiter_params, rate, 500.0f, 0.0f)) return 0;
    s->rate = rate;
    rs_master_dynamics_v2_reset(s);
    configure_plans(s, 0.0f);
    return 1;
}

void rs_master_dynamics_v2_set(rs_master_dynamics_v2 *s, float amount) {
    if (!s) return;
    if (!isfinite(amount)) amount = 0.0f;
    if (amount < 0.0f) amount = 0.0f;
    if (amount > 1.0f) amount = 1.0f;
    if (amount == s->amount && s->comp_params.ratio == 1.0f + amount) return;
    configure_plans(s, amount);
}

static float single_gain(rs_master_dynamics_v2 *s, float x) {
    if (s->comp_params.ratio == 1.0f) return 1.0f;
    float env = rs_master_compressor_v2_envelope_tick(
        &s->comp.envelope[0], &s->comp_params.envelope[0], x, 0);
    float level = log10f(env + 1.000000013351432e-10f) * 20.0f;
    float delta = level - s->comp_params.threshold_db;
    float ratio = 1.0f / s->comp_params.ratio - 1.0f;
    float reduction = 0.0f;
    if (s->comp_params.knee_db > fabsf(delta) + fabsf(delta)) {
        float v = delta + s->comp_params.knee_db * 0.5f;
        reduction = ((ratio * v) * v) / (s->comp_params.knee_db + s->comp_params.knee_db);
    } else if (s->comp_params.threshold_db < level) {
        reduction = delta * ratio;
    }
    return reduction == 0.0f ? 1.0f : expf((reduction * 0.05f) * 2.3025851249694824f);
}

void rs_master_dynamics_v2_process1(rs_master_dynamics_v2 *s, float *left, float *right) {
    if (!s || !left || !right || s->rate < 1000.0f) return;
    if (s->wet <= 0.0f) {
        if (s->active) reset_dynamic_state(s);
        return;
    }
    s->active = 1;
    float peak = fmaxf(fabsf(*left), fabsf(*right));
    float g = single_gain(s, peak) * s->makeup;
    float wl = *left * g, wr = *right * g;
    rs_master_maximizer_v2_process(&s->limiter, &s->limiter_params, &wl, &wr, 1);
    const float w = s->wet;
    if (w >= 1.0f) {
        *left = wl; *right = wr;
    } else {
        const float dry = 1.0f - w;
        *left = *left * dry + wl * w;
        *right = *right * dry + wr * w;
    }
}

void rs_master_dynamics_v2_process64(rs_master_dynamics_v2 *s, float left[64], float right[64]) {
    if (!s || !left || !right || s->rate < 1000.0f) return;
    if (s->wet <= 0.0f) {
        if (s->active) reset_dynamic_state(s);
        return;
    }
    s->active = 1;
    float levels[64], wet_l[64], wet_r[64];
    for (unsigned i = 0; i < 64; ++i)
        levels[i] = fmaxf(fabsf(left[i]), fabsf(right[i]));
    rs_master_compressor_v2_gain64(&s->comp, &s->comp_params, levels);
    for (unsigned i = 0; i < 64; ++i) {
        float g = levels[i] * s->makeup;
        wet_l[i] = left[i] * g;
        wet_r[i] = right[i] * g;
    }
    rs_master_maximizer_v2_process(&s->limiter, &s->limiter_params, wet_l, wet_r, 64);
    const float w = s->wet;
    if (w >= 1.0f) {
        memcpy(left, wet_l, 64 * sizeof(float));
        memcpy(right, wet_r, 64 * sizeof(float));
    } else {
        const float dry = 1.0f - w;
        for (unsigned i = 0; i < 64; ++i) {
            left[i] = left[i] * dry + wet_l[i] * w;
            right[i] = right[i] * dry + wet_r[i] * w;
        }
    }
}
