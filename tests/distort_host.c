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

int main(int argc, char **argv) {
    assert(argc == 2);
    void *library = dlopen(argv[1], RTLD_LOCAL | RTLD_NOW);
    assert(library);
    const clap_plugin_entry_t *entry = dlsym(library, "clap_entry");
    assert(entry && entry->init(argv[1]));
    const clap_plugin_factory_t *factory = entry->get_factory(CLAP_PLUGIN_FACTORY_ID);
    assert(factory && factory->get_plugin_count(factory) == 1);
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

    rs_dist_v2_tube_destroy(core);
    plugin->stop_processing(plugin);
    plugin->deactivate(plugin);
    plugin->destroy(plugin);
    entry->deinit();
    assert(dlclose(library) == 0);
}
