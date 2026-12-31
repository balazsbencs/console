#include "air_pressure.h"
#include "bitcolor.h"
#include "codec_channel_v2.h"
#include "codec_glitch_v2.h"
#include "codec_lossy_v2.h"
#include "curves.h"
#include "dist_oversampling.h"
#include "dist_v2_tube.h"
#include "echo_grain_v2.h"
#include "echo_throw_v2.h"
#include "gain.h"
#include "graph_wake.h"
#include "magnetic_v2.h"
#include "master_clip.h"
#include "master_compressor_v2.h"
#include "master_dynamics_v2.h"
#include "master_echo.h"
#include "master_eq.h"
#include "master_loudness_v2.h"
#include "master_match_v2.h"
#include "master_maximizer_v2.h"
#include "noise_supplier_v2.h"
#include "noise_tone.h"
#include "noisegen.h"
#include "patchbay.h"
#include "peak_eq.h"
#include "space.h"
#include "stereo_width.h"
#include "tape_compand.h"
#include "tape_play.h"
#include "tone_convolution.h"
#include "varispeed.h"
#include "wobble.h"
#include "wobble_flux_v2.h"
#include "wobble_focus.h"
#include "wobble_slot.h"
#include "wobble_smooth.h"
#include <assert.h>
#include <math.h>
#include <stdlib.h>
#include <string.h>

static unsigned dummy_read(const void *ctx, uint32_t frame, unsigned count, float *l, float *r) {
    (void)ctx;
    (void)frame;
    for (unsigned i = 0; i < count; ++i) {
        l[i] = 0.25f;
        if (r) r[i] = -0.25f;
    }
    return count;
}

int main(void) {
    /* 1. rs_master_echo_native_return guard when native_grain_mode == false,
     *    grain voice clamping, and negative delay under large Codec latency. */
    {
        rs_master_echo echo = {0};
        assert(!rs_master_echo_prepare(&echo, 0.0f));
        assert(!rs_master_echo_prepare(&echo, NAN));
        assert(!rs_master_echo_prepare(&echo, 1e12f));
        assert(rs_master_echo_prepare(&echo, 48000.0f));
        float l = 0.5f, r = -0.5f;
        /* Must safely no-op (no heap OOB) when native_grain_mode == false. */
        rs_master_echo_native_return(&echo, 1.5f, &l, &r);
        assert(l == 0.5f && r == -0.5f);
        free(echo.line);
        echo = (rs_master_echo){.native_grain_mode = true, .extra_loop_latency = 4096};
        assert(rs_master_echo_prepare(&echo, 48000.0f));
        rs_master_echo_params ep = {
            .enabled = true, .amount = 0.5f, .feedback = 0.4f,
            .time_l = 0.01f, .time_r = 0.01f, .width = 1.5f,
            .grains = 5.0f, .high = -100.0f, .low = -50.0f,
            .throw_gate = true
        };
        float bl[64], br[64];
        for (unsigned i = 0; i < 64; ++i) { bl[i] = 0.2f; br[i] = -0.2f; }
        rs_master_echo_process(&echo, &ep, NULL, rs_master_compressor_map(0.5f), 120.0, bl, br, 64);
        for (unsigned i = 0; i < 64; ++i) assert(isfinite(bl[i]) && isfinite(br[i]));
        free(echo.line);
    }

    /* 2. rs_dist_delay_process shrinking/excessive latency & oversampling bounds. */
    {
        rs_dist_delay d = {0};
        float l[64] = {0}, r[64] = {0};
        d.cursor = 6;
        rs_dist_delay_process(&d, 4, l, r, 64);
        assert(d.cursor < 4);
        rs_dist_delay_process(&d, 999, l, r, 64);
        rs_dist_oversampling os = {0};
        float buf[2][RS_DIST_BLOCK * RS_DIST_MAX_FACTOR];
        rs_dist_oversampling_up(&os, l, r, buf, 64);
        rs_dist_oversampling_down(&os, buf, l, r, 64);
        assert(rs_dist_v2_tube_latency(NULL) == 0);
        rs_dist_v2_tube_bypass(NULL, l, r, 64);
    }

    /* 3. Codec channel prime fft_size 64/128, zero seed, freeze_probability == 1.0,
     *    lossy high-rate floor_energy, and glitch edge cases. */
    {
        rs_codec_channel_v2 *ch64 = rs_codec_channel_v2_create(64, 48000.0f, 0);
        assert(ch64);
        assert(rs_codec_channel_v2_prime(ch64, 0, 0) == 0);
        rs_codec_channel_params_v2 cp = {
            .envelope_smoothing = 0.8f, .formant_factor = 1.0f, .formant_exponent = 1.0f,
            .lossy_enable = 1, .freeze_enable = 1, .freeze_probability = 1.0f,
            .freeze_length = 0.5f, .soft_filter = 1, .soft_max_normalized = 0.49f,
            .lossy = {.rate = 48000.0f, .threshold_db = -12.0f, .low_hz = 20.0f, .high_hz = 20000.0f}
        };
        assert(rs_codec_channel_v2_set(ch64, &cp));
        float buf[128] = {0};
        buf[0] = NAN; buf[1] = INFINITY; buf[2] = 0.5f;
        rs_codec_channel_v2_process(ch64, buf, 128);
        for (unsigned i = 0; i < 128; ++i) assert(isfinite(buf[i]));
        rs_codec_channel_v2_destroy(ch64);

        /* High sample rate uncapped tables with quantization must not produce NaN. */
        rs_codec_band_v2 bands[256];
        rs_codec_mask_range_v2 ranges[256];
        rs_codec_mask_v2 *masks = calloc(65536, sizeof(*masks));
        size_t nb = 0, nm = 0;
        assert(rs_codec_lossy_v2_tables(192000.0f, 1024, 512, bands, 256, &nb, ranges, masks, 65536, &nm));
        float spec[1024], phase[512];
        for (size_t i = 0; i < 1024; ++i) spec[i] = 0.1f;
        for (size_t i = 0; i < 512; ++i) phase[i] = 0.0f;
        rs_codec_lossy_params_v2 lp = {
            .rate = 192000.0f, .threshold_db = -12.0f, .quantize_levels = 8,
            .low_hz = 20.0f, .high_hz = 96000.0f
        };
        assert(rs_codec_lossy_v2_process(spec, 1024, bands, nb, ranges, masks, nm, phase, &lp));
        for (size_t i = 0; i < 1024; ++i) assert(isfinite(spec[i]));
        free(masks);

        /* Glitch seed(-1) must be nonzero; prepare(packet_ms=0) must be accepted by set(). */
        assert(rs_codec_glitch_seed_v2(-1) != 0);
        rs_codec_glitch_params_v2 gp = {0};
        assert(rs_codec_glitch_prepare_v2(&gp, 48000.0f, 0.0f, 4096));
        gp.amount = 1.0f; gp.mix = 1.0f; gp.variance = 100.0f;
        rs_codec_glitch_audio_v2 *ga = rs_codec_glitch_audio_v2_create(4096, 0, 0);
        assert(ga && rs_codec_glitch_audio_v2_set(ga, &gp));
        float gl[64] = {0.2f}, gr[64] = {-0.2f};
        rs_codec_glitch_audio_v2_process(ga, gl, gr, 64);
        for (unsigned i = 0; i < 64; ++i) assert(isfinite(gl[i]) && isfinite(gr[i]));
        rs_codec_glitch_audio_v2_destroy(ga);
    }

    /* 4. Magnetic v2 SVF stability when min_hz > rate * 0.45f (e.g. 44.1kHz, min_hz=20kHz). */
    {
        rs_magnetic_v2 *m = rs_magnetic_v2_create();
        assert(m && rs_magnetic_v2_prepare(m, 44100.0f));
        rs_magnetic_v2_params mp = rs_magnetic_v2_defaults();
        mp.enabled = 1.0f; mp.depth = 0.8f; mp.filter_xfade = 1.0f;
        mp.min_hz = 20000.0f; mp.q = 0.25f;
        assert(rs_magnetic_v2_set(m, &mp));
        float ml[128], mr[128];
        for (unsigned i = 0; i < 128; ++i) { ml[i] = 0.5f; mr[i] = -0.5f; }
        ml[0] = NAN;
        assert(rs_magnetic_v2_process(m, ml, mr, 128, 1));
        for (unsigned i = 0; i < 128; ++i) assert(isfinite(ml[i]) && isfinite(mr[i]));
        rs_magnetic_v2_destroy(m);
    }

    /* 5. Wobble Slot warp == 1.0f clamping into waveform setter & Wobble NULL buffer guard & ring size. */
    {
        rs_wobble_slot *ws = rs_wobble_slot_create();
        assert(ws && rs_wobble_slot_prepare(ws, 48000.0f, 0));
        rs_wobble_slot_params wp = rs_wobble_slot_defaults();
        wp.controls.amount = 0.5f;
        wp.controls.warp = 1.0f;
        wp.waveform = 1;
        assert(rs_wobble_slot_set(ws, &wp));
        rs_wobble_slot_reset(ws);
        float wl[64], wr[64];
        for (unsigned i = 0; i < 64; ++i) { wl[i] = 0.25f; wr[i] = -0.25f; }
        assert(rs_wobble_slot_process_batch64(ws, wl, wr, 1) >= 0);
        for (unsigned i = 0; i < 64; ++i) assert(isfinite(wl[i]) && isfinite(wr[i]));
        rs_wobble_slot_destroy(ws);
        retro_wobble *w = retro_wobble_create();
        assert(w && retro_wobble_prepare(w, 51150.0f));
        retro_wobble_process(w, NULL, NULL, NULL, NULL, 64);
        retro_wobble_destroy(w);
    }

    /* 6. Peak EQ < 6400 Hz, Master EQ unprepared Mid EQ, PatchBay ms == 0,
     *    Master Compressor / Maximizer / Match / Loudness edge cases. */
    {
        rs_peak_eq pe = {0};
        assert(rs_peak_eq_set(&pe, 1000.0f, 0.707f, 6.0f));
        assert(rs_peak_eq_prepare(&pe, 2000.0f));
        float pel[64] = {0.25f}, per[64] = {-0.25f};
        rs_peak_eq_process(&pe, pel, per, 64);
        assert(rs_peak_eq_set(&pe, 1000.0f, 0.707f, 0.0f));
        rs_peak_eq_process(&pe, pel, per, 64);
        for (unsigned i = 0; i < 64; ++i) assert(isfinite(pel[i]) && isfinite(per[i]));

        rs_master_eq me = {0};
        assert(rs_master_eq_prepare(&me, 48000.0f));
        assert(me.mid.rate == 48000.0f);
        rs_tone_convolution_clear(&me.convolution);

        rs_patchbay_transition pb;
        assert(rs_patchbay_prepare(&pb, 48000.0f, 0.0f, 12345));
        assert(rs_patchbay_request(&pb, 54321));
        float g[64];
        rs_patchbay_gains(&pb, g);
        for (unsigned i = 0; i < 64; ++i) assert(isfinite(g[i]));

        rs_master_compressor_v2_detector det = {0};
        rs_master_compressor_v2_detector_plan dp = {.low_feed = {1, 1}, .high_feed = {1, 1}, .saturation = 0.0f};
        assert(isfinite(rs_master_compressor_v2_detect(&det, &dp, 0.5f, -0.5f)));

        rs_master_maximizer_v2_params mxp = {0};
        assert(!rs_master_maximizer_v2_plan(&mxp, 48000.0f, 0.0f, 0.0f));
        assert(!rs_master_maximizer_v2_plan(&mxp, 48000.0f, 500.0f, 1000.0f));

        rs_master_match_v2 mm;
        rs_master_match_v2_init(&mm);
        rs_master_match_v2_presence(&mm, -1.0, 1.0);
        assert(mm.gated && !mm.has_measurement);
        rs_master_match_v2_presence(&mm, NAN, 2.0);
        assert(mm.gated && !mm.has_measurement);

        rs_master_loudness_v2 ml;
        assert(rs_master_loudness_v2_prepare(&ml, 48000.0f, 2, 3.0f, 4.0f));
        float act = 0.0f;
        assert(rs_master_loudness_v2_block(&ml, NULL, &act, 3.0f) == -70.0f);
    }

    /* 7. Varispeed, Noise Supplier count==0, Tape Compand drive==0, Tape Play alpha==1,
     *    Curves NaN, NoiseGen chaos==1.0, Graph Wake NaN. */
    {
        rs_varispeed vs = {0};
        assert(!rs_varispeed_prepare(&vs, 0.0f));
        assert(!rs_varispeed_prepare(&vs, 1e12f));
        assert(rs_varispeed_prepare(&vs, 48000.0f));
        float vl[64] = {0.3f}, vr[64] = {-0.3f};
        rs_varispeed_process(&vs, 1, -1.0f, 1.0f, 0.0, vl, vr, 64);
        for (unsigned i = 0; i < 64; ++i) assert(isfinite(vl[i]) && isfinite(vr[i]));
        free(vs.history);

        rs_noise_supplier_v2 ns;
        assert(rs_noise_supplier_v2_prepare(&ns, 48000.0, 48000.0f, 1.0, 1024, 1, dummy_read, NULL));
        float nl[64], nr[64];
        assert(rs_noise_supplier_v2_process(&ns, 0, nl, nr) == 0);

        rs_tape_compand tc = {0};
        assert(rs_tape_compand_reset(&tc, 48000.0f, 0.5f, 0.0f));
        float tl[2][4] = {{0.5f, 0.5f, 0.5f, 0.5f}, {0.5f, 0.5f, 0.5f, 0.5f}};
        float th[2][4] = {{0.5f, 0.5f, 0.5f, 0.5f}, {0.5f, 0.5f, 0.5f, 0.5f}};
        float *pl[2] = {tl[0], tl[1]}, *ph[2] = {th[0], th[1]};
        rs_tape_compress(&tc, 0.0f, pl, ph, 4);
        for (unsigned i = 0; i < 4; ++i) assert(isfinite(tl[0][i]) && isfinite(th[0][i]));

        rs_tape_play tp;
        rs_tape_play_controls tpc = {.drive = 0.0, .width = 0.5, .saturation = 0.5};
        assert(!rs_tape_play_reset(&tp, &tpc, 0.5));
        tpc.drive = 1.0;
        assert(!rs_tape_play_reset(&tp, &tpc, 1.5));

        assert(retro_log_normalize(NAN, 20.0f, 20000.0f) == 0.0f);
        assert(retro_log_normalize(-5.0f, 20.0f, 20000.0f) == 0.0f);

        rs_noisegen ng;
        rs_noisegen_reset(&ng, 1);
        rs_noisegen_set_params_v2(&ng, 1.0f, 1.0f, 0.5f, 0.5f, true, 750.0f);
        for (unsigned i = 0; i < 1024; ++i) assert(isfinite(rs_noisegen_get_value(&ng)));

        rs_graph_gain_conn gc;
        assert(rs_graph_gain_conn_prepare(&gc, 48000.0f, 1));
        float gl[64] = {1.0f}, gr[64] = {1.0f};
        assert(rs_graph_gain_conn_process64(&gc, NAN, 1.0f, gl, gr) == 0.0f);
        assert(rs_graph_gain_conn_process64(&gc, 1.0f, 1.0f, gl, gr) == 1.0f);
    }

    return 0;
}
