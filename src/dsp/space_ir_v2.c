#include "space_ir_v2.h"
#include <math.h>
#include <stdint.h>
#include <stdlib.h>

static float sample_at(const float *buffer, size_t length, long index) {
    if (index < 0 || (size_t)index >= length) {
        return 0.0f;
    }
    return buffer[index];
}

void rs_space_ir_v2_clear(rs_space_ir_v2 *ir) {
    if (!ir) {
        return;
    }
    free(ir->pcm);
    *ir = (rs_space_ir_v2){0};
}

int rs_space_ir_v2_prepare(
    rs_space_ir_v2 *out,
    const float *left,
    const float *right,
    size_t frames,
    float sample_rate,
    float stretch,
    float fade_begin,
    float fade_end) {
    if (!out || !left || !right || frames < 2 || frames > 10000000 ||
        !isfinite(sample_rate) || sample_rate < 1000.0f || sample_rate > 1536000.0f ||
        !isfinite(stretch) || stretch < 0.5f || stretch > 2.0f ||
        !isfinite(fade_begin) || !isfinite(fade_end) ||
        fade_begin < 0.0f || fade_begin > 1.0f ||
        fade_end < 0.0f || fade_end > 1.0f) {
        return 0;
    }

    size_t trimmed_frames = (size_t)((float)frames * fade_end);
    if (trimmed_frames < 2) {
        trimmed_frames = 2;
    }
    size_t fade_start = (size_t)((float)frames * fade_begin);
    if (fade_start < 2) {
        fade_start = 1;
    }
    size_t fade_span = trimmed_frames > fade_start + 1 ? trimmed_frames - fade_start - 1 : 1;

    float rate_ratio = (sample_rate / 48000.0f) * stretch;
    size_t out_frames = (size_t)((float)trimmed_frames * rate_ratio);
    if (out_frames < 2) {
        out_frames = 1;
    }
    if (out_frames > (1u << 24)) {
        return 0;
    }

    float *faded = calloc(2 * trimmed_frames, sizeof(float));
    float *pcm = calloc(2 * out_frames, sizeof(float));
    if (!faded || !pcm) {
        free(faded);
        free(pcm);
        return 0;
    }

    const float *source[2] = {left, right};
    for (unsigned ch = 0; ch < 2; ++ch) {
        for (size_t i = 0; i < trimmed_frames; ++i) {
            if (i < frames && !isfinite(source[ch][i])) {
                free(faded);
                free(pcm);
                return 0;
            }
            float progress = (float)((uint64_t)i - (uint64_t)fade_start) / (float)fade_span;
            if (progress > 1.0f) {
                progress = 1.0f;
            }
            float env = trimmed_frames <= fade_start
                ? 1.0f
                : (expf(progress * -6.0f) - 0.0001f) / 0.9999f;
            if (env < 0.0f) {
                env = 0.0f;
            }
            if (env > 1.0f) {
                env = 1.0f;
            }
            faded[ch * trimmed_frames + i] = (i < frames ? source[ch][i] : 0.0f) * env;
        }
    }

    double step = (double)(1.0f / rate_ratio);
    float max_energy = 0.0f;

    for (unsigned ch = 0; ch < 2; ++ch) {
        double pos = 0.0;
        float energy = 0.0f;
        for (size_t i = 0; i < out_frames; ++i) {
            long base = (long)floor(pos);
            float frac = (float)(pos - base);
            float value = 0.0f;
            for (int j = -2; j <= 2; ++j) {
                float weight = 1.0f;
                for (int k = -2; k <= 2; ++k) {
                    if (k != j) {
                        weight *= ((frac - (float)k) / (float)(j - k));
                    }
                }
                value += sample_at(faded + ch * trimmed_frames, trimmed_frames, base - 2 + j) * weight;
            }
            pcm[ch * out_frames + i] = value;
            energy += value * value;
            pos += step;
        }
        if (energy > max_energy) {
            max_energy = energy;
        }
    }

    float norm_gain = max_energy > 0x1.5798ee0000000p-27f ? 0.125f / sqrtf(max_energy) : 1.0f;
    for (size_t i = 0; i < 2 * out_frames; ++i) {
        pcm[i] *= norm_gain;
    }

    free(faded);
    rs_space_ir_v2_clear(out);
    *out = (rs_space_ir_v2){pcm, out_frames};
    return 1;
}
