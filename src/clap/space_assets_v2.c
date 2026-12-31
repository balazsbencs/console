#include "space_assets_v2.h"

#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

_Static_assert(sizeof(float) == 4, "RSIR uses 32-bit floats");

static uint32_t little_u32(const unsigned char *p) {
    return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24;
}

static float *load_capture(const char *directory, const char *prefix, unsigned type, size_t *frames_out) {
    int size = snprintf(NULL, 0, "%s/%s-%02u.rsir", directory, prefix, type);
    if (size < 0) return NULL;
    char *path = malloc((size_t)size + 1);
    if (!path) return NULL;
    snprintf(path, (size_t)size + 1, "%s/%s-%02u.rsir", directory, prefix, type);
    FILE *file = fopen(path, "rb");
    free(path);
    if (!file) return NULL;
    unsigned char header[12];
    float *pcm = NULL;
    if (fread(header, 1, sizeof(header), file) == sizeof(header) && !memcmp(header, "RSIR", 4)) {
        uint32_t rate = little_u32(header + 4), frames = little_u32(header + 8);
        if ((rate == 44100 || rate == 48000) && frames >= 2 && frames <= 200000) {
            size_t samples = (size_t)frames * 2;
            pcm = malloc(samples * sizeof(float));
            int valid = pcm && fread(pcm, sizeof(float), samples, file) == samples &&
                        fgetc(file) == EOF && !ferror(file);
            if (valid) for (size_t i = 0; i < samples; ++i) {
                uint32_t bits = little_u32((const unsigned char *)(pcm + i));
                memcpy(pcm + i, &bits, sizeof(bits));
                if (!isfinite(pcm[i]) || fabsf(pcm[i]) > 1) { valid = 0; break; }
            }
            if (valid) *frames_out = frames;
            else { free(pcm); pcm = NULL; }
        }
    }
    fclose(file);
    return pcm;
}

int rs_space_assets_v2_prepare(const char *directory, unsigned type,
                               retro_space *main, retro_space *echo) {
    if (!type) return 1;
    size_t frames;
    float *pcm = load_capture(directory, "space", type, &frames);
    if (!pcm) return 0;
    /* The recovered IR worker uses a fixed 48 kHz reference. The RSIR
     * header records the original WAV rate so inputs remain auditable. */
    int ready = retro_space_prepare_native_capture(main, type, pcm, pcm + frames, frames) &&
                retro_space_prepare_native_capture(echo, type, pcm, pcm + frames, frames);
    if (!ready) {
        retro_space_clear_full_ir(main);
        retro_space_clear_full_ir(echo);
    }
    free(pcm);
    return ready;
}

const char *const rs_tone_v2_names[RS_TONE_V2_TYPES] = {
#define TONE_CAPTURE(id, name, filename, gain) [id] = name,
#include "tone_captures_v2.inc"
#undef TONE_CAPTURE
};

int rs_tone_assets_v2_prepare(const char *directory, rs_tone_convolution *tone,
                              float rate, const unsigned types[2]) {
    static const float makeup[RS_TONE_V2_TYPES] = {
#define TONE_CAPTURE(id, name, filename, gain) [id] = gain,
#include "tone_captures_v2.inc"
#undef TONE_CAPTURE
    };
    size_t frames[2] = {0};
    float *pcm[2] = {NULL, NULL};
    float gains[2] = {0, 0};
    int ready = 0;
    for (unsigned slot = 0; slot < 2; ++slot) {
        unsigned type = types[slot];
        if (type >= RS_TONE_V2_TYPES)
            goto done;
        if (!type)
            continue;
        pcm[slot] = load_capture(directory, "tone-ir", type, &frames[slot]);
        if (!pcm[slot] && type == RS_TONE_V2_DEFAULT_1)
            pcm[slot] = load_capture(directory, "tone", 1, &frames[slot]);
        if (!pcm[slot] && type == RS_TONE_V2_DEFAULT_2)
            pcm[slot] = load_capture(directory, "tone", 2, &frames[slot]);
        if (!pcm[slot])
            goto done;
        gains[slot] = makeup[type];
    }
    const float *captures[] = {pcm[0], pcm[1]};
    ready = rs_tone_convolution_prepare_captures(tone, rate, captures, frames, gains);
done:
    free(pcm[0]);
    free(pcm[1]);
    return ready;
}
