#include "wobble.h"
#include "wobble_sync.h"
#include <assert.h>
#include <math.h>
#include <string.h>

#define N 4096
static float left[N], right[N], a[2][N], b[2][N];
static retro_wobble *create(float rate) {
    retro_wobble *s = retro_wobble_create();
    assert(s && retro_wobble_prepare(s, rate));
    return s;
}
static void render(retro_wobble *s, float out[2][N], int partition) {
    for (unsigned at = 0; at < N;) {
        unsigned n = partition ? (at % 79) + 1 : N;
        if (n > N - at) n = N - at;
        retro_wobble_process(s, left + at, right + at, out[0] + at, out[1] + at, n);
        at += n;
    }
}
/* Anchors from the original v2 process, including its virtual smoother reset.
 * Synthetic initial histories and transport are supplied by the native fixture. */
static void lifecycle(void) {
    retro_wobble *x = create(48000), *y = create(48000);
    assert(retro_wobble_set_v2_controls(x, 1) && retro_wobble_set_v2_controls(y, 1));
    retro_wobble_transport t = {.layers = 3, .note_period = {.25f, .03125f}, .numerator = .5};
    assert(retro_wobble_set_transport(x, &t) && retro_wobble_set_transport(y, &t));
    retro_wobble_params p = retro_wobble_defaults();
    const unsigned ticks[] = {8, 17, 18, 24, 28, 31, 43, 52};
    const float expected[][6] = {
        {.17932413518428802f, .05751112475991249f, .08424640446901321f, .15206441283226013f, .006880561355501413f, .0968107059597969f},
        {.03672412782907486f, .4340350925922394f, .375f, .01682397723197937f, .07639253884553909f, .171875f},
        {0, .4375f, .375f, 0, .078125f, .171875f},
        {.00007927564001874998f, .4308682382106781f, .3490172326564789f, .00003633466985775158f, .07480911910533905f, .15888361632823944f},
        {.008787907660007477f, .41441982984542847f, .36693286895751953f, .05419864133000374f, .11033491790294647f, .13034144043922424f},
        {.008358225226402283f, .4408706724643707f, .3930625915527344f, .010526768863201141f, .08918531984090805f, .14340628683567047f},
        {.000029387061658781022f, .4351130723953247f, .3659311532974243f, .000013469069926941302f, .07693153619766235f, .16734057664871216f},
        {.04390741512179375f, .09467151761054993f, .010922938585281372f, .007866793312132359f, .09967950731515884f, .12196236848831177f}
    };
    for (unsigned i = 0; i < 64; ++i) { left[i] = (float)(i % 17) / 32; right[i] = (float)(i % 13) / 64; }
    unsigned anchor = 0;
    for (unsigned tick = 0; tick < 64; ++tick) {
        p.enable = !(tick >= 8 && tick < 24) && !(tick >= 28 && tick < 31) && !(tick >= 36 && tick < 43);
        assert(retro_wobble_set(x, &p) && retro_wobble_set(y, &p));
        retro_wobble_process(x, left, right, a[0], a[1], 64);
        for (unsigned at = 0; at < 64;) {
            unsigned n = at % 7 + 1; if (n > 64 - at) n = 64 - at;
            retro_wobble_process(y, left + at, right + at, b[0] + at, b[1] + at, n); at += n;
        }
        for (unsigned c = 0; c < 2; ++c) assert(memcmp(a[c], b[c], 64 * sizeof(float)) == 0);
        if (tick >= 18 && tick < 24) {
            assert(memcmp(a[0], left, 64 * sizeof(float)) == 0);
            assert(memcmp(a[1], right, 64 * sizeof(float)) == 0);
        }
        if (anchor < sizeof(ticks) / sizeof(*ticks) && tick == ticks[anchor]) {
            const unsigned at[] = {0, 31, 63};
            for (unsigned c = 0; c < 2; ++c) for (unsigned i = 0; i < 3; ++i)
                assert(fabsf(a[c][at[i]] - expected[anchor][c * 3 + i]) < 1e-6f);
            ++anchor;
        }
    }
    assert(anchor == sizeof(ticks) / sizeof(*ticks));
    retro_wobble_destroy(x); retro_wobble_destroy(y);
}
static void silence_lifecycle(void) {
    retro_wobble *x = create(48000), *y = create(48000);
    assert(retro_wobble_set_v2_controls(x, 1) && retro_wobble_set_v2_controls(y, 1));
    retro_wobble_transport t = {.layers = 3, .note_period = {.25f, .03125f}, .numerator = .5};
    assert(retro_wobble_set_transport(x, &t) && retro_wobble_set_transport(y, &t));
    const unsigned ticks[] = {8, 11, 12, 24, 53, 54, 72, 73};
    /* Original v2 kernel anchors with explicitly supplied context activity. */
    const float expected[][6] = {
        {.17960476875305176f, .03751170635223389f, 0, .15230238437652588f, -.00988130085170269f, 0},
        {0, 0, 0, 0, 0, 0},
        {0, 0, .2427985668182373f, 0, 0, .12139928340911865f},
        {.4179074764251709f, .4207773208618164f, .3301687240600586f, .13082873821258545f, -.006256459280848503f, .0869593620300293f},
        {0, 0, 0, 0, 0, 0}, {0, 0, 0, 0, 0, 0},
        {0, 0, .18168091773986816f, 0, 0, .15334045886993408f},
        {.21216189861297607f, .0949246883392334f, .13398230075836182f, .16858094930648804f, .0318373441696167f, .1294911503791809f}
    };
    unsigned anchor = 0;
    assert(!retro_wobble_set_input_activity(x, -1));
    assert(!retro_wobble_set_input_activity(x, 2));
    assert(!retro_wobble_set_input_activity(NULL, 1));
    for (unsigned tick = 0; tick < 96; ++tick) {
        int active = !(tick >= 8 && tick < 12) && !(tick >= 24 && tick < 72);
        assert(retro_wobble_set_input_activity(x, active) && retro_wobble_set_input_activity(y, active));
        for (unsigned i = 0; i < 64; ++i) {
            left[i] = active ? (float)(i % 17) / 32 : 0;
            right[i] = active ? (float)(i % 13) / 64 : 0;
        }
        retro_wobble_process(x, left, right, a[0], a[1], 64);
        memcpy(b[0], left, 64 * sizeof(float)); memcpy(b[1], right, 64 * sizeof(float));
        for (unsigned at = 0; at < 64;) {
            unsigned n = at % 11 + 1; if (n > 64 - at) n = 64 - at;
            retro_wobble_process(y, b[0] + at, b[1] + at, b[0] + at, b[1] + at, n); at += n;
        }
        for (unsigned c = 0; c < 2; ++c) assert(memcmp(a[c], b[c], 64 * sizeof(float)) == 0);
        if (anchor < sizeof(ticks) / sizeof(*ticks) && tick == ticks[anchor]) {
            const unsigned at[] = {0, 31, 63};
            for (unsigned c = 0; c < 2; ++c) for (unsigned i = 0; i < 3; ++i)
                assert(fabsf(a[c][at[i]] - expected[anchor][c * 3 + i]) < 1e-6f);
            ++anchor;
        }
        if (tick >= 55 && tick < 72)
            for (unsigned c = 0; c < 2; ++c) for (unsigned i = 0; i < 64; ++i) assert(a[c][i] == 0);
    }
    assert(anchor == sizeof(ticks) / sizeof(*ticks));
    /* Reset retains supplied activity and starts silent without stale history. */
    assert(retro_wobble_set_input_activity(x, 0) && retro_wobble_set_input_activity(y, 0));
    retro_wobble_reset(x); retro_wobble_reset(y);
    retro_wobble_process(x, left, right, a[0], a[1], 64);
    for (unsigned c = 0; c < 2; ++c) for (unsigned i = 0; i < 64; ++i) assert(a[c][i] == 0);
    retro_wobble_destroy(x); retro_wobble_destroy(y);
}
int main(void) {
    lifecycle();
    silence_lifecycle();
    for (unsigned i = 0; i < N; ++i) {
        left[i] = sinf((float)i * .071f) * .5f;
        right[i] = cosf((float)i * .053f) * .4f;
    }
    const float rates[] = {32000, 44100, 48000, 96000, 192000};
    enum { RATE_COUNT = sizeof(rates) / sizeof(*rates) };
    for (unsigned r = 0; r < 2 * RATE_COUNT; ++r) {
        retro_wobble *x = create(rates[r % RATE_COUNT]), *y = create(rates[r % RATE_COUNT]);
        int v2 = (int)(r / RATE_COUNT);
        assert(retro_wobble_set_v2_controls(x, v2) && retro_wobble_set_v2_controls(y, v2));
        retro_wobble_params params = retro_wobble_defaults(); params.stereo_phase = .25f;
        assert(retro_wobble_set(x, &params) && retro_wobble_set(y, &params));
        retro_wobble_transport transport = {.layers = 3, .note_period = {1, .03125f},
            .latency_samples = 127, .position = -.25, .numerator = .5};
        retro_wobble_wave_params wave = {.shape = {1, 10},
            .warp = {{.25f, .75f}, {.4f, .6f}}, .morph = {{.5f, .25f}, {.75f, .5f}}};
        assert(retro_wobble_set_waveform(x, &wave) && retro_wobble_set_waveform(y, &wave));
        assert(retro_wobble_set_transport(x, &transport) && retro_wobble_set_transport(y, &transport));
        render(x, a, 0); render(y, b, 1);
        assert(memcmp(a, b, sizeof(a)) == 0);
        for (unsigned i = 0; i < N; ++i) assert(isfinite(a[0][i]) && isfinite(a[1][i]));
        /* Seek, tempo/period and waveform changes at the same sample anchor. */
        transport.position = 12.75; transport.numerator = .75;
        transport.note_period[0] = .25f; wave.shape[0] = 4;
        wave.warp[0][0] = .99f;
        assert(retro_wobble_set_waveform(x, &wave) && retro_wobble_set_waveform(y, &wave));
        assert(retro_wobble_set_transport(x, &transport) && retro_wobble_set_transport(y, &transport));
        render(x, a, 0); render(y, b, 1);
        assert(memcmp(a, b, sizeof(a)) == 0);
        /* Full reset preserves parameters and resets the transport anchor. */
        retro_wobble_reset(x); retro_wobble_reset(y);
        render(x, a, 0);
        memcpy(b[0], left, sizeof(left)); memcpy(b[1], right, sizeof(right));
        retro_wobble_process(y, b[0], b[1], b[0], b[1], N);
        assert(memcmp(a, b, sizeof(a)) == 0);
        retro_wobble_reset(x); retro_wobble_reset(y);
        assert(!retro_wobble_set_v2_controls(x, 2));
        transport.latency_samples = NAN;
        assert(!retro_wobble_set_transport(x, &transport));
        render(x, a, 0); render(y, b, 1);
        assert(memcmp(a, b, sizeof(a)) == 0);
        assert(retro_wobble_set_transport(x, NULL) && retro_wobble_set_transport(y, NULL));
        render(x, a, 0); render(y, b, 1);
        assert(memcmp(a, b, sizeof(a)) == 0);
        retro_wobble_destroy(x); retro_wobble_destroy(y);
    }
    /* Native v2 settled-kernel anchors: protects the 10/Hz offset call-site
     * conversion, which an isolated offset-function test cannot establish. */
    for (unsigned i = 0; i < 128; ++i) {
        left[i] = (float)(i % 17) / 32; right[i] = (float)(i % 13) / 64;
    }
    retro_wobble *anchor = create(48000);
    retro_wobble_transport anchor_t = {.layers = 3, .note_period = {.25f, .03125f}, .numerator = .5};
    assert(retro_wobble_set_transport(anchor, &anchor_t));
    retro_wobble_process(anchor, left, right, a[0], a[1], 128);
    const unsigned at[] = {64, 79, 101, 127};
    const float native_left[] = {.14668983221054077f, .446799099445343f, .3644791841506958f, .37665462493896484f};
    const float native_right[] = {.048990461975336075f, .1452745497226715f, .1666145920753479f, .03207731246948242f};
    for (unsigned i = 0; i < 4; ++i) {
        assert(fabsf(a[0][at[i]] - native_left[i]) < 1e-6f);
        assert(fabsf(a[1][at[i]] - native_right[i]) < 1e-6f);
    }
    retro_wobble_destroy(anchor);
    /* Sync and latency must have an audible effect, not merely valid output. */
    retro_wobble *x = create(48000), *y = create(48000);
    retro_wobble_transport t = {.layers = 3, .note_period = {.25f, .03125f}, .numerator = .5};
    assert(retro_wobble_set_transport(x, &t));
    t.latency_samples = 4096;
    assert(retro_wobble_set_transport(y, &t));
    render(x, a, 0); render(y, b, 0);
    assert(memcmp(a, b, sizeof(a)) != 0);
    retro_wobble_destroy(x); retro_wobble_destroy(y);
    return 0;
}
