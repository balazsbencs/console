#include "codec_flux_v2.h"
#include "curves.h"
#include "relations.h"
#include <math.h>
#include <string.h>

int rs_codec_flux_v2_reset(rs_codec_flux_v2 *state, int seed_offset) {
    if (!state || seed_offset < 0 || seed_offset > INT32_MAX - 16) {
        return 0;
    }
    for (unsigned i = 0; i < 2; ++i) {
        rs_noisegen_reset(&state->generator[i], seed_offset + 15 + (int)i);
    }
    memset(state->output, 0, sizeof(state->output));
    return 1;
}

int rs_codec_flux_v2_tick(
    rs_codec_flux_v2 *state,
    float sample_rate,
    const rs_codec_flux_controls_v2 *controls,
    rs_codec_flux_targets_v2 *out_targets) {
    if (!state || !controls || !out_targets ||
        !isfinite(sample_rate) || sample_rate < 1000.0f || sample_rate > 1536000.0f ||
        !isfinite(controls->magnitude) || controls->magnitude < 0.0f || controls->magnitude > 1.0f ||
        !isfinite(controls->amount) || controls->amount < 0.0f || controls->amount > 1.0f ||
        !isfinite(controls->flux) || controls->flux < 0.0f || controls->flux > 1.0f ||
        !isfinite(controls->balance) || controls->balance < 0.0f || controls->balance > 1.0f) {
        return 0;
    }

    static const float gain[2] = {0.16517852246761f, 0.15982146561146f};
    static const float chaos[2] = {0.2410714328289f, 0.125f};
    static const float smooth[2] = {0.61160713434219f, 0.60803574323654f};
    static const float decay[2] = {0.6875f, 0.73928570747375f};

    float flux_drive = rs_relation_mul_triple(
        controls->magnitude, controls->flux, controls->amount, 0.5f, 0.5f, 0.99f);
    int gate = controls->enabled && controls->codec_mode &&
               controls->feedback_gate && (controls->magnitude * controls->amount > 0.0f);

    for (unsigned i = 0; i < 2; ++i) {
        rs_noisegen_set_params_v2(
            &state->generator[i],
            gate ? flux_drive * gain[i] : 0.0f,
            chaos[i], smooth[i], decay[i], 1, sample_rate * 0.015625f);
        state->output[i] = rs_noisegen_get_value(&state->generator[i]) * 16.0f;
    }

    rs_codec_flux_targets_v2 target;
    rs_relation_triangle(controls->balance, &target.lossy_weight, &target.formant_weight);
    float scaled_amount = controls->amount * controls->magnitude;
    target.threshold_raw = rs_relation_modulate(
        target.lossy_weight * scaled_amount, state->output[0], 0);
    target.shift_raw = rs_relation_modulate(
        target.formant_weight * scaled_amount, state->output[1], 0);
    target.threshold_db = retro_scale_fit3(target.threshold_raw, -60.0f, 1.0f, -6.0f);
    target.formant_factor = (0.5f - 1.0f) * target.shift_raw + 1.0f;
    *out_targets = target;
    return 1;
}
