#import <AppKit/AppKit.h>
#import <dlfcn.h>
#import <math.h>

#include <assert.h>
#include <stdio.h>
#include <clap/clap.h>

typedef struct {
    unsigned requests;
    unsigned callbacks;
    unsigned events;
    uint16_t types[128];
    clap_id parameters[128];
} host_state;

static void CLAP_ABI request(const clap_host_t *host) { (void)host; }
static void CLAP_ABI callback_requested(const clap_host_t *host)
{
    host_state *state = host->host_data;
    ++state->callbacks;
}
static void CLAP_ABI flush_requested(const clap_host_t *host)
{
    host_state *state = host->host_data;
    ++state->requests;
}
static const void *CLAP_ABI extension(const clap_host_t *host, const char *id)
{
    (void)host;
    static const clap_host_params_t params = {.request_flush = flush_requested};
    return strcmp(id, CLAP_EXT_PARAMS) == 0 ? &params : NULL;
}
static bool CLAP_ABI receive(const clap_output_events_t *output, const clap_event_header_t *header)
{
    host_state *state = output->ctx;
    assert(state->events < sizeof(state->types) / sizeof(*state->types));
    const unsigned i = state->events++;
    state->types[i] = header->type;
    assert(header->space_id == CLAP_CORE_EVENT_SPACE_ID && header->time == 0);
    if (header->type == CLAP_EVENT_PARAM_VALUE) {
        const clap_event_param_value_t *value = (const clap_event_param_value_t *)header;
        assert(value->note_id == -1 && value->port_index == -1 && value->channel == -1 && value->key == -1);
        state->parameters[i] = value->param_id;
    } else {
        const clap_event_param_gesture_t *gesture = (const clap_event_param_gesture_t *)header;
        state->parameters[i] = gesture->param_id;
    }
    return true;
}
static uint32_t CLAP_ABI one_event(const clap_input_events_t *input) { (void)input; return 1; }
static const clap_event_header_t *CLAP_ABI event_at(const clap_input_events_t *input, uint32_t index)
{
    assert(index == 0);
    return input->ctx;
}
static NSView *labelled(NSView *view, NSString *label)
{
    for (NSView *child in view.subviews)
        if ([child.accessibilityLabel isEqualToString:label])
            return child;
    return nil;
}
static void check_value(const clap_plugin_params_t *params, const clap_plugin_t *plugin, clap_id id,
                        double expected)
{
    double actual;
    assert(params->get_value(plugin, id, &actual));
    assert(fabs(actual - expected) < 1e-5);
}

int main(int argc, char **argv)
{
    void *library;
    @autoreleasepool {
        assert(argc == 3);
        [NSApplication sharedApplication];
        library = dlopen(argv[1], RTLD_LOCAL | RTLD_NOW);
        assert(library);
        const clap_plugin_entry_t *entry = dlsym(library, "clap_entry");
        assert(entry && entry->init(argv[1]));
        const clap_plugin_factory_t *factory = entry->get_factory(CLAP_PLUGIN_FACTORY_ID);
        assert(factory);
        host_state state = {0};
        const clap_host_t host = {
            .clap_version = CLAP_VERSION_INIT, .name = "Distort GUI test", .vendor = "Local",
            .url = "", .version = "1", .host_data = &state, .get_extension = extension,
            .request_restart = request, .request_process = request, .request_callback = callback_requested,
        };
        const clap_plugin_t *plugin = factory->create_plugin(factory, &host, "local.retro-study.distort");
        assert(plugin && plugin->init(plugin));
        const clap_plugin_gui_t *gui = plugin->get_extension(plugin, CLAP_EXT_GUI);
        const clap_plugin_params_t *params = plugin->get_extension(plugin, CLAP_EXT_PARAMS);
        assert(gui && params);
        const char *api;
        bool floating;
        assert(gui->get_preferred_api(plugin, &api, &floating));
        assert(!strcmp(api, CLAP_WINDOW_API_COCOA) && !floating);
        assert(gui->is_api_supported(plugin, api, false) && !gui->is_api_supported(plugin, api, true));
        assert(!gui->is_api_supported(plugin, CLAP_WINDOW_API_X11, false));
        assert(gui->create(plugin, api, false) && !gui->create(plugin, api, false));

        uint32_t width, height;
        assert(gui->get_size(plugin, &width, &height) && width == 1104 && height == 828);
        clap_gui_resize_hints_t hints;
        assert(gui->can_resize(plugin) && gui->get_resize_hints(plugin, &hints));
        assert(hints.preserve_aspect_ratio && hints.aspect_ratio_width == 4 && hints.aspect_ratio_height == 3);
        NSWindow *window = [[NSWindow alloc] initWithContentRect:NSMakeRect(0, 0, width, height)
                                                     styleMask:NSWindowStyleMaskBorderless
                                                       backing:NSBackingStoreBuffered defer:NO];
        NSView *parent = window.contentView;
        const clap_window_t embed = {.api = api, .cocoa = (__bridge void *)parent};
        assert(gui->set_parent(plugin, &embed) && gui->show(plugin));
        assert(parent.subviews.count == 1);
        NSView *editor = parent.subviews.firstObject;
        assert(!editor.hidden);
        assert(gui->set_size(plugin, 920, 690) && gui->get_size(plugin, &width, &height));
        assert(width == 920 && height == 690);
        assert(gui->set_size(plugin, 1104, 828));

        const struct { __unsafe_unretained NSString *label; clap_id id; double value; } dials[] = {
            {@"Amount", 7000, .68}, {@"Mix", 7001, .84}, {@"Low", 7004, 140}, {@"High", 7005, 12000},
            {@"MAGNITUDE", 7007, .8}, {@"Flux", 7009, .18}, {@"Overload", 7010, .37},
            {@"Input", 7012, 4}, {@"In Width", 7013, 125}, {@"Output", 7014, -3}, {@"Out Width", 7015, 87},
            {@"Low Cut", 7017, 86}, {@"High Cut", 7018, 11000}, {@"Tone", 7021, -.4},
            {@"Varispeed Mix", 7028, .75},
            {@"Compress", 7029, .4}, {@"Echo Amount", 7031, .6},
        };
        for (unsigned i = 0; i < sizeof(dials) / sizeof(*dials); ++i) {
            NSView *dial = labelled(editor, dials[i].label);
            assert(dial);
            [dial setAccessibilityValue:@(dials[i].value)];
            check_value(params, plugin, dials[i].id, dials[i].value);
        }
        const struct { __unsafe_unretained NSString *label; clap_id id; } toggles[] = {
            {@"Enable", 7002}, {@"Bypass", 7003}, {@"Filter mode", 7006}, {@"Oversampling", 7011},
            {@"Echo On", 7030},
        };
        for (unsigned i = 0; i < sizeof(toggles) / sizeof(*toggles); ++i) {
            NSButton *button = (NSButton *)labelled(editor, toggles[i].label);
            assert([button isKindOfClass:NSButton.class]);
            [button performClick:nil];
            check_value(params, plugin, toggles[i].id, 1);
        }
        [(NSButton *)labelled(editor, @"EQ") performClick:nil];
        check_value(params, plugin, 7016, 0);
        [(NSButton *)labelled(editor, @"Clip") performClick:nil];
        check_value(params, plugin, 7025, 0);
        NSPopUpButton *character = (NSPopUpButton *)labelled(editor, @"Distortion character");
        assert(character.numberOfItems == 9);
        [character selectItemWithTag:8];
        [character sendAction:character.action to:character.target];
        check_value(params, plugin, 7008, 8);
        [(NSButton *)labelled(editor, @"Bypass") performClick:nil];

        NSView *frequency = labelled(editor, @"Mid Frequency");
        NSView *midQ = labelled(editor, @"Mid Q");
        assert(frequency && midQ && frequency.hidden && midQ.hidden);
        const struct { __unsafe_unretained NSString *label; clap_id id; } menus[] = {
            {@"Low Cut Slope", 7019}, {@"High Cut Slope", 7020}, {@"Tone Mode", 7022},
        };
        for (unsigned i = 0; i < sizeof(menus) / sizeof(*menus); ++i) {
            NSPopUpButton *menu = (NSPopUpButton *)labelled(editor, menus[i].label);
            assert(menu.numberOfItems == (menus[i].id == 7022 ? 4 : 2) && menu.selectedItem.tag == 0);
            [menu selectItemWithTag:1];
            assert(menu.selectedItem.tag == 1);
            [menu sendAction:menu.action to:menu.target];
            check_value(params, plugin, menus[i].id, 1);
        }
        NSPopUpButton *varispeed = (NSPopUpButton *)labelled(editor, @"Varispeed Rate");
        assert(varispeed.numberOfItems == 4 && varispeed.selectedItem.tag == 0);
        [varispeed selectItemWithTag:2];
        [varispeed sendAction:varispeed.action to:varispeed.target];
        check_value(params, plugin, 7026, 2);
        NSPopUpButton *resync = (NSPopUpButton *)labelled(editor, @"Varispeed Resync");
        assert(resync.numberOfItems == 6 && resync.selectedItem.tag == 3);
        [resync selectItemWithTag:0];
        [resync sendAction:resync.action to:resync.target];
        check_value(params, plugin, 7027, 0);
        assert(!frequency.hidden && !midQ.hidden);
        [frequency setAccessibilityValue:@(1350)];
        [midQ setAccessibilityValue:@(2.5)];
        check_value(params, plugin, 7023, 1350);
        check_value(params, plugin, 7024, 2.5);

        clap_output_events_t output = {.ctx = &state, .try_push = receive};
        params->flush(plugin, NULL, &output);
        const unsigned editor_events = state.events;
        assert(editor_events == 99 && state.requests == editor_events);
        for (unsigned i = 0; i < state.events; i += 3) {
            assert(state.types[i] == CLAP_EVENT_PARAM_GESTURE_BEGIN);
            assert(state.types[i + 1] == CLAP_EVENT_PARAM_VALUE);
            assert(state.types[i + 2] == CLAP_EVENT_PARAM_GESTURE_END);
            assert(state.parameters[i] == state.parameters[i + 1]
                && state.parameters[i] == state.parameters[i + 2]);
        }
        clap_event_param_value_t automation = {
            .header = {sizeof(automation), 0, CLAP_CORE_EVENT_SPACE_ID, CLAP_EVENT_PARAM_VALUE, 0},
            .param_id = 7001, .value = .72, .note_id = -1, .port_index = -1, .channel = -1, .key = -1,
        };
        fputs("Checking host automation refresh\n", stderr);
        const clap_input_events_t input = {.ctx = &automation, .size = one_event, .get = event_at};
        params->flush(plugin, &input, &output);
        check_value(params, plugin, 7001, .72);
        assert(state.callbacks == 1);
        plugin->on_main_thread(plugin);
        assert(fabs([labelled(editor, @"Mix").accessibilityValue doubleValue] - .72) < 1e-5);
        assert(state.events == editor_events);

        automation.param_id = 7022;
        automation.value = 0;
        params->flush(plugin, &input, &output);
        assert(state.callbacks == 2);
        plugin->on_main_thread(plugin);
        NSPopUpButton *toneMode = (NSPopUpButton *)labelled(editor, @"Tone Mode");
        assert(toneMode.selectedItem.tag == 0 && frequency.hidden && midQ.hidden);
        assert(state.events == editor_events);
        NSButton *match = (NSButton *)labelled(editor, @"Match Loudness");
        assert(match && !match.enabled);
        assert(plugin->activate(plugin, 48000, 1, 512));
        assert(plugin->start_processing(plugin));
        float audio[2][512];
        for (unsigned i = 0; i < 512; ++i)
            audio[0][i] = audio[1][i] = .5f * cosf(.11f * i);
        float *channels[] = {audio[0], audio[1]};
        clap_audio_buffer_t stereo = {.data32 = channels, .channel_count = 2};
        const clap_process_t process = {
            .frames_count = 512, .audio_inputs = &stereo, .audio_outputs = &stereo,
            .audio_inputs_count = 1, .audio_outputs_count = 1,
        };
        assert(plugin->process(plugin, &process) == CLAP_PROCESS_CONTINUE);
        plugin->on_main_thread(plugin);
        assert(match.enabled);
        [match performClick:nil];
        assert(!match.enabled);
        params->flush(plugin, NULL, &output);
        assert(state.events == editor_events + 3 && state.parameters[state.events - 2] == 7014);
        assert(labelled(editor, @"Echo Flux") && labelled(editor, @"Grains") && labelled(editor, @"Pitch"));
        const unsigned before_gates = state.events;
        [(NSButton *)labelled(editor, @"Throw") performClick:nil];
        [(NSButton *)labelled(editor, @"Clear") performClick:nil];
        params->flush(plugin, NULL, &output);
        assert(state.events == before_gates + 8);
        for (unsigned i = 0; i < 2; ++i) {
            const unsigned start = before_gates + 4 * i;
            assert(state.types[start] == CLAP_EVENT_PARAM_GESTURE_BEGIN);
            assert(state.types[start + 1] == CLAP_EVENT_PARAM_VALUE);
            assert(state.types[start + 2] == CLAP_EVENT_PARAM_VALUE);
            assert(state.types[start + 3] == CLAP_EVENT_PARAM_GESTURE_END);
            for (unsigned e = start; e < start + 4; ++e)
                assert(state.parameters[e] == 7048 + i);
            check_value(params, plugin, 7048 + i, 0);
        }
        [(NSButton *)labelled(editor, @"Reverse Grains") performClick:nil];
        [(NSButton *)labelled(editor, @"Invert Grain Pitch") performClick:nil];
        params->flush(plugin, NULL, &output);
        check_value(params, plugin, 7053, 1);
        check_value(params, plugin, 7054, 1);
        NSPopUpButton *spaceType = (NSPopUpButton *)labelled(editor, @"Space Type");
        assert(spaceType.numberOfItems == 33 && spaceType.selectedItem.tag == 0);
        [spaceType selectItemWithTag:1];
        [spaceType sendAction:spaceType.action to:spaceType.target];
        check_value(params, plugin, 7067, 1);
        assert(labelled(editor, @"Digital Amount") && labelled(editor, @"Echo Digital") && labelled(editor, @"Drive"));
        assert(labelled(editor, @"Digital On") && labelled(editor, @"Digital Filter Mode"));
        NSView *spaceAmount = labelled(editor, @"Space Amount");
        NSView *echoSpace = labelled(editor, @"Echo Space");
        assert(spaceAmount && echoSpace && labelled(editor, @"Space Low Cut"));
        [spaceAmount setAccessibilityValue:@.35];
        [echoSpace setAccessibilityValue:@.25];
        [(NSButton *)labelled(editor, @"Space On") performClick:nil];
        check_value(params, plugin, 7055, 1);
        check_value(params, plugin, 7056, .35);
        check_value(params, plugin, 7062, .25);

        plugin->stop_processing(plugin);
        plugin->deactivate(plugin);

        fputs("Rendering the editor\n", stderr);
        NSBitmapImageRep *bitmap = [editor bitmapImageRepForCachingDisplayInRect:editor.bounds];
        assert(bitmap);
        [editor cacheDisplayInRect:editor.bounds toBitmapImageRep:bitmap];
        NSData *png = [bitmap representationUsingType:NSBitmapImageFileTypePNG properties:@{}];
        assert(png.length > 20000);
        assert([png writeToFile:[NSString stringWithUTF8String:argv[2]] atomically:YES]);
        fputs("Closing the editor\n", stderr);
        assert(gui->hide(plugin) && editor.hidden);
        assert(gui->show(plugin));
        gui->destroy(plugin);
        assert(parent.subviews.count == 0 && !gui->get_size(plugin, &width, &height));
        plugin->destroy(plugin);
        entry->deinit();
    }
    assert(dlclose(library) == 0);
}
