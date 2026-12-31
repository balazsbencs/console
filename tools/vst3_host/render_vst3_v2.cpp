#include "public.sdk/source/vst/hosting/hostclasses.h"
#include "public.sdk/source/vst/hosting/module.h"
#include "public.sdk/source/vst/hosting/parameterchanges.h"
#include "public.sdk/source/vst/hosting/plugprovider.h"
#include "public.sdk/source/vst/utility/stringconvert.h"
#include "pluginterfaces/vst/ivstaudioprocessor.h"
#include "pluginterfaces/vst/ivstprocesscontext.h"
#include "pluginterfaces/vst/vstspeaker.h"
#include "../render_transport_v2.h"

#include <algorithm>
#include <cmath>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <memory>
#include <stdexcept>
#include <unordered_set>
#include <vector>

using namespace Steinberg;
using namespace Steinberg::Vst;

namespace {
struct Change { int64 sample; ParamID id; double normalized; };

void require(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}

std::vector<Change> readChanges(const char* path, int64 frames,
                                const std::unordered_set<ParamID>& parameters) {
    std::ifstream file(path);
    require(file.is_open(), "Cannot open VST3 control file");
    std::vector<Change> changes;
    while (file >> std::ws && file.peek() != std::char_traits<char>::eof()) {
        Change change {};
        require(bool(file >> change.sample >> change.id >> change.normalized), "Malformed VST3 control");
        require(change.sample >= -1 && change.sample < frames &&
                (changes.empty() || change.sample >= changes.back().sample), "Invalid VST3 event time/order");
        require(std::isfinite(change.normalized) && change.normalized >= 0 && change.normalized <= 1,
                "VST3 control requires normalized value in [0,1]");
        require(parameters.count(change.id) != 0, "Unknown VST3 parameter ID");
        require(changes.size() < 65536, "Too many VST3 control events");
        changes.push_back(change);
    }
    return changes;
}

void put(ParameterChanges& queue, const Change& change, int32 offset) {
    int32 index = 0;
    auto parameter = queue.addParameterData(change.id, index);
    require(parameter && parameter->addPoint(offset, change.normalized, index) == kResultOk,
            "VST3 parameter queue rejected event");
}

int run(int argc, char** argv) {
    auto closeFile = [](FILE* file) { fclose(file); };
    std::unique_ptr<FILE, decltype(closeFile)> transportScript(nullptr, closeFile);
    if (argc >= 12 && std::string(argv[argc - 2]) == "--transport-events") {
        transportScript.reset(fopen(argv[argc - 1], "r"));
        require(bool(transportScript), "Cannot open VST3 transport events");
        argc -= 2;
    }
    const bool scan = argc == 3 && std::string(argv[2]) == "--parameters";
    require(scan || argc == 10,
            "Usage: render_vst3_v2 plugin.vst3 --parameters | input.f32 output.f32 controls.tsv rate block tempo start_beats playing [--transport-events FILE]");
    std::string error;
    auto module = VST3::Hosting::Module::create(argv[1], error);
    if (!module) throw std::runtime_error(error);
    auto host = owned(new HostApplication);
    PluginContextFactory::instance().setPluginContext(host);
    const auto& factory = module->getFactory();
    factory.setHostContext(host);
    auto classes = factory.classInfos();
    auto selected = std::find_if(classes.begin(), classes.end(), [](const auto& item) {
        return item.category() == kVstAudioEffectClass;
    });
    require(selected != classes.end(), "VST3 bundle has no audio effect");
    require(std::none_of(std::next(selected), classes.end(), [](const auto& item) {
        return item.category() == kVstAudioEffectClass;
    }), "Expected exactly one VST3 audio effect");
    PlugProvider provider(factory, *selected);
    require(provider.initialize(), "VST3 component initialization failed");
    auto component = provider.getComponentPtr();
    auto controller = provider.getControllerPtr();
    require(bool(component) && bool(controller), "No VST3 processor/controller pair");
    std::unordered_set<ParamID> parameters;
    for (int32 i = 0; i < controller->getParameterCount(); ++i) {
        ParameterInfo info {};
        require(controller->getParameterInfo(i, info) == kResultOk, "VST3 parameter scan failed");
        if (!(info.flags & ParameterInfo::kIsReadOnly)) parameters.insert(info.id);
        if (scan)
            std::cout << i << '\t' << info.id << '\t' << std::setprecision(17)
                      << info.defaultNormalizedValue << '\t' << info.flags << '\t'
                      << Steinberg::Vst::StringConvert::convert(info.title) << '\n';
    }
    if (scan) return 0;

    const double rate = std::stod(argv[5]);
    const int32 size = std::stoi(argv[6]);
    const double tempo = std::stod(argv[7]), beat = std::stod(argv[8]);
    const bool playing = std::stoi(argv[9]) != 0;
    require(std::isfinite(rate) && rate >= 1000 && rate <= 1536000 && size > 0 && size <= 8192 &&
            std::isfinite(tempo) && tempo > 0 && std::isfinite(beat) && std::abs(beat) < 1000000,
            "Invalid VST3 render context");
    std::ifstream source(argv[2], std::ios::binary | std::ios::ate);
    auto bytes = static_cast<std::streamoff>(source.tellg());
    require(bytes > 0 && bytes % 8 == 0 && bytes <= 134217728, "Invalid VST3 input size");
    int64 frames = bytes / 8;
    rs_render_transport transport{0, tempo, beat, beat * 60 / tempo, playing}, next{};
    int haveNext = rs_render_transport_read(transportScript.get(), &next, 0, frames, rate);
    require(haveNext >= 0 && rs_render_transport_valid(transport, haveNext ? next.frame : frames, rate),
            "Invalid VST3 transport events or position");
    int64 projectStart = std::llround(static_cast<long double>(transport.seconds) * rate);
    source.seekg(0);
    auto changes = readChanges(argv[4], frames, parameters);
    std::vector<float> io(static_cast<size_t>(size) * 2), input[2], output[2];
    for (int c = 0; c < 2; ++c) { input[c].resize(size); output[c].resize(size); }
    float* ip[] = {input[0].data(), input[1].data()};
    float* op[] = {output[0].data(), output[1].data()};
    AudioBusBuffers in {}, out {};
    in.numChannels = out.numChannels = 2;
    in.channelBuffers32 = ip;
    out.channelBuffers32 = op;
    FUnknownPtr<IAudioProcessor> processor(component);
    require(bool(processor) && processor->canProcessSampleSize(kSample32) == kResultOk,
            "VST3 effect does not accept float32");
    require(component->getBusCount(kAudio, kInput) == 1 && component->getBusCount(kAudio, kOutput) == 1,
            "Reference renderer requires one main audio bus in each direction");
    SpeakerArrangement stereoIn = SpeakerArr::kStereo, stereoOut = SpeakerArr::kStereo;
    require(processor->setBusArrangements(&stereoIn, 1, &stereoOut, 1) == kResultOk &&
            component->activateBus(kAudio, kInput, 0, true) == kResultOk &&
            component->activateBus(kAudio, kOutput, 0, true) == kResultOk, "VST3 stereo setup failed");
    ProcessSetup setup {kOffline, kSample32, size, rate};
    require(processor->setupProcessing(setup) == kResultOk, "VST3 offline setup failed");
    size_t cursor = 0;
    ParameterChanges pending(static_cast<int32>(parameters.size()));
    while (cursor < changes.size() && changes[cursor].sample == -1) {
        const auto& change = changes[cursor++];
        require(controller->setParamNormalized(change.id, change.normalized) == kResultOk,
                "VST3 controller rejected initial value");
        put(pending, change, 0);
    }
    require(component->setActive(true) == kResultOk && processor->setProcessing(true) == kResultOk,
            "VST3 start failed");
    ProcessContext context {};
    context.state = ProcessContext::kTempoValid | ProcessContext::kProjectTimeMusicValid |
                    ProcessContext::kContTimeValid | ProcessContext::kTimeSigValid;
    if (playing) context.state |= ProcessContext::kPlaying;
    context.sampleRate = rate;
    context.tempo = tempo;
    context.projectTimeMusic = beat;
    context.projectTimeSamples = projectStart;
    context.timeSigNumerator = context.timeSigDenominator = 4;
    ProcessData data {};
    data.processMode = kOffline;
    data.symbolicSampleSize = kSample32;
    data.processContext = &context;
    data.inputParameterChanges = &pending;
    if (cursor) require(processor->process(data) == kResultOk, "VST3 initial parameter flush failed");
    const uint32 latency = processor->getLatencySamples();
    data.inputs = &in;
    data.outputs = &out;
    data.numInputs = data.numOutputs = 1;

    std::ofstream destination(argv[3], std::ios::binary | std::ios::trunc);
    require(destination.is_open(), "Cannot open VST3 output file");
    unsigned transportUpdates = 0;
    for (int64 at = 0; at < frames;) {
        if (haveNext && at == next.frame) {
            transport = next;
            haveNext = rs_render_transport_read(transportScript.get(), &next, transport.frame, frames, rate);
            require(haveNext >= 0 && rs_render_transport_valid(transport, haveNext ? next.frame : frames, rate),
                    "Invalid VST3 transport events or position");
            projectStart = std::llround(static_cast<long double>(transport.seconds) * rate);
            context.tempo = transport.tempo;
            if (transport.playing) context.state |= ProcessContext::kPlaying;
            else context.state &= ~ProcessContext::kPlaying;
            ++transportUpdates;
        }
        const auto count = static_cast<int32>(std::min<int64>(size, (haveNext ? next.frame : frames) - at));
        pending.clearQueue();
        while (cursor < changes.size() && changes[cursor].sample < at + count) {
            const auto& change = changes[cursor++];
            put(pending, change, static_cast<int32>(change.sample - at));
        }
        require(bool(source.read(reinterpret_cast<char*>(io.data()), count * 8)), "VST3 input read failed");
        in.silenceFlags = 3;
        out.silenceFlags = 0;
        for (int c = 0; c < 2; ++c) {
            for (int32 i = 0; i < count; ++i) {
                float x = io[2 * i + c];
                require(std::isfinite(x), "Nonfinite VST3 input");
                if (x != 0) in.silenceFlags &= ~(uint64(1) << c);
                ip[c][i] = x;
                op[c][i] = 0;
            }
        }
        data.numSamples = count;
        const int64 elapsed = transport.playing ? at - transport.frame : 0;
        context.projectTimeSamples = projectStart + elapsed;
        context.continousTimeSamples = at;
        context.projectTimeMusic = transport.beats + elapsed * transport.tempo / (60 * rate);
        require(processor->process(data) == kResultOk, "VST3 render failed");
        require(processor->getLatencySamples() == latency, "VST3 latency changed during render");
        for (int32 i = 0; i < count; ++i) for (int c = 0; c < 2; ++c) {
            require(std::isfinite(op[c][i]), "Nonfinite VST3 output");
            io[2 * i + c] = op[c][i];
        }
        require(bool(destination.write(reinterpret_cast<const char*>(io.data()), count * 8)), "VST3 output write failed");
        at += count;
    }
    require(processor->setProcessing(false) == kResultOk && component->setActive(false) == kResultOk,
            "VST3 stop failed");
    destination.close();
    require(bool(destination), "VST3 output close failed");
    std::cout << "{\"frames\":" << frames << ",\"latency_samples\":" << latency
              << ",\"transport_updates\":" << transportUpdates << "}\n";
    return 0;
}
}

int main(int argc, char** argv) {
    const unsigned check = 1;
    try {
        require(*reinterpret_cast<const unsigned char*>(&check) == 1, "Little-endian host required");
        return run(argc, argv);
    } catch (const std::exception& e) {
        std::cerr << e.what() << '\n';
        return 1;
    }
}
