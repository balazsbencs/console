#include "noise_flux_v2.h"
#include "noise_playback_v2.h"
#include "noise_follow.h"
#include <assert.h>
#include <math.h>
#include <string.h>
int main(void) {
    rs_noise_flux_v2 a = {0}, b = {0};
    rs_noise_flux_v2_controls p = {1, .7f, .8f, .5f, 1};
    rs_noise_flux_v2_settings settings;
    assert(rs_noise_flux_v2_reset(&a, 0) && rs_noise_flux_v2_reset(&b, 100));
    assert(rs_noise_flux_v2_configure(&p, &settings));
    for (unsigned i = 0; i < 128; ++i) {
        assert(rs_noise_flux_v2_tick(&a, 48000, &settings));
        assert(rs_noise_flux_v2_tick(&b, 48000, &settings));
    }
    assert(memcmp(a.output, b.output, sizeof(a.output)));
    rs_noise_flux_v2 old = a;
    settings.smooth[1] = NAN;
    assert(!rs_noise_flux_v2_tick(&a, 48000, &settings) && !memcmp(&old, &a, sizeof(a)));
    assert(!rs_noise_flux_v2_reset(&a, INT32_MAX) && !memcmp(&old, &a, sizeof(a)));
    p.flux = 0; assert(rs_noise_flux_v2_configure(&p, &settings));
    assert(settings.gain[0] == 0 && settings.gain[1] == 0);
    p.tone = NAN; rs_noise_flux_v2_settings prior = settings;
    assert(!rs_noise_flux_v2_configure(&p, &settings) && !memcmp(&prior, &settings, sizeof(prior)));
    float silence[64] = {0}, gains[64]; rs_noise_follow follow;
    assert(rs_noise_follow_prepare(&follow, 48000));
    assert(rs_noise_follow_set(&follow, .004999f));
    rs_noise_follow_process_v2(&follow, silence, silence, gains, 64);
    for (unsigned i = 0; i < 64; ++i) assert(gains[i] == 1);
    rs_noise_follow_reset(&follow); assert(rs_noise_follow_set(&follow, .005f));
    rs_noise_follow_process_v2(&follow, silence, silence, gains, 64);
    for (unsigned i = 0; i < 64; ++i) assert(gains[i] == 0);
    rs_noise_follow_reset(&follow); assert(rs_noise_follow_set(&follow, .004999f));
    rs_noise_follow_set_playing(&follow, false);
    rs_noise_follow_process_v2(&follow, silence, silence, gains, 64);
    for (unsigned i = 0; i < 64; ++i) assert(gains[i] == 0);
    /* The existing v1 API retains its old exact-zero bypass condition. */
    rs_noise_follow_reset(&follow); rs_noise_follow_set_playing(&follow, true);
    rs_noise_follow_process(&follow, silence, silence, gains, 64);
    for (unsigned i = 0; i < 64; ++i) assert(gains[i] == 0);
    rs_noise_level_v2 level;
    assert(rs_noise_level_v2_prepare(&level, 48000));
    assert(rs_noise_level_v2_tick(&level, 0) == 0);
    float previous = 0;
    for (unsigned i = 0; i < 64; ++i) {
        float value = rs_noise_level_v2_tick(&level, 1);
        assert(value >= previous && value <= 1); previous = value;
    }
    assert(previous == 1);
    assert(rs_noise_seek_v2(1, 1234752) < 1234752);
    assert(rs_noise_seek_v2(1, 1234752) % 64 == 0);
    return 0;
}
