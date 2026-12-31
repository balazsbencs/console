#include <clap/clap.h>
#include "dist_v2_tube.h"
#include "master_dynamics.h"
#include "master_echo.h"
#include "space.h"
#include "tone_convolution.h"
#include <stdlib.h>

#include <assert.h>
#include <dlfcn.h>
#include <math.h>
#include <stdio.h>
#include <string.h>

enum { FRAMES = 256 };

typedef struct {
    unsigned restarts, latency_changes;
} host_calls;

static void CLAP_ABI latency_changed(const clap_host_t *host) {
    host_calls *calls = host->host_data;
    ++calls->latency_changes;
}
static const void *CLAP_ABI extension(const clap_host_t *host, const char *id) {
    (void)host;
    static const clap_host_latency_t latency = {latency_changed};
    return !strcmp(id, CLAP_EXT_LATENCY) ? &latency : NULL;
}
static void CLAP_ABI request(const clap_host_t *host) { (void)host; }
static void CLAP_ABI restart(const clap_host_t *host) {
    host_calls *calls = host->host_data;
    ++calls->restarts;
}

static uint32_t CLAP_ABI count(const clap_input_events_t *events) {
    (void)events;
    return 3;
}
static uint32_t CLAP_ABI count_one(const clap_input_events_t *events) {
    (void)events;
    return 1;
}

static const clap_event_header_t *CLAP_ABI event_at(const clap_input_events_t *events, uint32_t i) {
    const clap_event_param_value_t *values = events->ctx;
    return &values[i].header;
}

typedef struct {
    uint8_t bytes[628];
    size_t size, offset;
} state_buffer;

static int64_t CLAP_ABI write_state(const clap_ostream_t *stream, const void *bytes, uint64_t count) {
    state_buffer *buffer = stream->ctx;
    if (count > sizeof(buffer->bytes) - buffer->size)
        return -1;
    memcpy(buffer->bytes + buffer->size, bytes, (size_t)count);
    buffer->size += (size_t)count;
    return (int64_t)count;
}

static int64_t CLAP_ABI read_state(const clap_istream_t *stream, void *bytes, uint64_t count) {
    state_buffer *buffer = stream->ctx;
    size_t remaining = buffer->size - buffer->offset;
    size_t copy = count < remaining ? (size_t)count : remaining;
    memcpy(bytes, buffer->bytes + buffer->offset, copy);
    buffer->offset += copy;
    return (int64_t)copy;
}

static void check_host_partitions(const clap_plugin_t *plugin, const clap_plugin_params_t *params, double rate, unsigned model, unsigned os) {
    enum { length = 2053, max_block = 2048, automation_sample = 193 };
    const unsigned partitions[] = {max_block, max_block, 1024, 512, 127, 65, 64, 63, 17, 1};
    const unsigned partition_count = sizeof(partitions) / sizeof(*partitions);
    const unsigned mixed_partitions[] = {17, 63, 1, 127, 65, 512, 64, 1024};
    const unsigned mixed_count = sizeof(mixed_partitions) / sizeof(*mixed_partitions);
    float source[2][length], output[2][length], reference[2][length];
    for (unsigned i = 0; i < length; ++i) {
        source[0][i] = .7f * sinf(.113f * i);
        source[1][i] = .6f * cosf(.073f * i);
    }

    clap_event_param_value_t magnitude = {
        .header = {sizeof(magnitude), 0, CLAP_CORE_EVENT_SPACE_ID, CLAP_EVENT_PARAM_VALUE, 0},
        .param_id = 7007, .note_id = -1, .port_index = -1, .channel = -1, .key = -1,
    };
    const clap_input_events_t events = {.ctx = &magnitude, .size = count_one, .get = event_at};
    for (unsigned pass = 0; pass <= partition_count; ++pass) {
        const bool mixed = pass == partition_count;
        magnitude.header.time = 0;
        magnitude.value = 1;
        params->flush(plugin, &events, NULL);
        plugin->reset(plugin);
        for (unsigned offset = 0, block = 0; offset < length; ++block) {
            unsigned n = mixed ? mixed_partitions[block % mixed_count] : partitions[pass];
            if (n > length - offset)
                n = length - offset;
            const bool automation_due = offset <= automation_sample && automation_sample - offset < n;
            if (automation_due) {
                magnitude.header.time = automation_sample - offset;
                magnitude.value = .44;
            }
            float *in[] = {source[0] + offset, source[1] + offset};
            float *out[] = {output[0] + offset, output[1] + offset};
            clap_audio_buffer_t input = {.data32 = in, .channel_count = 2};
            clap_audio_buffer_t sink = {.data32 = out, .channel_count = 2};
            const clap_event_transport_t transport = {
                .flags = CLAP_TRANSPORT_HAS_TEMPO | CLAP_TRANSPORT_HAS_BEATS_TIMELINE | CLAP_TRANSPORT_IS_PLAYING,
                .song_pos_beats = (clap_beattime)llround((.25 + (offset - 126.75) * 2 / rate) * CLAP_BEATTIME_FACTOR),
                .tempo = 120,
            };
            const clap_process_t process = {
                .steady_time = offset, .frames_count = n, .audio_inputs = &input, .audio_outputs = &sink,
                .transport = &transport,
                .audio_inputs_count = 1, .audio_outputs_count = 1, .in_events = automation_due ? &events : NULL,
            };
            assert(plugin->process(plugin, &process) == CLAP_PROCESS_CONTINUE);
            offset += n;
        }
        if (pass == 0) {
            assert(memcmp(source, output, sizeof(source)) != 0);
            for (unsigned i = 0; i < length; ++i)
                assert(isfinite(output[0][i]) && isfinite(output[1][i]));
            memcpy(reference, output, sizeof(reference));
        } else if (memcmp(reference, output, sizeof(reference)) != 0) {
            for (unsigned i = 0; i < length; ++i) {
                if (reference[0][i] != output[0][i] || reference[1][i] != output[1][i]) {
                    fprintf(stderr, "Partition mismatch at rate %.0f, character %u, OS %u, pass %u, sample %u: %a %a / %a %a\n",
                            rate, model, os, pass, i, reference[0][i], output[0][i], reference[1][i], output[1][i]);
                    break;
                }
            }
            assert(0 && "Distort output differs after reset or across host callback partitions");
        }
    }
}

static void set_parameter(const clap_plugin_t *plugin, clap_id id, double value) {
    const clap_plugin_params_t *params = plugin->get_extension(plugin, CLAP_EXT_PARAMS);
    clap_event_param_value_t event = {
        .header = {sizeof(event), 0, CLAP_CORE_EVENT_SPACE_ID, CLAP_EVENT_PARAM_VALUE, 0},
        .param_id = id, .value = value, .note_id = -1, .port_index = -1, .channel = -1, .key = -1,
    };
    const clap_input_events_t events = {.ctx = &event, .size = count_one, .get = event_at};
    params->flush(plugin, &events, NULL);
}

static void check_master_dynamics(void) {
    rs_loudness_match meter;
    rs_loudness_prepare(&meter, 48000);
    float db;
    assert(!rs_loudness_target(&meter, 1, 0, &db));
    for (unsigned i = 0; i < 2048; ++i) {
        const float input = .6f * cosf(.17f * i);
        rs_loudness_process(&meter, input, input, .5f * input, .5f * input);
    }
    assert(rs_loudness_target(&meter, 1, 0, &db) && fabsf(db - 6.0206f) < .02f);
    const float measured = db;
    for (unsigned i = 0; i < 144000; ++i)
        rs_loudness_process(&meter, 0, 0, 0, 0);
    assert(meter.gated && rs_loudness_target(&meter, 1, 0, &db));
    assert(fabsf(db - measured) < .02f);

    rs_master_compressor comp;
    rs_master_compressor_prepare(&comp, 48000);
    const rs_master_compressor_targets compress = rs_master_compressor_map(1);
    float left = 1, right = 1;
    rs_master_compressor_process(&comp, compress, &left, &right, 1);
    assert(left == right && left <= compress.ceiling + 1e-6f);
}

static void check_convolution(void) {
    rs_tone_convolution conv = {0};
    assert(rs_tone_convolution_prepare(&conv, 48000));
    float positive[FRAMES] = {1}, negative[FRAMES] = {1}, right[FRAMES] = {0};
    rs_tone_convolution_process(&conv, 2, 1, positive, right, FRAMES);
    rs_tone_convolution_reset(&conv);
    rs_tone_convolution_process(&conv, 2, -1, negative, right, FRAMES);
    assert(fabsf(positive[0] + negative[0] - 1) < 1e-6f);
    assert(positive[0] != 0 && positive[0] != 1);
    for (unsigned i = 1; i < FRAMES; ++i)
        assert(positive[i] == -negative[i]);
    rs_tone_convolution_clear(&conv);
}

static void check_native_grain_fixture(void) {
    rs_master_echo echo = {0};
    rs_dist_v2_tube *loop = rs_dist_v2_tube_create();
    assert(loop && rs_dist_v2_tube_prepare(loop, 48000));
    assert(rs_master_echo_prepare(&echo, 48000));
    rs_master_echo_params params = {
        .enabled = true, .time_l = .25f, .time_r = .25f, .width = 1,
        .low = 20, .high = 20000, .grains = .05f, .invert = true,
    };
    float left[528] = {0}, right[528] = {0};
    const rs_master_compressor_targets compress = rs_master_compressor_map(0);
    rs_master_echo_process(&echo, &params, loop, compress, 120, left, right, 527);
    assert(echo.grains[0].phase_step == 0);
    rs_master_echo_process(&echo, &params, loop, compress, 120, left + 527, right + 527, 1);
    /* Observed from the isolated x86_64 scheduler with the same settings. */
    assert(fabsf(echo.grains[0].offset - -6643.48828125f) < .002f);
    assert(fabsf(1 / (echo.grains[0].phase_step * 48000) - .5515946746f) < 1e-6f);
    assert(fabsf(echo.grains[0].pan - .5930860043f) < 1e-6f);
    echo.filled = echo.capacity - 1;
    for (size_t i = 0; i < echo.capacity * 2; ++i)
        echo.line[i] = .25f;
    params.amount = 1;
    for (unsigned block = 0; block < 25; ++block) {
        for (unsigned i = 0; i < 528; ++i)
            left[i] = right[i] = .25f;
        rs_master_echo_process(&echo, &params, loop, compress, 120, left, right, 528);
    }
    const float cloud_l = .25f + (left[527] - .25f) / echo.grain_mix;
    const float cloud_r = .25f + (right[527] - .25f) / echo.grain_mix;
    assert(fabsf(cloud_l - .10172849f) < 1e-5f && fabsf(cloud_r - .39827147f) < 1e-5f);
    rs_dist_v2_tube_destroy(loop);
    free(echo.line);
}

static void check_echo(const clap_plugin_t *plugin) {
    set_parameter(plugin, 7025, 0);
    set_parameter(plugin, 7030, 1);
    set_parameter(plugin, 7031, 1);
    set_parameter(plugin, 7032, .5);
    set_parameter(plugin, 7033, .004);
    set_parameter(plugin, 7035, 0);
    assert(plugin->activate(plugin, 48000, 1, FRAMES));
    assert(plugin->start_processing(plugin));
    float left[FRAMES] = {.5f}, right[FRAMES] = {0};
    float *buffers[] = {left, right};
    clap_audio_buffer_t stereo = {.data32 = buffers, .channel_count = 2};
    const clap_process_t process = {
        .frames_count = FRAMES, .audio_inputs = &stereo, .audio_outputs = &stereo,
        .audio_inputs_count = 1, .audio_outputs_count = 1,
    };
    assert(plugin->process(plugin, &process) == CLAP_PROCESS_CONTINUE);
    for (unsigned i = 0; i < 191; ++i)
        assert(left[i] == 0 && right[i] == 0);
    assert(fabsf(left[192] - .5f) < 1e-5f && right[192] == 0);
    memset(left, 0, sizeof(left));
    assert(plugin->process(plugin, &process) == CLAP_PROCESS_CONTINUE);
    assert(fabsf(left[128] - .25f) < 1e-5f && right[128] == 0);

    /* A silent Echo still records. A throw must discard that earlier send. */
    set_parameter(plugin, 7031, 0);
    plugin->reset(plugin);
    memset(left, 0, sizeof(left));
    left[240] = .5f;
    assert(plugin->process(plugin, &process) == CLAP_PROCESS_CONTINUE);
    assert(left[240] == .5f);
    set_parameter(plugin, 7048, 1);
    memset(left, 0, sizeof(left));
    left[100] = .5f;
    assert(plugin->process(plugin, &process) == CLAP_PROCESS_CONTINUE);
    assert(left[176] == 0 && left[100] == .5f);
    set_parameter(plugin, 7048, 0);
    memset(left, 0, sizeof(left));
    left[120] = .25f;
    assert(plugin->process(plugin, &process) == CLAP_PROCESS_CONTINUE);
    assert(left[36] > .05f && right[36] == 0);
    memset(left, 0, sizeof(left));
    assert(plugin->process(plugin, &process) == CLAP_PROCESS_CONTINUE);
    assert(left[56] > .05f && right[56] == 0);

    /* A full click between two callbacks still flushes the delay lines. */
    set_parameter(plugin, 7049, 1);
    set_parameter(plugin, 7049, 0);
    memset(left, 0, sizeof(left));
    assert(plugin->process(plugin, &process) == CLAP_PROCESS_CONTINUE);
    for (unsigned i = 0; i < FRAMES; ++i)
        assert(left[i] == 0 && right[i] == 0);
    plugin->stop_processing(plugin);
    plugin->deactivate(plugin);

    enum { echo_blocks = 192 };
    float reference[echo_blocks * FRAMES];
    for (unsigned rate = 48000; rate <= 96000; rate *= 2) {
        set_parameter(plugin, 7031, 1);
        set_parameter(plugin, 7033, .035);
        assert(plugin->activate(plugin, rate, 1, FRAMES));
        assert(plugin->start_processing(plugin));
        for (unsigned mode = 0; mode < 6; ++mode) {
            set_parameter(plugin, 7050, mode == 1 ? 1 : 0);
            set_parameter(plugin, 7051, mode >= 2 ? 1 : 0);
            set_parameter(plugin, 7052, mode >= 3 ? 12 : 0);
            set_parameter(plugin, 7053, mode == 4 ? 1 : 0);
            set_parameter(plugin, 7054, mode == 5 ? 1 : 0);
            plugin->reset(plugin);
            double distance = 0;
            for (unsigned b = 0; b < echo_blocks; ++b) {
                for (unsigned i = 0; i < FRAMES; ++i) {
                    const unsigned sample = b * FRAMES + i;
                    left[i] = .25f * sinf(sample * .13f) * cosf(sample * .003f);
                    right[i] = 0;
                }
                assert(plugin->process(plugin, &process) == CLAP_PROCESS_CONTINUE);
                for (unsigned i = 0; i < FRAMES; ++i) {
                    float *expected = &reference[b * FRAMES + i];
                    assert(isfinite(left[i]) && isfinite(right[i]));
                    distance += fabsf(left[i] - (mode ? *expected : 0));
                    if (mode == 0 || mode == 2 || mode == 3)
                        *expected = left[i];
                }
            }
            assert(distance > .01);
        }
        plugin->stop_processing(plugin);
        plugin->deactivate(plugin);
    }
}

static void check_echo_partitions(const clap_plugin_t *plugin) {
    enum { length = 20019, max_block = 1024 };
    const unsigned partitions[] = {1, 17, 63, 64, 65, 127, 512, max_block};
    const double rates[] = {44100, 48000, 96000, 192000};
    const struct { unsigned frame; clap_id id; double value; } changes[] = {
        {1703, 7048, 1}, {1911, 7048, 0}, {5219, 7049, 1},
        {5401, 7049, 0}, {7201, 7031, .7},
        {9101, 7068, 0}, {10003, 7068, 1}, {12013, 7053, 1},
        {13337, 7079, .95}, {15607, 7079, .1},
        {16401, 7069, 0}, {17403, 7069, .7}, {18301, 7003, 1}, {19003, 7003, 0},
    };
    float reference[2][length], render[2][length];
    set_parameter(plugin, 7030, 1);
    set_parameter(plugin, 7032, .65);
    set_parameter(plugin, 7033, .035);
    set_parameter(plugin, 7034, .041);
    set_parameter(plugin, 7035, 0);
    set_parameter(plugin, 7036, 0);
    set_parameter(plugin, 7050, .8);
    set_parameter(plugin, 7051, .7);
    set_parameter(plugin, 7052, 7);
    set_parameter(plugin, 7054, 1);
    set_parameter(plugin, 7068, 1);
    set_parameter(plugin, 7069, .7);
    set_parameter(plugin, 7074, .4);
    set_parameter(plugin, 7078, .5);
    for (unsigned r = 0; r < sizeof(rates) / sizeof(*rates); ++r) {
        assert(plugin->activate(plugin, rates[r], 1, max_block));
        assert(plugin->start_processing(plugin));
        for (unsigned pass = 0; pass < 2; ++pass) {
            set_parameter(plugin, 7031, 0);
            set_parameter(plugin, 7053, 0);
            set_parameter(plugin, 7079, 0);
            plugin->reset(plugin);
            for (unsigned i = 0; i < length; ++i) {
                render[0][i] = .25f * sinf(i * .107f);
                render[1][i] = .19f * cosf(i * .071f);
            }
            unsigned next = 0;
            for (unsigned offset = 0, block = 0; offset < length; ++block) {
                unsigned n = pass ? partitions[block % (sizeof(partitions) / sizeof(*partitions))] : max_block;
                if (n > length - offset)
                    n = length - offset;
                if (next + 1 < sizeof(changes) / sizeof(*changes) && changes[next + 1].frame < offset + n)
                    n = changes[next + 1].frame - offset;
                const bool changed = next < sizeof(changes) / sizeof(*changes) && changes[next].frame < offset + n;
                clap_event_param_value_t event = {0};
                if (changed) {
                    event = (clap_event_param_value_t){
                        .header = {sizeof(event), changes[next].frame - offset, CLAP_CORE_EVENT_SPACE_ID,
                                   CLAP_EVENT_PARAM_VALUE, 0},
                        .param_id = changes[next].id, .value = changes[next].value,
                        .note_id = -1, .port_index = -1, .channel = -1, .key = -1,
                    };
                    ++next;
                }
                const clap_input_events_t events = {.ctx = &event, .size = count_one, .get = event_at};
                float *channels[] = {render[0] + offset, render[1] + offset};
                clap_audio_buffer_t stereo = {.data32 = channels, .channel_count = 2};
                const clap_process_t process = {
                    .steady_time = offset, .frames_count = n, .audio_inputs = &stereo,
                    .audio_outputs = &stereo, .audio_inputs_count = 1, .audio_outputs_count = 1,
                    .in_events = changed ? &events : NULL,
                };
                assert(plugin->process(plugin, &process) == CLAP_PROCESS_CONTINUE);
                offset += n;
            }
            assert(next == sizeof(changes) / sizeof(*changes));
            if (!pass) {
                for (unsigned i = 0; i < length; ++i)
                    assert(isfinite(render[0][i]) && isfinite(render[1][i]));
                memcpy(reference, render, sizeof(reference));
            } else {
                assert(memcmp(reference, render, sizeof(reference)) == 0);
            }
        }
        plugin->stop_processing(plugin);
        plugin->deactivate(plugin);
    }
    set_parameter(plugin, 7068, 0);
    set_parameter(plugin, 7078, 0);
}

static void check_space_stretch(void) {
    retro_space *space = retro_space_create();
    retro_space_params params = retro_space_defaults();
    params.level = 1;
    params.pre_delay_ms = 0;
    params.allpass = 0;
    assert(space && retro_space_set(space, &params));
    assert(!retro_space_set_stretch(space, 0) && !retro_space_set_stretch(space, 2.01f));
    const float rates[] = {44100, 96000};
    const float stretch[] = {.5f, 1, 2};
    for (unsigned r = 0; r < sizeof(rates) / sizeof(*rates); ++r) {
        assert(retro_space_prepare(space, rates[r]));
        unsigned first[3] = {0};
        for (unsigned i = 0; i < 3; ++i) {
            assert(retro_space_set_stretch(space, stretch[i]));
            retro_space_reset(space);
            float left[8192] = {.5f}, right[8192] = {0};
            for (unsigned offset = 0; offset < 8192; offset += 128) {
                retro_space_process(space, left + offset, right + offset, 17);
                retro_space_process(space, left + offset + 17, right + offset + 17, 111);
            }
            for (unsigned n = 1; n < 8192; ++n) {
                assert(isfinite(left[n]) && isfinite(right[n]));
                if (!first[i] && fabsf(left[n]) > 1e-6f)
                    first[i] = n;
            }
            assert(first[i] > 0);
        }
        assert(abs((int)first[1] - 2 * (int)first[0]) <= 3);
        assert(abs((int)first[2] - 2 * (int)first[1]) <= 3);
    }
    retro_space_destroy(space);
}

static void check_space_convolution_partitions(void) {
    enum { length = 4099 };
    const float rates[] = {44100, 96000};
    const unsigned blocks[] = {1, 17, 63, 64, 65, 127, 512};
    float reference[2][length], render[2][length];
    retro_space *space = retro_space_create();
    retro_space_params params = retro_space_defaults();
    params.level = 1;
    params.dual_mono = params.stereo_mode = 1;
    params.pre_delay_ms = 1.7f;
    assert(space && retro_space_set(space, &params));
    for (unsigned r = 0; r < sizeof(rates) / sizeof(*rates); ++r) {
        assert(retro_space_prepare(space, rates[r]));
        assert(retro_space_prepare_convolution(space));
        for (unsigned type = 1; type < RETRO_SPACE_TYPE_COUNT; ++type) {
            assert(retro_space_set_type(space, type));
            assert(retro_space_set_stretch(space, .713f));
            for (unsigned pass = 0; pass < 2; ++pass) {
                retro_space_reset(space);
                for (unsigned n = 0; n < length; ++n) {
                    render[0][n] = .25f * sinf(n * .137f);
                    render[1][n] = .19f * cosf(n * .101f);
                }
                assert(retro_space_set_type(space, type));
                retro_space_reset(space);
                for (unsigned offset = 0, block = 0; offset < length; ++block) {
                    unsigned count = pass ? blocks[block % (sizeof(blocks) / sizeof(*blocks))] : length;
                    if (count > length - offset)
                        count = length - offset;
                    if (offset == 1301)
                        assert(retro_space_set_type(space, type % (RETRO_SPACE_TYPE_COUNT - 1) + 1));
                    if (offset == 2303)
                        assert(retro_space_set_type(space, type));
                    if (offset < 1301 && offset + count > 1301)
                        count = 1301 - offset;
                    if (offset < 2303 && offset + count > 2303)
                        count = 2303 - offset;
                    retro_space_process(space, render[0] + offset, render[1] + offset, count);
                    offset += count;
                }
                if (!pass) {
                    memcpy(reference, render, sizeof(reference));
                    for (unsigned n = 0; n < length; ++n)
                        assert(isfinite(render[0][n]) && isfinite(render[1][n]));
                } else {
                    assert(memcmp(reference, render, sizeof(reference)) == 0);
                }
            }
        }
    }
    retro_space_destroy(space);
}

static void check_space_long_predelay(void) {
    retro_space *space = retro_space_create();
    retro_space_params params = retro_space_defaults();
    params.level = 1;
    params.allpass = 0;
    const unsigned rate = 48000;
    unsigned first[2] = {0};
    for (unsigned pass = 0; pass < 2; ++pass) {
        params.pre_delay_ms = pass ? 300 : 0;
        assert(retro_space_set(space, &params));
        assert(retro_space_prepare(space, rate));
        for (unsigned block = 0; block < 100; ++block) {
            float left[256] = {0}, right[256] = {0};
            if (!block)
                left[0] = .5f;
            retro_space_process(space, left, right, 256);
            for (unsigned i = 0; i < 256; ++i) {
                unsigned n = block * 256 + i;
                if (n && !first[pass] && fabsf(left[i]) > 1e-6f)
                    first[pass] = n;
            }
        }
        assert(first[pass] > 0);
    }
    assert(abs((int)(first[1] - first[0]) - (int)(rate * .3f)) <= 3);
    retro_space_destroy(space);
}

static void check_rack_space(const clap_plugin_t *plugin) {
    set_parameter(plugin, 7025, 0);
    set_parameter(plugin, 7031, 1);
    set_parameter(plugin, 7032, 0);
    set_parameter(plugin, 7033, .004);
    set_parameter(plugin, 7035, 0);
    set_parameter(plugin, 7036, 1);
    set_parameter(plugin, 7050, 0);
    set_parameter(plugin, 7051, 0);
    set_parameter(plugin, 7056, 1);
    assert(plugin->activate(plugin, 48000, 1, FRAMES));
    assert(plugin->start_processing(plugin));
    double unducked = 0;
    double previous_ir = 0;
    const clap_plugin_params_t *space_params = plugin->get_extension(plugin, CLAP_EXT_PARAMS);
    for (unsigned type = 0; type < RETRO_SPACE_TYPE_COUNT; ++type) {
        char label[64];
        double result;
        assert(space_params->value_to_text(plugin, 7067, type, label, sizeof(label)));
        assert(space_params->text_to_value(plugin, 7067, label, &result) && result == type);
    }
    for (unsigned mode = 0; mode < RETRO_SPACE_TYPE_COUNT + 7; ++mode) {
        const bool echo = mode == 2 || mode == 10;
        set_parameter(plugin, 7030, mode == 0 || echo ? 1 : 0);
        set_parameter(plugin, 7055, mode != 0 && !echo ? 1 : 0);
        set_parameter(plugin, 7062, echo ? 1 : 0);
        set_parameter(plugin, 7063, mode == 3 ? 1 : 0);
        set_parameter(plugin, 7064, mode == 4 ? 0 : 1);
        set_parameter(plugin, 7065, mode == 6 ? 1 : 0);
        set_parameter(plugin, 7067, mode >= 7 ? (mode == 10 ? 3 : mode - (mode > 10 ? 7 : 6)) : 0);
        plugin->reset(plugin);
        double tail = 0;
        for (unsigned block = 0; block < 64; ++block) {
            float left[FRAMES] = {0}, right[FRAMES] = {0};
            if (!block)
                left[0] = .5f;
            if (mode == 5 || mode == 6)
                for (unsigned i = 0; i < FRAMES; ++i)
                    left[i] = right[i] = .8f * sinf(.09f * (block * FRAMES + i));
            float *channels[] = {left, right};
            clap_audio_buffer_t stereo = {.data32 = channels, .channel_count = 2};
            const clap_process_t process = {
                .frames_count = FRAMES, .audio_inputs = &stereo, .audio_outputs = &stereo,
                .audio_inputs_count = 1, .audio_outputs_count = 1,
            };
            assert(plugin->process(plugin, &process) == CLAP_PROCESS_CONTINUE);
            if (mode == 0 && !block)
                assert(fabsf(left[192] - .5f) < 1e-5f);
            if (echo && !block)
                for (unsigned i = 0; i < 192; ++i)
                    assert(left[i] == 0 && right[i] == 0);
            if (block > 1 && (mode == 3 || mode == 4))
                for (unsigned i = 0; i < FRAMES; ++i)
                    assert(mode == 3 ? fabsf(left[i]) < 1e-6f : left[i] == right[i]);
            if (block > 1)
                for (unsigned i = 0; i < FRAMES; ++i)
                    tail += fabsf(left[i]) + fabsf(right[i]);
        }
        assert(mode == 0 ? tail == 0 : tail > .001);
        if (mode == 5)
            unducked = tail;
        if (mode == 6)
            assert(tail < unducked * .9);
        if (mode >= 7 && mode <= 9) {
            assert(fabs(tail - previous_ir) > .001);
            previous_ir = tail;
        }
    }
    plugin->stop_processing(plugin);
    plugin->deactivate(plugin);
}

static void check_rack_digital(const clap_plugin_t *plugin, double rate) {
    const clap_plugin_params_t *params = plugin->get_extension(plugin, CLAP_EXT_PARAMS);
    set_parameter(plugin, 7055, 0);
    set_parameter(plugin, 7062, 0);
    set_parameter(plugin, 7030, 0);
    set_parameter(plugin, 7068, 1);
    set_parameter(plugin, 7069, .8);
    set_parameter(plugin, 7070, .7);
    set_parameter(plugin, 7074, .4);
    assert(plugin->activate(plugin, rate, 1, FRAMES));
    assert(plugin->start_processing(plugin));
    float reference[2][4096], main_reference[2][4096], echo_reference[2][4096], render[2][4096];
    for (unsigned pass = 0; pass < 10; ++pass) {
        set_parameter(plugin, 7068, pass < 2 || (pass >= 5 && pass < 8));
        set_parameter(plugin, 7030, pass == 3 || pass == 4 || pass >= 8);
        set_parameter(plugin, 7031, 1);
        set_parameter(plugin, 7035, 0);
        set_parameter(plugin, 7033, .004);
        set_parameter(plugin, 7078, pass == 4 || pass >= 8 ? .8 : 0);
        set_parameter(plugin, 7079, pass >= 6 ? .9 : 0);
        set_parameter(plugin, 7072, pass == 5 ? 1 : 0);
        plugin->reset(plugin);
        for (unsigned n = 0; n < 4096; ++n) {
            render[0][n] = .3f * sinf(n * .137f);
            render[1][n] = .2f * cosf(n * .091f);
        }
        for (unsigned offset = 0; offset < 4096;) {
            unsigned count = pass == 1 || pass == 7 || pass == 9 ? 17 : FRAMES;
            if (count > 4096 - offset) count = 4096 - offset;
            float *channels[] = {render[0] + offset, render[1] + offset};
            clap_audio_buffer_t stereo = {.data32 = channels, .channel_count = 2};
            const clap_process_t process = {
                .frames_count = count, .audio_inputs = &stereo, .audio_outputs = &stereo,
                .audio_inputs_count = 1, .audio_outputs_count = 1,
            };
            assert(plugin->process(plugin, &process) == CLAP_PROCESS_CONTINUE);
            for (unsigned i = 0; i < count; ++i)
                assert(isfinite(channels[0][i]) && isfinite(channels[1][i]));
            offset += count;
        }
        if (!pass)
            memcpy(main_reference, render, sizeof(main_reference));
        if (pass == 5)
            assert(memcmp(main_reference, render, sizeof(main_reference)) != 0);
        if (pass == 4)
            memcpy(echo_reference, render, sizeof(echo_reference));
        if (pass == 8) {
            assert(memcmp(echo_reference, render, sizeof(echo_reference)) != 0);
            memcpy(reference, render, sizeof(reference));
        } else if (pass == 9) {
            assert(memcmp(reference, render, sizeof(reference)) == 0);
        }
        if (pass == 6) {
            assert(memcmp(main_reference, render, sizeof(main_reference)) != 0);
            memcpy(reference, render, sizeof(reference));
        } else if (pass == 7) {
            assert(memcmp(reference, render, sizeof(reference)) == 0);
        }
        if (!pass || pass == 3) memcpy(reference, render, sizeof(reference));
        else if (pass == 1) assert(memcmp(reference, render, sizeof(reference)) == 0);
        else if (pass < 6) assert(memcmp(reference, render, sizeof(reference)) != 0);
    }
    double value;
    assert(params->get_value(plugin, 7069, &value) && fabs(value - .8) < 1e-6);
    plugin->stop_processing(plugin);
    plugin->deactivate(plugin);
}

static void check_host_match(const clap_plugin_t *plugin) {
    const clap_plugin_params_t *params = plugin->get_extension(plugin, CLAP_EXT_PARAMS);
    set_parameter(plugin, 7030, 0);
    set_parameter(plugin, 7055, 0);
    set_parameter(plugin, 7068, 0);
    set_parameter(plugin, 7014, -6);
    assert(plugin->activate(plugin, 48000, 1, FRAMES));
    assert(plugin->start_processing(plugin));
    float left[FRAMES], right[FRAMES];
    float *buffers[] = {left, right};
    clap_audio_buffer_t stereo = {.data32 = buffers, .channel_count = 2};
    const clap_process_t process = {
        .frames_count = FRAMES, .audio_inputs = &stereo, .audio_outputs = &stereo,
        .audio_inputs_count = 1, .audio_outputs_count = 1,
    };
    for (unsigned block = 0; block < 4; ++block) {
        for (unsigned i = 0; i < FRAMES; ++i)
            left[i] = right[i] = .7f * cosf(.14f * (block * FRAMES + i));
        assert(plugin->process(plugin, &process) == CLAP_PROCESS_CONTINUE);
    }
    set_parameter(plugin, 7047, 1);
    double gain;
    assert(params->get_value(plugin, 7014, &gain) && fabs(gain) < .02);
    assert(params->get_value(plugin, 7047, &gain) && gain == 0);
    plugin->stop_processing(plugin);
    plugin->deactivate(plugin);
}

int main(int argc, char **argv) {
    assert(argc == 2);
    void *library = dlopen(argv[1], RTLD_LOCAL | RTLD_NOW);
    assert(library);
    const clap_plugin_entry_t *entry = dlsym(library, "clap_entry");
    assert(entry && entry->init(argv[1]));
    const clap_plugin_factory_t *factory = entry->get_factory(CLAP_PLUGIN_FACTORY_ID);
    assert(factory && factory->get_plugin_count(factory) == 1);
    assert(!strcmp(factory->get_plugin_descriptor(factory, 0)->version, "0.27.0"));
    host_calls calls = {0};
    const clap_host_t host = {
        .clap_version = CLAP_VERSION_INIT, .name = "Distort test", .vendor = "Local",
        .url = "", .version = "1", .host_data = &calls, .get_extension = extension, .request_restart = restart,
        .request_process = request, .request_callback = request,
    };
    const clap_plugin_t *plugin = factory->create_plugin(factory, &host, "local.retro-study.distort");
    assert(plugin && plugin->init(plugin) && plugin->activate(plugin, 48000, 1, FRAMES));
    assert(plugin->start_processing(plugin));
    const clap_plugin_params_t *params = plugin->get_extension(plugin, CLAP_EXT_PARAMS);
    clap_event_param_value_t clip_switch = {
        .header = {sizeof(clip_switch), 0, CLAP_CORE_EVENT_SPACE_ID, CLAP_EVENT_PARAM_VALUE, 0},
        .param_id = 7025, .note_id = -1, .port_index = -1, .channel = -1, .key = -1,
    };
    const clap_input_events_t clip_event = {.ctx = &clip_switch, .size = count_one, .get = event_at};
    double value;
    assert(params && params->get_value(plugin, 7025, &value) && value == 1);
    params->flush(plugin, &clip_event, NULL);

    float input[2][FRAMES], output[2][FRAMES], expected[2][FRAMES];
    for (unsigned i = 0; i < FRAMES; ++i) {
        input[0][i] = .7f * sinf(.13f * i);
        input[1][i] = .6f * cosf(.17f * i);
    }
    float *in[] = {input[0], input[1]}, *out[] = {output[0], output[1]};
    clap_audio_buffer_t source = {.data32 = in, .channel_count = 2};
    clap_audio_buffer_t sink = {.data32 = out, .channel_count = 2};
    clap_process_t process = {.frames_count = FRAMES, .audio_inputs = &source, .audio_outputs = &sink,
                              .audio_inputs_count = 1, .audio_outputs_count = 1};
    assert(plugin->process(plugin, &process) == CLAP_PROCESS_CONTINUE);
    assert(memcmp(input, output, sizeof(input)) == 0);

    const unsigned change = 39;
    const clap_id ids[] = {7000, 7002, 7004};
    const double values[] = {.7, 1, 200};
    clap_event_param_value_t changes[3];
    for (unsigned i = 0; i < 3; ++i)
        changes[i] = (clap_event_param_value_t){
            .header = {sizeof(changes[i]), change, CLAP_CORE_EVENT_SPACE_ID, CLAP_EVENT_PARAM_VALUE, 0},
            .param_id = ids[i], .value = values[i], .note_id = -1, .port_index = -1, .channel = -1, .key = -1,
        };
    clap_input_events_t events = {.ctx = changes, .size = count, .get = event_at};
    process.in_events = &events;
    assert(plugin->process(plugin, &process) == CLAP_PROCESS_CONTINUE);

    rs_dist_v2_tube *core = rs_dist_v2_tube_create();
    assert(core && rs_dist_v2_tube_prepare(core, 48000));
    memcpy(expected, input, sizeof(expected));
    rs_dist_v2_tube_process(core, expected[0], expected[1], change);
    rs_dist_v2_tube_params parameters = {
        .amount = .7f, .mix = 1, .magnitude = 1, .low_hz = 200, .high_hz = 20000, .enabled = true,
    };
    assert(rs_dist_v2_tube_set(core, &parameters));
    rs_dist_v2_tube_process(core, expected[0] + change, expected[1] + change, FRAMES - change);
    assert(memcmp(output, expected, sizeof(output)) == 0);
    assert(memcmp(output, input, sizeof(output)) != 0);
    const rs_dist_v2_type menu[] = {RS_DIST_V2_TUBE_PAIR, RS_DIST_V2_IRON,
        RS_DIST_V2_CRUNCH, RS_DIST_V2_HEAVY, RS_DIST_V2_ZAP, RS_DIST_V2_AIR_PRESSURE,
        RS_DIST_V2_CLASSIC_PRE, RS_DIST_V2_PORTA, RS_DIST_V2_TAPE};
    float previous[2][FRAMES];
    for (unsigned character = 0; character < sizeof(menu) / sizeof(*menu); ++character) {
        changes[0].header.time = 0;
        changes[0].param_id = 7008;
        changes[0].value = character;
        changes[1].header.time = 0;
        changes[1].param_id = 7009;
        changes[1].value = .55;
        changes[2].header.time = 0;
        changes[2].param_id = 7006;
        changes[2].value = character % 2;
        plugin->reset(plugin);
        assert(plugin->process(plugin, &process) == CLAP_PROCESS_CONTINUE);
        assert(rs_dist_v2_tube_set_model(core, menu[character], .55f));
        parameters.cut = character % 2;
        assert(rs_dist_v2_tube_set(core, &parameters));
        rs_dist_v2_tube_reset(core);
        memcpy(expected, input, sizeof(expected));
        rs_dist_v2_tube_process(core, expected[0], expected[1], change);
        rs_dist_v2_tube_process(core, expected[0] + change, expected[1] + change, FRAMES - change);
        assert(memcmp(output, expected, sizeof(output)) == 0);
        if (character)
            assert(memcmp(output, previous, sizeof(output)) != 0);
        for (unsigned i = 0; i < FRAMES; ++i)
            assert(isfinite(output[0][i]) && isfinite(output[1][i]));
        memcpy(previous, output, sizeof(previous));
    }

    changes[2].param_id = 7010;
    changes[2].value = .8;
    plugin->reset(plugin);
    assert(plugin->process(plugin, &process) == CLAP_PROCESS_CONTINUE);
    assert(rs_dist_v2_tube_set_overload(core, .8f));
    rs_dist_v2_tube_reset(core);
    memcpy(expected, input, sizeof(expected));
    rs_dist_v2_tube_process(core, expected[0], expected[1], FRAMES);
    assert(memcmp(output, expected, sizeof(output)) == 0);
    assert(memcmp(output, previous, sizeof(output)) != 0);

    /* Exercise Tape's wet, dry and Focus branches across host block boundaries. */
    changes[0].param_id = 7001;
    changes[0].value = .62;
    parameters.mix = .62f;
    changes[1].param_id = 7006;
    for (unsigned cut = 0; cut < 2; ++cut) {
        changes[1].value = cut;
        parameters.cut = cut;
        assert(rs_dist_v2_tube_set(core, &parameters));
        plugin->reset(plugin);
        assert(plugin->process(plugin, &process) == CLAP_PROCESS_CONTINUE);
        rs_dist_v2_tube_reset(core);
        memcpy(expected, input, sizeof(expected));
        rs_dist_v2_tube_process(core, expected[0], expected[1], change);
        rs_dist_v2_tube_process(core, expected[0] + change, expected[1] + change, FRAMES - change);
        assert(memcmp(output, expected, sizeof(output)) == 0);
        if (cut)
            assert(memcmp(output, previous, sizeof(output)) != 0);
        memcpy(previous, output, sizeof(previous));
    }

    plugin->stop_processing(plugin);
    plugin->deactivate(plugin);

    const clap_plugin_state_t *state = plugin->get_extension(plugin, CLAP_EXT_STATE);
    assert(state && params);
    state_buffer saved = {0};
    clap_ostream_t writer = {.ctx = &saved, .write = write_state};
    clap_istream_t reader = {.ctx = &saved, .read = read_state};
    set_parameter(plugin, 7052, -12);
    set_parameter(plugin, 7054, 1);
    set_parameter(plugin, 7056, .75);
    set_parameter(plugin, 7064, -.5);
    set_parameter(plugin, 7066, 1.5);
    set_parameter(plugin, 7067, 3);
    set_parameter(plugin, 7069, .75);
    set_parameter(plugin, 7079, .5);
    assert(state->save(plugin, &writer) && saved.size == sizeof(saved.bytes));
    set_parameter(plugin, 7052, 0);
    set_parameter(plugin, 7054, 0);
    assert(state->load(plugin, &reader));
    assert(params->get_value(plugin, 7008, &value) && value == 8);
    assert(params->get_value(plugin, 7009, &value) && fabs(value - .55) < 1e-7);
    assert(params->get_value(plugin, 7010, &value) && fabs(value - .8) < 1e-7);

    assert(params->get_value(plugin, 7052, &value) && value == -12);
    assert(params->get_value(plugin, 7054, &value) && value == 1);
    assert(params->get_value(plugin, 7056, &value) && value == .75);
    assert(params->get_value(plugin, 7064, &value) && value == -.5);
    assert(params->get_value(plugin, 7066, &value) && value == 1.5);
    assert(params->get_value(plugin, 7067, &value) && value == 3);
    assert(params->get_value(plugin, 7069, &value) && value == .75);
    assert(params->get_value(plugin, 7079, &value) && value == .5);
    saved.bytes[4] = 13;
    saved.bytes[8] = 76;
    saved.size = 12 + 76 * 8;
    saved.offset = 0;
    assert(state->load(plugin, &reader));
    assert(params->get_value(plugin, 7079, &value) && value == 0);
    saved.bytes[4] = 12;
    saved.bytes[8] = 65;
    saved.size = 12 + 65 * 8;
    saved.offset = 0;
    assert(state->load(plugin, &reader));
    assert(params->get_value(plugin, 7069, &value) && value == 0);
    saved.bytes[4] = 11;
    saved.bytes[8] = 64;
    saved.size = 12 + 64 * 8;
    saved.offset = 0;
    assert(state->load(plugin, &reader));
    assert(params->get_value(plugin, 7067, &value) && value == 0);
    saved.bytes[4] = 10;
    saved.bytes[8] = 63;
    saved.size = 12 + 63 * 8;
    saved.offset = 0;
    assert(state->load(plugin, &reader));
    assert(params->get_value(plugin, 7066, &value) && value == 1);
    saved.bytes[4] = 9;
    saved.bytes[8] = 60;
    saved.size = 12 + 60 * 8;
    saved.offset = 0;
    assert(state->load(plugin, &reader));
    assert(params->get_value(plugin, 7064, &value) && value == 1);
    assert(params->get_value(plugin, 7056, &value) && value == .75);
    saved.bytes[4] = 8;
    saved.bytes[8] = 52;
    saved.size = 12 + 52 * 8;
    saved.offset = 0;
    assert(state->load(plugin, &reader));
    assert(params->get_value(plugin, 7056, &value) && value == 0);
    assert(params->get_value(plugin, 7052, &value) && value == -12);
    saved.bytes[4] = 7;
    saved.bytes[8] = 47;
    saved.size = 12 + 47 * 8;
    saved.offset = 0;
    assert(state->load(plugin, &reader));
    assert(params->get_value(plugin, 7052, &value) && value == 0);
    assert(params->get_value(plugin, 7054, &value) && value == 0);

    saved.bytes[4] = 5;
    saved.bytes[8] = 26;
    saved.size = 12 + 26 * 8;
    saved.offset = 0;
    assert(state->load(plugin, &reader));
    assert(params->get_value(plugin, 7026, &value) && value == 0);
    assert(params->get_value(plugin, 7027, &value) && value == 3);
    assert(params->get_value(plugin, 7028, &value) && value == 1);

    saved.bytes[4] = 4;
    saved.bytes[8] = 12;
    saved.size = 12 + 12 * 8;
    saved.offset = 0;
    assert(state->load(plugin, &reader));
    assert(params->get_value(plugin, 7012, &value) && value == 0);
    assert(params->get_value(plugin, 7013, &value) && value == 100);
    assert(params->get_value(plugin, 7014, &value) && value == 0);
    assert(params->get_value(plugin, 7015, &value) && value == 100);
    assert(params->get_value(plugin, 7025, &value) && value == 0);

    saved.bytes[4] = 3;
    saved.bytes[8] = 11;
    saved.size = 12 + 11 * 8;
    saved.offset = 0;
    assert(state->load(plugin, &reader));
    assert(params->get_value(plugin, 7011, &value) && value == 0);

    saved.bytes[4] = 2;
    saved.bytes[8] = 10;
    saved.size = 12 + 10 * 8;
    saved.bytes[12 + 8 * 8 + 4 + 2] = 0xa0; /* Float32 Character 5 (Air Pressure). */
    saved.bytes[12 + 8 * 8 + 4 + 3] = 0x40;
    saved.offset = 0;
    assert(state->load(plugin, &reader));
    assert(params->get_value(plugin, 7008, &value) && value == 5);
    assert(params->get_value(plugin, 7010, &value) && value == 0);

    /* A v1 stream ends after the original eight parameter records. */
    saved.bytes[4] = 1;
    saved.bytes[8] = 8;
    saved.size = 12 + 8 * 8;
    saved.offset = 0;
    assert(state->load(plugin, &reader));
    assert(params->get_value(plugin, 7000, &value) && fabs(value - .7) < 1e-7);
    assert(params->get_value(plugin, 7008, &value) && value == 0);
    assert(params->get_value(plugin, 7009, &value) && value == 0);

    const clap_plugin_latency_t *latency = plugin->get_extension(plugin, CLAP_EXT_LATENCY);
    clap_param_info_t os_info;
    assert(latency && params->get_info(plugin, 11, &os_info) && os_info.id == 7011);
    assert(!(os_info.flags & CLAP_PARAM_IS_AUTOMATABLE));
    assert(plugin->activate(plugin, 48000, 1, FRAMES) && latency->get(plugin) == 0);
    changes[0].param_id = 7011;
    changes[0].value = 1;
    changes[1].param_id = 7001;
    changes[1].value = .62;
    changes[2].param_id = 7003;
    changes[2].value = 1;
    params->flush(plugin, &events, NULL);
    params->flush(plugin, &events, NULL);
    assert(calls.restarts == 1 && latency->get(plugin) == 0);
    plugin->deactivate(plugin);

    const float rates[] = {44100, 48000, 88200, 96000, 192000};
    const unsigned delays[] = {6, 6, 4, 4, 0};
    for (unsigned r = 0; r < sizeof(rates) / sizeof(*rates); ++r) {
        assert(plugin->activate(plugin, rates[r], 1, FRAMES));
        assert(latency->get(plugin) == 2 * delays[r]);
        assert(plugin->start_processing(plugin));
        process.in_events = NULL;
        assert(plugin->process(plugin, &process) == CLAP_PROCESS_CONTINUE);
        for (unsigned c = 0; c < 2; ++c)
            for (unsigned i = 0; i < FRAMES; ++i)
                assert(output[c][i] == (i < 2 * delays[r] ? 0 : input[c][i - 2 * delays[r]]));

        assert(rs_dist_v2_tube_prepare_oversampling(core, rates[r], true));
        changes[2].value = 0;
        changes[0].param_id = 7008;
        changes[1].param_id = 7006;
        changes[1].value = 0;
        parameters.cut = false;
        for (unsigned character = 0; character < sizeof(menu) / sizeof(*menu); ++character) {
            changes[0].value = character;
            params->flush(plugin, &events, NULL);
            plugin->reset(plugin);
            assert(plugin->process(plugin, &process) == CLAP_PROCESS_CONTINUE);
            assert(rs_dist_v2_tube_set_model(core, menu[character], 0));
            assert(rs_dist_v2_tube_set_overload(core, 0));
            assert(rs_dist_v2_tube_set(core, &parameters));
            rs_dist_v2_tube_reset(core);
            memcpy(expected, input, sizeof(expected));
            rs_dist_v2_tube_process(core, expected[0], expected[1], change);
            rs_dist_v2_tube_process(core, expected[0] + change, expected[1] + change, FRAMES - change);
            for (unsigned c = 0; c < 2; ++c) {
                memmove(expected[c] + delays[r], expected[c], (FRAMES - delays[r]) * sizeof(float));
                memset(expected[c], 0, delays[r] * sizeof(float));
            }
            assert(memcmp(expected, output, sizeof(expected)) == 0);
            for (unsigned i = 0; i < FRAMES; ++i)
                assert(isfinite(output[0][i]) && isfinite(output[1][i]));
        }
        changes[2].value = 1;
        params->flush(plugin, &events, NULL);
        plugin->stop_processing(plugin);
        plugin->deactivate(plugin);
    }
    assert(calls.latency_changes == 3);

    saved = (state_buffer){0};
    assert(state->save(plugin, &writer));
    changes[0].param_id = 7011;
    changes[0].value = 0;
    params->flush(plugin, &events, NULL);
    assert(state->load(plugin, &reader));
    assert(params->get_value(plugin, 7011, &value) && value == 1);
    assert(plugin->activate(plugin, 48000, 1, FRAMES) && latency->get(plugin) == 12);
    params->flush(plugin, &events, NULL);
    assert(calls.restarts == 2 && latency->get(plugin) == 12);
    plugin->deactivate(plugin);
    assert(plugin->activate(plugin, 48000, 1, FRAMES) && latency->get(plugin) == 0);
    assert(calls.latency_changes == 5);
    plugin->deactivate(plugin);

    changes[0].param_id = 7003;
    changes[0].value = 0;
    changes[1].param_id = 7012;
    changes[1].value = 3;
    changes[2].param_id = 7015;
    changes[2].value = 132;
    params->flush(plugin, &events, NULL);
    changes[0].param_id = 7017;
    changes[0].value = 83;
    changes[1].param_id = 7018;
    changes[1].value = 13000;
    changes[2].param_id = 7019;
    changes[2].value = 1;
    params->flush(plugin, &events, NULL);
    changes[0].param_id = 7021;
    changes[0].value = -.43;
    changes[1].param_id = 7022;
    changes[1].value = 1;
    changes[2].param_id = 7024;
    changes[2].value = .7;
    params->flush(plugin, &events, NULL);

    changes[0].param_id = 7026;
    changes[0].value = 2;
    changes[1].param_id = 7027;
    changes[1].value = 0;
    changes[2].param_id = 7028;
    changes[2].value = .75;
    params->flush(plugin, &events, NULL);
    saved = (state_buffer){0};
    assert(state->save(plugin, &writer) && state->load(plugin, &reader));
    assert(params->get_value(plugin, 7026, &value) && value == 2);
    assert(params->get_value(plugin, 7027, &value) && value == 0);
    assert(params->get_value(plugin, 7028, &value) && value == .75);

    changes[0].param_id = 7003;
    changes[0].value = 0;
    changes[1].param_id = 7008;
    changes[2].param_id = 7011;
    const double host_rates[] = {32000, 44100, 48000, 88200, 96000, 176400, 192000};
    const unsigned host_delays[] = {0, 12, 12, 8, 8, 0, 0};
    clip_switch.value = 1;
    params->flush(plugin, &clip_event, NULL);
    for (unsigned os = 0; os <= 1; ++os) {
        changes[2].value = os;
        params->flush(plugin, &events, NULL);
        for (unsigned r = 0; r < sizeof(host_rates) / sizeof(*host_rates); ++r) {
            assert(plugin->activate(plugin, host_rates[r], 1, 2048));
            assert(latency->get(plugin) == (os ? host_delays[r] : 0));
            assert(plugin->start_processing(plugin));
            for (unsigned model = 0; model < sizeof(menu) / sizeof(*menu); ++model) {
                changes[1].value = model;
                params->flush(plugin, &events, NULL);
                check_host_partitions(plugin, params, host_rates[r], model, os);
            }
            plugin->stop_processing(plugin);
            plugin->deactivate(plugin);
        }
    }

    changes[0].param_id = 7016;
    changes[0].value = 0;
    changes[1].param_id = 7026;
    changes[1].value = 0;
    params->flush(plugin, &events, NULL);
    changes[0].param_id = 7002;
    changes[0].value = 0;
    changes[1].param_id = 7012;
    changes[1].value = 6;
    changes[2].param_id = 7013;
    changes[2].value = 0;
    params->flush(plugin, &events, NULL);
    changes[0].param_id = 7007;
    changes[0].value = 1;
    changes[1].param_id = 7014;
    changes[1].value = -3;
    changes[2].param_id = 7015;
    changes[2].value = 100;
    params->flush(plugin, &events, NULL);
    clip_switch.value = 0;
    params->flush(plugin, &clip_event, NULL);
    saved = (state_buffer){0};
    assert(state->save(plugin, &writer) && state->load(plugin, &reader));
    assert(params->get_value(plugin, 7012, &value) && value == 6);
    assert(params->get_value(plugin, 7013, &value) && value == 0);
    assert(params->get_value(plugin, 7014, &value) && value == -3);
    assert(plugin->activate(plugin, 48000, 1, FRAMES) && latency->get(plugin) == 12);
    assert(plugin->start_processing(plugin));
    for (unsigned c = 0; c < 2; ++c)
        for (unsigned i = 0; i < FRAMES; ++i)
            input[c][i] = c == 0 ? .8f : .2f;
    assert(plugin->process(plugin, &process) == CLAP_PROCESS_CONTINUE);
    for (unsigned c = 0; c < 2; ++c)
        assert(fabsf(output[c][FRAMES - 1] - .5f * powf(10, .15f)) < 1e-6f);

    changes[0].param_id = 7003;
    changes[0].value = 1;
    params->flush(plugin, &events, NULL);
    assert(plugin->process(plugin, &process) == CLAP_PROCESS_CONTINUE);
    assert(memcmp(input, output, sizeof(input)) == 0);
    assert(latency->get(plugin) == 12);
    plugin->stop_processing(plugin);
    plugin->deactivate(plugin);

    rs_dist_v2_tube_destroy(core);
    plugin->destroy(plugin);
    check_master_dynamics();
    check_convolution();
    const clap_plugin_t *echo = factory->create_plugin(factory, &host, "local.retro-study.distort");
    assert(echo && echo->init(echo));
    check_native_grain_fixture();
    check_echo(echo);
    check_echo_partitions(echo);
    check_space_long_predelay();
    check_space_stretch();
    check_space_convolution_partitions();
    check_rack_space(echo);
    for (unsigned r = 0; r < sizeof(host_rates) / sizeof(*host_rates); ++r)
        check_rack_digital(echo, host_rates[r]);
    check_host_match(echo);
    echo->destroy(echo);
    entry->deinit();
    assert(dlclose(library) == 0);
}
