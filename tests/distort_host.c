#include <clap/clap.h>
#include "dist_v2_tube.h"

#include <assert.h>
#include <dlfcn.h>
#include <math.h>
#include <string.h>

enum { FRAMES = 256 };

static const void *CLAP_ABI extension(const clap_host_t *host, const char *id) {
    (void)host;
    (void)id;
    return NULL;
}
static void CLAP_ABI request(const clap_host_t *host) { (void)host; }

static uint32_t CLAP_ABI count(const clap_input_events_t *events) {
    (void)events;
    return 3;
}

static const clap_event_header_t *CLAP_ABI event_at(const clap_input_events_t *events, uint32_t i) {
    const clap_event_param_value_t *values = events->ctx;
    return &values[i].header;
}

typedef struct {
    uint8_t bytes[100];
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

int main(int argc, char **argv) {
    assert(argc == 2);
    void *library = dlopen(argv[1], RTLD_LOCAL | RTLD_NOW);
    assert(library);
    const clap_plugin_entry_t *entry = dlsym(library, "clap_entry");
    assert(entry && entry->init(argv[1]));
    const clap_plugin_factory_t *factory = entry->get_factory(CLAP_PLUGIN_FACTORY_ID);
    assert(factory && factory->get_plugin_count(factory) == 1);
    assert(!strcmp(factory->get_plugin_descriptor(factory, 0)->version, "0.6.0"));
    const clap_host_t host = {
        .clap_version = CLAP_VERSION_INIT, .name = "Distort test", .vendor = "Local",
        .url = "", .version = "1", .get_extension = extension, .request_restart = request,
        .request_process = request, .request_callback = request,
    };
    const clap_plugin_t *plugin = factory->create_plugin(factory, &host, "local.retro-study.distort");
    assert(plugin && plugin->init(plugin) && plugin->activate(plugin, 48000, 1, FRAMES));
    assert(plugin->start_processing(plugin));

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
    const clap_plugin_params_t *params = plugin->get_extension(plugin, CLAP_EXT_PARAMS);
    assert(state && params);
    state_buffer saved = {0};
    clap_ostream_t writer = {.ctx = &saved, .write = write_state};
    clap_istream_t reader = {.ctx = &saved, .read = read_state};
    assert(state->save(plugin, &writer) && saved.size == sizeof(saved.bytes));
    assert(state->load(plugin, &reader));
    double value;
    assert(params->get_value(plugin, 7008, &value) && value == 8);
    assert(params->get_value(plugin, 7009, &value) && fabs(value - .55) < 1e-7);
    assert(params->get_value(plugin, 7010, &value) && fabs(value - .8) < 1e-7);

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

    rs_dist_v2_tube_destroy(core);
    plugin->destroy(plugin);
    entry->deinit();
    assert(dlclose(library) == 0);
}
