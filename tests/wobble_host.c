#include <clap/clap.h>
#include "wobble.h"
#include "wobble_macro.h"
#include <assert.h>
#include <dlfcn.h>
#include <math.h>
#include <stdio.h>
#include <string.h>
#if defined(__SSE__)
#include <xmmintrin.h>
#endif

enum { PARAM_COUNT = 25, FRAMES = 4096, MAX_BLOCK = 512 };
static const float defaults[PARAM_COUNT] = {.5f, .5f, .2f, .294f, 0, 1, 0, 0, 1, 0, 0, 0, .5f, 1, 0, 0, 0, 1, 0, 1, 1, .5f, 0, .5f, 0};
static const float settings[PARAM_COUNT] = {.83f, .61f, .37f, .79f, .27f, .72f, -.31f, .48f, 1, 0, 0, .7f, .3f, .6f, .8f, 1, 123, 456, 1, 3, 5, .3f, .8f, .7f, .4f};
static const void *CLAP_ABI host_extension(const clap_host_t *host, const char *id) {
    (void)host; (void)id; return NULL;
}
static void CLAP_ABI request(const clap_host_t *host) { (void)host; }
static const clap_host_t host = {
    .clap_version = CLAP_VERSION_INIT, .name = "Wobble ABI test", .vendor = "Local", .url = "", .version = "1",
    .get_extension = host_extension, .request_restart = request, .request_process = request, .request_callback = request,
};
typedef struct { clap_event_param_value_t events[32]; unsigned count; } events;
static uint32_t CLAP_ABI event_count(const clap_input_events_t *in) { return ((events *)in->ctx)->count; }
static const clap_event_header_t *CLAP_ABI event_get(const clap_input_events_t *in, uint32_t i) {
    const events *e = in->ctx; return i < e->count ? &e->events[i].header : NULL;
}
static clap_event_param_value_t make_event(unsigned index, double value, uint32_t time) {
    return (clap_event_param_value_t){
        .header = {.size = sizeof(clap_event_param_value_t), .time = time,
            .space_id = CLAP_CORE_EVENT_SPACE_ID, .type = CLAP_EVENT_PARAM_VALUE},
        .param_id = 2000 + index, .note_id = -1, .port_index = -1, .channel = -1, .key = -1, .value = value};
}
static void set_values(const clap_plugin_t *p, const float values[PARAM_COUNT]) {
    events e = {.count = PARAM_COUNT};
    for (unsigned i = 0; i < PARAM_COUNT; ++i) e.events[i] = make_event(i, values[i], 0);
    clap_input_events_t in = {.ctx = &e, .size = event_count, .get = event_get};
    const clap_plugin_params_t *params = p->get_extension(p, CLAP_EXT_PARAMS);
    params->flush(p, &in, NULL);
}
static void check_values(const clap_plugin_t *p, const float values[PARAM_COUNT]) {
    const clap_plugin_params_t *params = p->get_extension(p, CLAP_EXT_PARAMS);
    for (unsigned i = 0; i < PARAM_COUNT; ++i) {
        double value; assert(params->get_value(p, 2000 + i, &value) && value == (double)values[i]);
    }
}
static retro_wobble_params core_params(const float *v) {
    return (retro_wobble_params){.wow_depth = v[0], .flutter_depth = v[1], .wow_rate = v[2],
        .flutter_rate = v[3], .stereo_phase = v[4], .mix = v[5], .lfo_noise = v[6], .noise_scale = v[7], .enable = v[8]};
}
typedef struct { unsigned char data[256]; size_t size, cursor; } memory;
static int64_t CLAP_ABI write_state(const clap_ostream_t *stream, const void *data, uint64_t size) {
    memory *m = stream->ctx; size_t count = size > 7 ? 7 : (size_t)size;
    if (count > sizeof(m->data) - m->size) return -1;
    memcpy(m->data + m->size, data, count); m->size += count; return (int64_t)count;
}
static int64_t CLAP_ABI read_state(const clap_istream_t *stream, void *data, uint64_t size) {
    memory *m = stream->ctx; size_t count = size > 3 ? 3 : (size_t)size;
    if (count > m->size - m->cursor) count = m->size - m->cursor;
    memcpy(data, m->data + m->cursor, count); m->cursor += count; return (int64_t)count;
}
static void check_state(const clap_plugin_t *p) {
    const clap_plugin_state_t *state = p->get_extension(p, CLAP_EXT_STATE); assert(state);
    set_values(p, settings);
    memory m = {0}; clap_ostream_t out = {.ctx = &m, .write = write_state};
    clap_istream_t in = {.ctx = &m, .read = read_state};
    assert(state->save(p, &out)); assert(m.size == 12 + PARAM_COUNT * 8);
    assert(!memcmp(m.data, "RSWB", 4));
    set_values(p, defaults);
    --m.size; assert(!state->load(p, &in)); check_values(p, defaults);
    ++m.size; m.cursor = 0; assert(state->load(p, &in)); check_values(p, settings);
    /* A malformed record also rejects the complete state without partial publication. */
    set_values(p, defaults); m.cursor = 0; m.data[m.size - 8] ^= 1;
    assert(!state->load(p, &in)); check_values(p, defaults);
    m.data[m.size - 8] ^= 1; m.cursor = 0;
    assert(state->load(p, &in)); check_values(p, settings);
    /* Version 2 restores its eighteen controls and leaves wave mode legacy. */
    m.data[4] = 2; m.data[8] = 18; m.size = 12 + 18 * 8; m.cursor = 0;
    assert(state->load(p, &in));
    float old_v2[PARAM_COUNT]; memcpy(old_v2, defaults, sizeof(old_v2));
    memcpy(old_v2, settings, 18 * sizeof(float)); check_values(p, old_v2);
    /* Old states have ten controls. New controls reset to their defaults. */
    m.data[4] = 1; m.data[8] = 10; m.size = 12 + 10 * 8; m.cursor = 0;
    assert(state->load(p, &in));
    float migrated[PARAM_COUNT]; memcpy(migrated, defaults, sizeof(migrated));
    memcpy(migrated, settings, 10 * sizeof(float)); check_values(p, migrated);
    m.data[4] = 3; m.data[8] = PARAM_COUNT; m.size = 12 + PARAM_COUNT * 8; m.cursor = 0;
    assert(state->load(p, &in)); check_values(p, settings);
}
static void core_range(retro_wobble *core, const float *values, float input[2][FRAMES],
                       float output[2][FRAMES], unsigned first, unsigned last) {
    if (values[9] != 0) {
        for (unsigned c = 0; c < 2; ++c)
            memcpy(output[c] + first, input[c] + first, (last - first) * sizeof(float));
    } else {
        retro_wobble_process(core, input[0] + first, input[1] + first,
            output[0] + first, output[1] + first, last - first);
    }
}
static void core_wave(retro_wobble *core, const float *v) {
    retro_wobble_wave_params wave = {.shape={(unsigned)v[19],(unsigned)v[20]},
        .warp={{v[21],v[21]},{v[23],v[23]}}, .morph={{v[22],v[22]},{v[24],v[24]}}};
    assert(retro_wobble_set_waveform(core, v[18] ? &wave : NULL));
}
static void check_render(const clap_plugin_t *p, float rate, int waveform) {
    float initial[PARAM_COUNT]; memcpy(initial, settings, sizeof(initial));
    initial[18] = (float)waveform;
    float input[2][FRAMES], expected[2][FRAMES], output[2][FRAMES], previous[2][FRAMES];
    for (unsigned i = 0; i < FRAMES; ++i) {
        input[0][i] = .7f * (float)sin(i * .071); input[1][i] = .4f * (float)cos(i * .093);
    }
    /* Several controls change at one offset; enable and bypass exercise different histories. */
    const unsigned time[] = {7, 7, 7, 129, 237, 333, 389, 511, 1021, 1021, 1021, 2053, 3071};
    const unsigned index[] = {0, 2, 6, 8, 8, 9, 9, 5, 19, 21, 24, 18, 18};
    const float value[] = {.24f, .86f, .63f, 0, 1, 1, 0, .19f, 1, .8f, .9f, 0, (float)waveform};
    enum { CHANGES = sizeof(time) / sizeof(time[0]) };
    for (unsigned pass = 0; pass < 2; ++pass) {
        set_values(p, initial);
        assert(p->activate(p, rate, 1, MAX_BLOCK)); assert(p->start_processing(p));
        /* Populate delay and smoothing history so reset must clear real audio state. */
        float *warm_in[] = {input[0], input[1]}, *warm_out[] = {output[0], output[1]};
        clap_audio_buffer_t warm_input = {.data32 = warm_in, .channel_count = 2};
        clap_audio_buffer_t warm_output = {.data32 = warm_out, .channel_count = 2};
        clap_process_t warmup = {.frames_count = MAX_BLOCK, .audio_inputs = &warm_input,
            .audio_outputs = &warm_output, .audio_inputs_count = 1, .audio_outputs_count = 1};
        assert(p->process(p, &warmup) != CLAP_PROCESS_ERROR);
        p->reset(p);
        retro_wobble *core = retro_wobble_create(); assert(core);
        float current[PARAM_COUNT]; memcpy(current, initial, sizeof(current));
        retro_wobble_params cp = core_params(current);
        assert(retro_wobble_set(core, &cp) && retro_wobble_prepare(core, rate));
        core_wave(core, current);
        retro_wobble_reset(core);
        unsigned first = 0, change = 0;
        while (change < CHANGES) {
            unsigned last = time[change]; core_range(core, current, input, expected, first, last);
            do { current[index[change]] = value[change]; ++change; }
            while (change < CHANGES && time[change] == last);
            cp = core_params(current); assert(retro_wobble_set(core, &cp)); core_wave(core, current); first = last;
        }
        core_range(core, current, input, expected, first, FRAMES);
        retro_wobble_destroy(core);
        if (pass) memcpy(output, input, sizeof(output));
        const unsigned lengths[] = {1, 7, 63, 65, 127, 511};
        unsigned offset = 0, block = 0;
        while (offset < FRAMES) {
            unsigned size = pass ? lengths[block++ % 6] : MAX_BLOCK;
            if (size > FRAMES - offset) size = FRAMES - offset;
            events e = {0};
            for (unsigned i = 0; i < CHANGES; ++i)
                if (time[i] >= offset && time[i] < offset + size)
                    e.events[e.count++] = make_event(index[i], value[i], time[i] - offset);
            clap_input_events_t in_events = {.ctx = &e, .size = event_count, .get = event_get};
            float *ins[] = {pass ? output[0] + offset : input[0] + offset,
                           pass ? output[1] + offset : input[1] + offset};
            float *outs[] = {output[0] + offset, output[1] + offset};
            clap_audio_buffer_t audio_in = {.data32 = ins, .channel_count = 2};
            clap_audio_buffer_t audio_out = {.data32 = outs, .channel_count = 2};
            clap_process_t process = {.frames_count = size, .audio_inputs = &audio_in, .audio_outputs = &audio_out,
                .audio_inputs_count = 1, .audio_outputs_count = 1, .in_events = &in_events};
#if defined(__SSE__)
            unsigned mxcsr = _mm_getcsr();
#endif
            assert(p->process(p, &process) != CLAP_PROCESS_ERROR);
#if defined(__SSE__)
            assert(_mm_getcsr() == mxcsr);
#endif
            offset += size;
        }
        assert(memcmp(output, expected, sizeof(output)) == 0);
        assert(memcmp(output, input, sizeof(output)) != 0);
        if (pass) assert(memcmp(output, previous, sizeof(output)) == 0);
        else memcpy(previous, output, sizeof(output));
        p->stop_processing(p); p->deactivate(p);
    }
}

/* The reference composition advances one native-sized batch at a time; the
   host uses unrelated partitions. Disable keeps Flux running; bypass pauses it. */
static void check_macro_render(const clap_plugin_t *plugin) {
    enum { N = 8192 };
    float input[2][N], output[2][N], expected[2][N], previous[2][N];
    float initial[PARAM_COUNT]; memcpy(initial, settings, sizeof(initial));
    initial[10] = 1; initial[18] = 0;
    for (unsigned i = 0; i < N; ++i) {
        input[0][i] = .7f * (float)sin(i * .071);
        input[1][i] = .4f * (float)cos(i * .093);
    }
    const unsigned times[] = {256, 1152, 1536, 1792, 2048, 4096, 4096, 6144};
    const unsigned indices[] = {8, 8, 9, 9, 11, 16, 17, 15};
    const float changes[] = {0, 1, 1, 0, .91f, 789, 1011, 0};
    for (unsigned pass = 0; pass < 2; ++pass) {
        set_values(plugin, initial);
        assert(plugin->activate(plugin, 48000, 1, MAX_BLOCK));
        assert(plugin->start_processing(plugin));
        float *warm_in[] = {input[0], input[1]}, *warm_out[] = {output[0], output[1]};
        clap_audio_buffer_t warm_input = {.data32 = warm_in, .channel_count = 2};
        clap_audio_buffer_t warm_output = {.data32 = warm_out, .channel_count = 2};
        clap_process_t warmup = {.frames_count = MAX_BLOCK, .audio_inputs = &warm_input,
            .audio_outputs = &warm_output, .audio_inputs_count = 1, .audio_outputs_count = 1};
        assert(plugin->process(plugin, &warmup) != CLAP_PROCESS_ERROR);
        plugin->reset(plugin);
        retro_wobble *core = retro_wobble_create(); assert(core);
        rs_wobble_macro macro = {0}; rs_wobble_macro_reset(&macro, 123, 456);
        retro_wobble_params p = core_params(initial);
        rs_wobble_macro_apply(&macro, .6f, .8f, .7f, .3f, 1, &p);
        assert(retro_wobble_set(core, &p) && retro_wobble_prepare(core, 48000));
        for (unsigned offset = 0; offset < N; offset += 64) {
            if (offset >= 1536 && offset < 1792) {
                for (unsigned c = 0; c < 2; ++c)
                    memcpy(expected[c] + offset, input[c] + offset, 64 * sizeof(float));
                continue;
            }
            if (offset == 4096) rs_wobble_macro_reset(&macro, 789, 1011);
            float amount = offset < 2048 ? .7f : .91f;
            float stereo = offset < 6144 ? 1 : 0;
            p.enable = offset >= 256 && offset < 1152 ? 0 : 1;
            rs_wobble_macro_tick(&macro, 48000, .6f, .8f, amount);
            rs_wobble_macro_apply(&macro, .6f, .8f, amount, .3f, stereo, &p);
            assert(retro_wobble_set(core, &p));
            retro_wobble_process(core, input[0] + offset, input[1] + offset,
                                 expected[0] + offset, expected[1] + offset, 64);
        }
        const unsigned lengths[] = {1, 7, 63, 65, 127, 511};
        unsigned offset = 0, block = 0, change = 0;
        while (offset < N) {
            const clap_plugin_params_t *params = plugin->get_extension(plugin, CLAP_EXT_PARAMS);
            events e = {0};
            while (change < 8 && times[change] == offset) {
                e.events[e.count++] = make_event(indices[change], changes[change], 0); ++change;
            }
            if (pass && e.count == 2) {
                clap_event_param_value_t swap = e.events[0]; e.events[0] = e.events[1]; e.events[1] = swap;
            }
            if (e.count) {
                clap_input_events_t in = {.ctx = &e, .size = event_count, .get = event_get};
                params->flush(plugin, &in, NULL);
            }
            unsigned size = pass ? 64 : lengths[block++ % 6];
            unsigned boundary = change < 8 ? times[change] : N;
            if (size > boundary - offset) size = boundary - offset;
            float *ins[] = {input[0] + offset, input[1] + offset};
            float *outs[] = {output[0] + offset, output[1] + offset};
            clap_audio_buffer_t audio_in = {.data32 = ins, .channel_count = 2};
            clap_audio_buffer_t audio_out = {.data32 = outs, .channel_count = 2};
            clap_process_t process = {.frames_count = size, .audio_inputs = &audio_in, .audio_outputs = &audio_out,
                .audio_inputs_count = 1, .audio_outputs_count = 1};
            assert(plugin->process(plugin, &process) != CLAP_PROCESS_ERROR); offset += size;
        }
        assert(memcmp(output, expected, sizeof(output)) == 0);
        if (pass) assert(memcmp(output, previous, sizeof(output)) == 0);
        else memcpy(previous, output, sizeof(output));
        retro_wobble_destroy(core); plugin->stop_processing(plugin); plugin->deactivate(plugin);
    }
}

int main(int argc, char **argv) {
    assert(argc == 2);
    void *library = dlopen(argv[1], RTLD_NOW | RTLD_LOCAL);
    if (!library) { fprintf(stderr, "%s\n", dlerror()); return 1; }
    const clap_plugin_entry_t *entry = dlsym(library, "clap_entry"); assert(entry && entry->init(argv[1]));
    const clap_plugin_factory_t *factory = entry->get_factory(CLAP_PLUGIN_FACTORY_ID);
    assert(factory && factory->get_plugin_count(factory) == 1);
    const clap_plugin_descriptor_t *descriptor = factory->get_plugin_descriptor(factory, 0);
    assert(descriptor && !strcmp(descriptor->id, "local.retro-study.wobble"));
    assert(!strcmp(descriptor->version, "0.3.0"));
    assert(!factory->get_plugin_descriptor(factory, 1));
    assert(!factory->create_plugin(factory, &host, "invalid.id"));
    const clap_plugin_t *p = factory->create_plugin(factory, &host, descriptor->id);
    assert(p && p->init(p)); assert(!p->get_extension(p, "invalid.extension"));
    const clap_plugin_params_t *params = p->get_extension(p, CLAP_EXT_PARAMS);
    const clap_plugin_audio_ports_t *ports = p->get_extension(p, CLAP_EXT_AUDIO_PORTS);
    assert(params && params->count(p) == PARAM_COUNT && ports);
    for (unsigned direction = 0; direction < 2; ++direction) {
        clap_audio_port_info_t info;
        assert(ports->count(p, direction != 0) == 1);
        assert(ports->get(p, 0, direction != 0, &info));
        assert(info.channel_count == 2 && !strcmp(info.port_type, CLAP_PORT_STEREO));
        assert(info.in_place_pair == 0 && (info.flags & CLAP_AUDIO_PORT_IS_MAIN));
        assert(!ports->get(p, 1, direction != 0, &info));
    }
    for (unsigned i = 0; i < PARAM_COUNT; ++i) {
        clap_param_info_t info; char text[128]; double parsed;
        assert(params->get_info(p, i, &info) && info.id == 2000 + i);
        assert(info.default_value == (double)defaults[i]);
        assert(params->value_to_text(p, info.id, info.default_value, text, sizeof(text)));
        assert(params->text_to_value(p, info.id, text, &parsed));
        assert(fabs(parsed - info.default_value) < 1e-7);
    }
    {
        char text[64]; double value;
        assert(params->value_to_text(p, 2019, 3, text, sizeof(text)) && !strcmp(text, "Square"));
        assert(params->text_to_value(p, 2019, "Square", &value) && value == 3);
        assert(!params->text_to_value(p, 2019, "1.5", &value));
    }
    check_values(p, defaults); check_state(p);
    assert(!p->activate(p, 999, 1, MAX_BLOCK));
    assert(!p->activate(p, 1536001, 1, MAX_BLOCK));
    const float rates[] = {48000, 96000, 1000, 384000, 44100};
    for (unsigned i = 0; i < sizeof(rates) / sizeof(rates[0]); ++i) for (int waveform = 0; waveform < 2; ++waveform) check_render(p, rates[i], waveform);
    check_macro_render(p);
    p->destroy(p); entry->deinit(); assert(dlclose(library) == 0);
    puts("Wobble CLAP ABI, state, reset, in-place partitions and sample-offset automation passed");
    return 0;
}
