#include "pch.h"

#include "dispatcher.h"

#include <thread>

namespace kannu::app {

namespace dispatching = winrt::Microsoft::UI::Dispatching;

AppDispatcher::AppDispatcher(dispatching::DispatcherQueue queue) : queue_(std::move(queue)) {}

void AppDispatcher::background(std::function<void()> work) {
    auto* job = new std::function<void()>(std::move(work));
    const auto run = [](PTP_CALLBACK_INSTANCE instance, void* context) {
        // Marmot answers in seconds, so the pool may add threads for the others meanwhile.
        CallbackMayRunLong(instance);
        std::unique_ptr<std::function<void()>> body(static_cast<std::function<void()>*>(context));
        (*body)();
    };
    if (!TrySubmitThreadpoolCallback(run, job, nullptr)) {
        std::thread([job] {
            std::unique_ptr<std::function<void()>> body(job);
            (*body)();
        }).detach();
    }
}

void AppDispatcher::post(std::function<void()> work) {
    // Once the window's thread has stopped, the work is dropped.
    queue_.TryEnqueue([work = std::move(work)] { work(); });
}

void AppDispatcher::after(std::chrono::milliseconds delay, std::function<void()> work) {
    auto timer = queue_.CreateTimer();
    timer.Interval(delay);
    timer.IsRepeating(false);
    auto job = std::make_shared<std::function<void()>>(std::move(work));
    timer.Tick([this, job](dispatching::DispatcherQueueTimer const& sender,
                           winrt::Windows::Foundation::IInspectable const&) {
        const auto keep = job;
        const auto ticked = sender;
        ticked.Stop();
        std::erase(timers_, ticked);
        // The list may have held the last reference, and a timer may not go before its tick is over.
        queue_.TryEnqueue([ticked] {});
        (*keep)();
    });
    timers_.push_back(timer);
    timer.Start();
}

}  // namespace kannu::app
