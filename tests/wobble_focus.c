#include "wobble_focus.h"
#include <assert.h>
#include <math.h>
#include <string.h>

static float band[2][64], rest[2][64];
static void anchors(void) {
    retro_wobble_focus s;
    assert(retro_wobble_focus_prepare(&s, 48000));
    assert(retro_wobble_focus_set(&s, 300, 3000));
    const unsigned at[] = {0, 1, 7, 31, 63};
    /* Native cAELHP6Plug process, setter and prepare at 48 kHz. */
    const float expected[4][5] = {
        {.8888904452323914f, .09096682071685791f, -.005984730552881956f, -.0053468425758183f, -.004589785356074572f},
        {-.004553692415356636f, -.004512630868703127f, -.004267664160579443f, -.0033986447378993034f, -.0024776961654424667f},
        {-.0024471506476402283f, -.0024127326905727386f, -.0022081476636230946f, -.0015245155664160848f, -.0008824233082123101f},
        {-.0008648568182252347f, -.0008454049238935113f, -.0007308163912966847f, -.0003744420828297734f, -.00008841764065437019f}
    };
    for (unsigned tick = 0; tick < 4; ++tick) {
        memset(band, 0, sizeof(band));
        if (!tick) { band[0][0] = 1; band[1][0] = .5f; }
        assert(retro_wobble_focus_process(&s, band[0], band[1], rest[0], rest[1], tick == 0) == 1);
        for (unsigned i = 0; i < 5; ++i) {
            assert(fabsf(band[0][at[i]] - expected[tick][i]) < 1e-8f);
            assert(fabsf(band[1][at[i]] - expected[tick][i] * .5f) < 1e-8f);
            assert(fabsf(band[0][at[i]] + rest[0][at[i]] - (!tick && !i ? 1 : 0)) < 1e-7f);
        }
    }
}

int main(void) {
    anchors();
    const float rates[] = {32000, 44100, 48000, 88200, 96000, 176400, 192000};
    for (unsigned r = 0; r < sizeof(rates) / sizeof(*rates); ++r) {
        retro_wobble_focus s;
        assert(retro_wobble_focus_prepare(&s, rates[r]));
        float input[2][64];
        for (unsigned c = 0; c < 2; ++c) for (unsigned i = 0; i < 64; ++i)
            input[c][i] = sinf((float)i * .071f) * (c ? .4f : .5f);
        memcpy(band, input, sizeof(band));
        assert(retro_wobble_focus_process(&s, band[0], band[1], rest[0], rest[1], 1) == 1);
        assert(memcmp(band, input, sizeof(band)) == 0);
        for (unsigned c = 0; c < 2; ++c) for (unsigned i = 0; i < 64; ++i) assert(rest[c][i] == 0);
        retro_wobble_focus before = s;
        assert(!retro_wobble_focus_set(&s, NAN, 20000));
        assert(!retro_wobble_focus_set(&s, 19, 20000));
        assert(!retro_wobble_focus_prepare(&s, INFINITY));
        assert(retro_wobble_focus_process(&s, band[0], band[1], rest[0], rest[1], 2) == -1);
        assert(memcmp(&s, &before, sizeof(s)) == 0);
        assert(retro_wobble_focus_set(&s, 8000, 250)); /* Crossed endpoints are allowed. */
        retro_wobble_focus_reset(&s);
        memcpy(band, input, sizeof(band));
        assert(retro_wobble_focus_process(&s, band[0], band[1], rest[0], rest[1], 1) == 1);
        for (unsigned c = 0; c < 2; ++c) for (unsigned i = 0; i < 64; ++i)
            assert(fabsf(band[c][i] + rest[c][i] - input[c][i]) < 1e-7f);
        for (unsigned tick = 0; tick < 4096; ++tick)
            (void)retro_wobble_focus_process(&s, band[0], band[1], rest[0], rest[1], 0);
        before = s;
        assert(retro_wobble_focus_process(&s, band[0], band[1], rest[0], rest[1], 0) == 0);
        assert(memcmp(&s, &before, sizeof(s)) == 0);
        for (unsigned c = 0; c < 2; ++c) for (unsigned i = 0; i < 64; ++i) assert(band[c][i] == 0);
        /* Active zero-valued buffers remain active when filters run; the
         * native context flag is not an output amplitude measurement. */
        assert(retro_wobble_focus_process(&s, band[0], band[1], rest[0], rest[1], 1) == 1);
    }
    return 0;
}
