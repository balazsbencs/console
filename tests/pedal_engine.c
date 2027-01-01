#include "pedal_engine.h"
#include <clap/clap.h>

#include <assert.h>
#include <dlfcn.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static void fill_sine(float *l, float *r, size_t n, float rate) {
    for (size_t i = 0; i < n; ++i) {
        l[i] = 0.25f * sinf(6.2831853f * 220.0f * (float)i / rate);
        r[i] = 0.25f * sinf(6.2831853f * 330.0f * (float)i / rate);
    }
}

static float rms_stereo(const float *l, const float *r, size_t n) {
    double sum = 0.0;
    for (size_t i = 0; i < n; ++i) {
        assert(isfinite(l[i]) && isfinite(r[i]));
        sum += (double)l[i] * (double)l[i] + (double)r[i] * (double)r[i];
    }
    return (float)sqrt(sum / (double)(2 * n));
}

static void test_dsp_modes(void) {
    const float rate = 48000.0f;
    enum { N = 1024 };
    float in_l[N], in_r[N], out_l[N], out_r[N];
    fill_sine(in_l, in_r, N, rate);

    rs_pedal_engine *e = rs_pedal_create();
    assert(e != NULL);
    assert(rs_pedal_prepare(e, rate, true));

    /* Test bypass */
    rs_pedal_params p = rs_pedal_defaults();
    p.bypass = true;
    assert(rs_pedal_set(e, &p));
    rs_pedal_process(e, in_l, in_r, out_l, out_r, N);
    for (size_t i = 0; i < N; ++i) {
        assert(out_l[i] == in_l[i] && out_r[i] == in_r[i]);
    }
    p.bypass = false;

    /* Test all 4 slots x 5 algorithms */
    for (unsigned m = 1; m < RS_PEDAL_CHAR_COUNT; ++m) {
        p = rs_pedal_defaults();
        p.char_mode = m; p.char_amount = 0.7f;
        p.move_mode = 0; p.diff_mode = 0; p.text_mode = 0;
        assert(rs_pedal_set(e, &p));
        rs_pedal_process(e, in_l, in_r, out_l, out_r, N);
        assert(rms_stereo(out_l, out_r, N) > 0.01f);
    }
    for (unsigned m = 1; m < RS_PEDAL_MOVE_COUNT; ++m) {
        p = rs_pedal_defaults();
        p.char_mode = 0; p.move_mode = m; p.move_amount = 0.7f;
        p.diff_mode = 0; p.text_mode = 0;
        assert(rs_pedal_set(e, &p));
        rs_pedal_process(e, in_l, in_r, out_l, out_r, N);
        assert(rms_stereo(out_l, out_r, N) > 0.01f);
    }
    for (unsigned m = 1; m < RS_PEDAL_DIFF_COUNT; ++m) {
        p = rs_pedal_defaults();
        p.char_mode = 0; p.move_mode = 0; p.diff_mode = m; p.diff_amount = 0.6f;
        p.text_mode = 0;
        assert(rs_pedal_set(e, &p));
        rs_pedal_process(e, in_l, in_r, out_l, out_r, N);
        assert(rms_stereo(out_l, out_r, N) > 0.01f);
    }
    for (unsigned m = 1; m < RS_PEDAL_TEXT_COUNT; ++m) {
        const float corners[3] = {0.0f, 0.5f, 1.0f};
        for (int c = 0; c < 3; ++c) {
            p = rs_pedal_defaults();
            p.char_mode = 0; p.move_mode = 0; p.diff_mode = 0;
            p.text_mode = m;
            p.text_amount = corners[c];
            p.text_alt = corners[2 - c];
            p.drift = corners[c];
            assert(rs_pedal_set(e, &p));
            rs_pedal_process(e, in_l, in_r, out_l, out_r, N);
            assert(rms_stereo(out_l, out_r, N) > 0.005f);
        }
    }

    /* Test all 24 reorderings + Capture freeze */
    p = rs_pedal_defaults();
    for (unsigned ord = 0; ord < RS_PEDAL_ORDER_COUNT; ++ord) {
        p.chain_order = ord;
        assert(rs_pedal_set(e, &p));
        rs_pedal_process(e, in_l, in_r, out_l, out_r, 256);
        assert(rms_stereo(out_l, out_r, 256) > 0.005f);
    }

    /* Feed audio, then engage capture with silent input and verify frozen audio continues */
    rs_pedal_reset(e);
    p = rs_pedal_defaults();
    p.char_mode = 0; p.move_mode = 0; p.diff_mode = 0; p.text_mode = 0;
    p.echo_time = 0.0f; /* ~0.25s capture loop */
    assert(rs_pedal_set(e, &p));
    for (int k = 0; k < 20; ++k) {
        rs_pedal_process(e, in_l, in_r, out_l, out_r, N);
    }
    float zero[N] = {0};
    p.capture = true;
    assert(rs_pedal_set(e, &p));
    rs_pedal_process(e, zero, zero, out_l, out_r, N);
    assert(rms_stereo(out_l, out_r, N) > 0.05f);

    rs_pedal_destroy(e);
}

static const void *CLAP_ABI host_get_ext(const clap_host_t *h, const char *id) {
    (void)h; (void)id; return NULL;
}
static void CLAP_ABI host_noop(const clap_host_t *h) { (void)h; }

static void test_clap_host(const char *path) {
    void *lib = dlopen(path, RTLD_NOW | RTLD_LOCAL);
    assert(lib != NULL);
    const clap_plugin_entry_t *entry = (const clap_plugin_entry_t *)dlsym(lib, "clap_entry");
    assert(entry != NULL);
    assert(entry->init(path));

    const clap_plugin_factory_t *factory =
        (const clap_plugin_factory_t *)entry->get_factory(CLAP_PLUGIN_FACTORY_ID);
    assert(factory && factory->get_plugin_count(factory) == 1);
    const clap_plugin_descriptor_t *desc = factory->get_plugin_descriptor(factory, 0);
    assert(desc && strcmp(desc->id, "local.retro-study.pedal") == 0);

    clap_host_t host = {
        .clap_version = CLAP_VERSION_INIT,
        .name = "pedal-test",
        .vendor = "test",
        .url = "",
        .version = "1",
        .get_extension = host_get_ext,
        .request_restart = host_noop,
        .request_process = host_noop,
        .request_callback = host_noop,
    };

    const clap_plugin_t *plug = factory->create_plugin(factory, &host, desc->id);
    assert(plug && plug->init(plug));

    const clap_plugin_params_t *params =
        (const clap_plugin_params_t *)plug->get_extension(plug, CLAP_EXT_PARAMS);
    assert(params && params->count(plug) == 27);
    char buf[64];
    assert(params->value_to_text(plug, 2004, 12.0, buf, sizeof(buf)));
    assert(strcmp(buf, "Diff>Char>Move>Text") == 0);

    assert(plug->activate(plug, 48000.0, 64, 512));
    assert(plug->start_processing(plug));

    float in_l[256], in_r[256], out_l[256], out_r[256];
    fill_sine(in_l, in_r, 256, 48000.0f);
    float *in_ptrs[2] = {in_l, in_r};
    float *out_ptrs[2] = {out_l, out_r};
    clap_audio_buffer_t in_buf = {.data32 = in_ptrs, .channel_count = 2};
    clap_audio_buffer_t out_buf = {.data32 = out_ptrs, .channel_count = 2};
    clap_process_t proc = {
        .steady_time = 0,
        .frames_count = 256,
        .audio_inputs = &in_buf,
        .audio_outputs = &out_buf,
        .audio_inputs_count = 1,
        .audio_outputs_count = 1,
    };
    assert(plug->process(plug, &proc) == CLAP_PROCESS_CONTINUE);
    assert(rms_stereo(out_l, out_r, 256) > 0.01f);

    plug->stop_processing(plug);
    plug->deactivate(plug);
    plug->destroy(plug);
    entry->deinit();
    dlclose(lib);
}

int main(int argc, char **argv) {
    test_dsp_modes();
    if (argc > 1) {
        test_clap_host(argv[1]);
    }
    printf("pedal_engine_test: PASS\n");
    return 0;
}
