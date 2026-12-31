#include "codec_lossy_v2.h"
#include <math.h>
#include <string.h>

static float db_to_linear(float db) {
    return expf((db * 0.05f) * 2.3025851f);
}

static int process_lossy_core(
    float *spectrum,
    size_t fft_size,
    const rs_codec_band_v2 *bands,
    size_t band_count,
    const rs_codec_mask_range_v2 *ranges,
    const rs_codec_mask_v2 *masks,
    const float *base_phase,
    rs_codec_lossy_params_v2 *params) {
    size_t half = fft_size / 2;
    float band_energy[256];
    float band_tonal[256];

    for (size_t i = 0; i < band_count; ++i) {
        float sum = 0.0f;
        float peak = 0.0f;
        for (int k = bands[i].first; k <= bands[i].last; ++k) {
            float power = spectrum[k + half] * spectrum[k + half] + spectrum[k] * spectrum[k];
            sum += power;
            if (power > peak) {
                peak = power;
            }
        }
        float mean = sum / (float)(bands[i].last - bands[i].first + 1);
        float crest = mean > 1e-12f ? peak / mean - 1.0f : 0.0f;
        band_energy[i] = sum;
        band_tonal[i] = crest > 0.0f ? 1.0f / (crest * 0.3f + 1.0f) : 1.0f;
    }

    float threshold_gain = db_to_linear(params->threshold_db);

    for (size_t i = 0; i < band_count; ++i) {
        float tilt_db = params->tilt_db * bands[i].tilt;
        float tilt_gain = db_to_linear(tilt_db);
        float masked_energy = 0.0f;

        for (unsigned j = 0; j < ranges[i].count; ++j) {
            rs_codec_mask_v2 entry = masks[ranges[i].first + j];
            masked_energy += band_energy[entry.band] * band_tonal[entry.band] * entry.weight;
        }
        if (masked_energy < bands[i].floor_energy) {
            masked_energy = bands[i].floor_energy;
        }

        float masked_amp = sqrtf(masked_energy) + 1e-7f;
        float power_threshold = tilt_gain * (threshold_gain * masked_amp);
        power_threshold *= power_threshold;
        float quant_span = tilt_db + (log10f(masked_amp) * 20.0f + params->threshold_db) + 200.0f;

        for (int k = bands[i].first; k <= bands[i].last; ++k) {
            if (params->bin_filter &&
                ((float)k > (params->high_hz / (params->rate * 0.5f)) * (float)half ||
                 (float)k < (float)half * (params->low_hz / (params->rate * 0.5f)))) {
                spectrum[k] = 0.0f;
                spectrum[k + half] = 0.0f;
                continue;
            }

            float re = spectrum[k];
            float im = spectrum[k + half];
            float power = im * im + re * re;

            if (power < power_threshold || params->phase_random > 0.0f) {
                if (power < power_threshold) {
                    float scale = 0.0f;
                    if (params->quantize_levels > 1 && isfinite(quant_span) && quant_span > 1e-6f) {
                        float log_mag = log10f(sqrtf(power) + 1e-7f) * 20.0f;
                        float quant_step = floorf(
                            ((log_mag + 200.0f) / quant_span) * (float)params->quantize_levels);
                        scale = db_to_linear(
                            ((quant_step / (float)params->quantize_levels) * quant_span - 200.0f) -
                            log_mag);
                    }
                    re *= scale;
                    im *= scale;
                }

                if (params->phase_random > 0.0f) {
                    float angle = base_phase[k];
                    if (params->phase_motion > 0.0f) {
                        uint32_t rng = params->rng ? params->rng : 0x6d2b79f5u;
                        rng ^= rng << 13;
                        rng ^= rng >> 17;
                        rng ^= rng << 5;
                        params->rng = rng;
                        float unit = (float)rng * 0x1p-32f;
                        angle += params->phase_motion * ((unit + unit - 1.0f) * 3.1415927f - angle);
                    }
                    angle *= params->phase_random;
                    float sine = sinf(angle);
                    float cosine = cosf(angle);
                    float im_sin = im * sine;
                    im = im * cosine + re * sine;
                    re = re * cosine - im_sin;
                }

                spectrum[k] = re;
                spectrum[k + half] = im;
            }
        }
    }
    return 1;
}

#if defined(__GNUC__) || defined(__clang__)
__attribute__((noinline))
#endif
static int process_lossy_difference(
    float *spectrum,
    size_t fft_size,
    const rs_codec_band_v2 *bands,
    size_t band_count,
    const rs_codec_mask_range_v2 *ranges,
    const rs_codec_mask_v2 *masks,
    const float *base_phase,
    rs_codec_lossy_params_v2 *params) {
    float original[8192];
    memcpy(original, spectrum, fft_size * sizeof(float));
    int ok = process_lossy_core(
        spectrum, fft_size, bands, band_count, ranges, masks, base_phase, params);
    for (size_t i = 0; i < fft_size; ++i) {
        spectrum[i] = original[i] - spectrum[i];
    }
    return ok;
}

int rs_codec_lossy_v2_process(
    float *spectrum,
    size_t fft_size,
    const rs_codec_band_v2 *bands,
    size_t band_count,
    const rs_codec_mask_range_v2 *ranges,
    const rs_codec_mask_v2 *masks,
    size_t mask_count,
    const float *base_phase,
    rs_codec_lossy_params_v2 *params) {
    if (!spectrum || !bands || !ranges || !masks || !base_phase || !params ||
        fft_size < 64 || fft_size > 8192 || band_count > 256 || !band_count ||
        !isfinite(params->threshold_db) || !isfinite(params->tilt_db) ||
        !isfinite(params->phase_random) || !isfinite(params->phase_motion) ||
        (params->bin_filter && (!isfinite(params->rate) || params->rate <= 0.0f ||
                                !isfinite(params->low_hz) || !isfinite(params->high_hz)))) {
        return 0;
    }

    size_t half = fft_size / 2;
    for (size_t i = 0; i < band_count; ++i) {
        if (bands[i].first < 0 || bands[i].last < bands[i].first ||
            (size_t)bands[i].last >= half ||
            ranges[i].first > mask_count ||
            ranges[i].count > mask_count - ranges[i].first) {
            return 0;
        }
        for (unsigned j = 0; j < ranges[i].count; ++j) {
            if (masks[ranges[i].first + j].band >= band_count) {
                return 0;
            }
        }
    }

    if (params->difference) {
        return process_lossy_difference(
            spectrum, fft_size, bands, band_count, ranges, masks, base_phase, params);
    }
    return process_lossy_core(
        spectrum, fft_size, bands, band_count, ranges, masks, base_phase, params);
}

static float hz_to_bark(float freq_hz) {
    float scaled = freq_hz / 600.0f;
    return atanf(scaled * scaled) * 3.5f + atanf(freq_hz * 0.00076f) * 13.0f;
}

int rs_codec_lossy_v2_tables(
    float sample_rate,
    size_t fft_size,
    size_t kept_bins,
    rs_codec_band_v2 *bands,
    size_t band_capacity,
    size_t *out_band_count,
    rs_codec_mask_range_v2 *ranges,
    rs_codec_mask_v2 *masks,
    size_t mask_capacity,
    size_t *out_mask_count) {
    if (!bands || !out_band_count || !ranges || !masks || !out_mask_count ||
        !isfinite(sample_rate) || sample_rate <= 0.0f ||
        fft_size < 64 || fft_size > 8192 || kept_bins < 1 || kept_bins > fft_size / 2) {
        return 0;
    }

    size_t band_count = 0;
    size_t mask_count = 0;
    float bin_hz = sample_rate / (float)fft_size;

    for (size_t first = 0; first < kept_bins;) {
        size_t end = first;
        float start_bark = hz_to_bark((float)first * bin_hz);
        do {
            if (hz_to_bark((float)end * bin_hz) - start_bark >= 0.34f) {
                break;
            }
            ++end;
        } while (end < kept_bins);

        if (band_count >= band_capacity) {
            return 0;
        }

        float center_hz = (float)(first + end - 1) * 0.5f * bin_hz;
        float center_bark = hz_to_bark(center_hz);
        float freq_khz = center_bark > 0.0f ? center_hz / 1000.0f : 0.02f;
        float quiet_term = powf(freq_khz, -0.8f) * 3.64f;
        float quiet_db = expf((freq_khz - 3.3f) * -0.6f * (freq_khz - 3.3f)) * -6.5f +
                         quiet_term +
                         freq_khz * freq_khz * freq_khz * freq_khz * 0.001f;
        float floor_energy = expf(quiet_db * 0.05f * 2.3025851f);

        float tilt = 0.0f;
        if (center_hz > 0.0f) {
            float upper_hz = ((float)(kept_bins * 2) / (float)fft_size) * (sample_rate * 0.5f);
            float divisor = upper_hz >= 600.0f ? upper_hz / 300.0f : 2.0f;
            tilt = log2f(center_hz / 300.0f) / log2f(divisor);
            if (tilt > 1.0f) {
                tilt = 1.0f;
            }
            if (tilt < -1.0f) {
                tilt = -1.0f;
            }
        }

        bands[band_count++] = (rs_codec_band_v2){
            (int)first,
            (int)end - 1,
            center_bark,
            floor_energy,
            tilt
        };
        first = end;
    }

    for (size_t i = 0; i < band_count; ++i) {
        size_t range_start = mask_count;
        float weight_sum = 0.0f;

        for (size_t j = 0; j < band_count; ++j) {
            float dz = bands[i].center - bands[j].center;
            dz *= dz >= 0.0f ? 3.0f : 1.5f;

            float peak_boost = 0.0f;
            if (dz >= 0.5f && dz <= 2.5f) {
                float offset = dz - 0.5f;
                peak_boost = (offset * offset - (offset + offset)) * 8.0f;
            }

            float shifted = dz + 0.474f;
            float spread_db = sqrtf(shifted * shifted + 1.0f) * -17.5f +
                              shifted * 7.5f + 15.811389f;
            if (spread_db > -60.0f) {
                float weight = expf((spread_db + peak_boost) * 0.23025851f) / 0.6609193f;
                if (weight > 1e-6f) {
                    if (mask_count >= mask_capacity) {
                        return 0;
                    }
                    masks[mask_count++] = (rs_codec_mask_v2){(unsigned)j, weight};
                    weight_sum += weight;
                }
            }
        }

        ranges[i] = (rs_codec_mask_range_v2){
            (unsigned)range_start,
            (unsigned)(mask_count - range_start)
        };
        for (size_t k = range_start; k < mask_count; ++k) {
            masks[k].weight /= weight_sum;
        }
    }

    *out_band_count = band_count;
    *out_mask_count = mask_count;
    return 1;
}
