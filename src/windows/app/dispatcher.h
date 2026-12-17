#pragma once

#include "kannu/win/view_model.h"

namespace kannu::app {

// Runs the view models' work on the thread pool and hands it back on the window's thread.
class AppDispatcher final : public kannu::win::Dispatcher {
public:
    explicit AppDispatcher(winrt::Microsoft::UI::Dispatching::DispatcherQueue queue);

    void background(std::function<void()> work) override;
    void post(std::function<void()> work) override;
    void after(std::chrono::milliseconds delay, std::function<void()> work) override;

private:
    winrt::Microsoft::UI::Dispatching::DispatcherQueue queue_;
    std::vector<winrt::Microsoft::UI::Dispatching::DispatcherQueueTimer> timers_;
};

}  // namespace kannu::app
