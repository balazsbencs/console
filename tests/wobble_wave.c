#include "wobble.h"
#include <assert.h>
#include <math.h>
#include <string.h>

enum { FRAMES = 4096 };
static void render(retro_wobble *s, float audio[2][FRAMES], int split,
                   retro_wobble_wave_params wave, int automate) {
    const unsigned blocks[] = {1, 17, 63, 64, 65, 127, 512};
    unsigned offset = 0, block = 0;
    while (offset < FRAMES) {
        if (automate && offset == 1021) {
            wave.warp[0][0] = .2f; wave.warp[1][1] = .8f;
            wave.morph[0][0] = .9f;
            assert(retro_wobble_set_waveform(s, &wave));
        }
        if (automate && offset == 2729) assert(retro_wobble_set_waveform(s, NULL));
        unsigned n = split ? blocks[block++ % 7] : 512;
        if (offset + n > FRAMES) n = FRAMES - offset;
        if (automate && offset < 1021 && offset + n > 1021) n = 1021 - offset;
        if (automate && offset < 2729 && offset + n > 2729) n = 2729 - offset;
        retro_wobble_process(s, audio[0]+offset, audio[1]+offset,
                             audio[0]+offset, audio[1]+offset, n);
        offset += n;
    }
}
int main(void) {
    const float rates[] = {32000, 48000, 192000};
    for (unsigned r = 0; r < 3; ++r) {
        retro_wobble *a = retro_wobble_create(), *b = retro_wobble_create();
        assert(a && b && retro_wobble_prepare(a, rates[r]) && retro_wobble_prepare(b, rates[r]));
        for (unsigned shape = 0; shape < 12; ++shape) {
            retro_wobble_wave_params wave = {.shape={shape,shape},
                .warp={{.5f,.5f},{.5f,.5f}}};
            assert(retro_wobble_set_waveform(a, &wave) && retro_wobble_set_waveform(b, &wave));
            retro_wobble_reset(a);retro_wobble_reset(b);
            float reference[2][FRAMES], split[2][FRAMES];
            for (unsigned n = 0; n < FRAMES; ++n) {
                reference[0][n] = .3f*sinf(n*.11f);
                reference[1][n] = .2f*cosf(n*.07f);
            }
            memcpy(split, reference, sizeof(split));
            render(a, reference, 0, wave, 1);render(b, split, 1, wave, 1);
            assert(memcmp(reference, split, sizeof(split)) == 0);
            for (unsigned n = 0; n < FRAMES; ++n)
                assert(isfinite(split[0][n]) && isfinite(split[1][n]));
            /* Neutral optional wave path remains identical to legacy Sine. */
            if (shape == 0) {
                assert(retro_wobble_set_waveform(a, &wave));
                assert(retro_wobble_set_waveform(b, NULL));
                retro_wobble_reset(a);retro_wobble_reset(b);
                for (unsigned n = 0; n < FRAMES; ++n)
                    reference[0][n] = reference[1][n] = .3f*sinf(n*.13f);
                memcpy(split, reference, sizeof(split));
                render(a, reference, 0, wave, 0);render(b, split, 1, wave, 0);
                assert(memcmp(reference, split, sizeof(split)) == 0);
            }
            wave.warp[1][1] = NAN;assert(!retro_wobble_set_waveform(a, &wave));
            wave.warp[1][1] = .5f;wave.shape[1] = 12;
            assert(!retro_wobble_set_waveform(a, &wave));
        }
        retro_wobble_destroy(a);retro_wobble_destroy(b);
    }
    return 0;
}
