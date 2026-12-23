#include "pulse_devices.h"

#include <dlfcn.h>
#include <pulse/pulseaudio.h>

#include <chrono>
#include <type_traits>
#include <utility>

namespace kannu_webrtc {

namespace {

constexpr auto answerTimeout = std::chrono::seconds(2);

// libpulse as WebRTC takes it: loaded when it is first needed, never linked.
struct Pulse {
#define KANNU_PULSE(name) decltype(&::pa_##name) name = nullptr
    KANNU_PULSE(mainloop_new);
    KANNU_PULSE(mainloop_free);
    KANNU_PULSE(mainloop_get_api);
    KANNU_PULSE(mainloop_prepare);
    KANNU_PULSE(mainloop_poll);
    KANNU_PULSE(mainloop_dispatch);
    KANNU_PULSE(context_new);
    KANNU_PULSE(context_connect);
    KANNU_PULSE(context_disconnect);
    KANNU_PULSE(context_unref);
    KANNU_PULSE(context_get_state);
    KANNU_PULSE(context_get_source_info_list);
    KANNU_PULSE(context_get_sink_info_list);
    KANNU_PULSE(operation_get_state);
    KANNU_PULSE(operation_unref);
#undef KANNU_PULSE
    bool isLoaded = false;

    Pulse() {
        void* library = dlopen("libpulse.so.0", RTLD_NOW | RTLD_LOCAL);
        if (!library) return;
        const auto load = [library](auto& function, const char* name) {
            function = reinterpret_cast<std::decay_t<decltype(function)>>(dlsym(library, name));
            return function != nullptr;
        };
#define KANNU_PULSE(name) load(name, "pa_" #name)
        isLoaded = KANNU_PULSE(mainloop_new) && KANNU_PULSE(mainloop_free) &&
                   KANNU_PULSE(mainloop_get_api) && KANNU_PULSE(mainloop_prepare) &&
                   KANNU_PULSE(mainloop_poll) && KANNU_PULSE(mainloop_dispatch) &&
                   KANNU_PULSE(context_new) && KANNU_PULSE(context_connect) &&
                   KANNU_PULSE(context_disconnect) && KANNU_PULSE(context_unref) &&
                   KANNU_PULSE(context_get_state) && KANNU_PULSE(context_get_source_info_list) &&
                   KANNU_PULSE(context_get_sink_info_list) && KANNU_PULSE(operation_get_state) &&
                   KANNU_PULSE(operation_unref);
#undef KANNU_PULSE
    }
};

std::string text(const char* value) {
    return value ? value : "";
}

void addSource(pa_context*, const pa_source_info* source, int end, void* list) {
    if (end == 0 && source->monitor_of_sink == PA_INVALID_INDEX)
        static_cast<std::vector<PulseDevice>*>(list)->push_back(
            {text(source->name), text(source->description), source->index});
}

void addSink(pa_context*, const pa_sink_info* sink, int end, void* list) {
    if (end == 0)
        static_cast<std::vector<PulseDevice>*>(list)->push_back(
            {text(sink->name), text(sink->description), sink->index});
}

}  // namespace

PulseAnswer pulseDevices(PulseDevices& found) {
    static const Pulse pulse;
    if (!pulse.isLoaded) return PulseAnswer::noServer;
    pa_mainloop* loop = pulse.mainloop_new();
    if (!loop) return PulseAnswer::noServer;
    pa_context* context = pulse.context_new(pulse.mainloop_get_api(loop), "Kannu");

    const auto deadline = std::chrono::steady_clock::now() + answerTimeout;
    auto answer = PulseAnswer::noServer;
    const auto waitFor = [&](const auto& isDone) {
        while (!isDone()) {
            const auto left = std::chrono::duration_cast<std::chrono::microseconds>(
                deadline - std::chrono::steady_clock::now());
            if (left.count() <= 0) {
                answer = PulseAnswer::noAnswer;
                return false;
            }
            if (pulse.mainloop_prepare(loop, int(left.count())) < 0 ||
                pulse.mainloop_poll(loop) < 0 || pulse.mainloop_dispatch(loop) < 0)
                return false;
        }
        return true;
    };
    const auto isUp = [&] { return pulse.context_get_state(context) == PA_CONTEXT_READY; };
    const auto finish = [&](pa_operation* operation) {
        if (!operation) return false;
        const bool done = waitFor([&] {
            return pulse.operation_get_state(operation) != PA_OPERATION_RUNNING ||
                   !PA_CONTEXT_IS_GOOD(pulse.context_get_state(context));
        });
        pulse.operation_unref(operation);
        return done && isUp();
    };

    if (context && pulse.context_connect(context, nullptr, PA_CONTEXT_NOAUTOSPAWN, nullptr) == 0 &&
        waitFor([&] {
            return isUp() || !PA_CONTEXT_IS_GOOD(pulse.context_get_state(context));
        }) &&
        isUp()) {
        PulseDevices all;
        if (finish(pulse.context_get_source_info_list(context, addSource, &all.sources)) &&
            finish(pulse.context_get_sink_info_list(context, addSink, &all.sinks))) {
            found = std::move(all);
            answer = PulseAnswer::devices;
        }
    }
    if (context) {
        pulse.context_disconnect(context);
        pulse.context_unref(context);
    }
    pulse.mainloop_free(loop);
    return answer;
}

}  // namespace kannu_webrtc
