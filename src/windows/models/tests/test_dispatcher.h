#pragma once

#include <chrono>
#include <functional>
#include <mutex>
#include <thread>
#include <utility>
#include <vector>

#include "kannu/win/view_model.h"

namespace kannu::win::test {

// Runs background work on threads of its own and keeps what goes to the app's thread until the
// test runs it, so the test's own thread plays the app's thread. Declared before the models in
// a test, it outlives them, and it waits for its threads before it goes.
class TestDispatcher final : public Dispatcher {
public:
    using Clock = std::chrono::steady_clock;

    ~TestDispatcher() override {
        for (;;) {
            std::vector<std::thread> threads;
            {
                std::lock_guard lock(mutex_);
                threads.swap(threads_);
            }
            if (threads.empty()) break;
            for (auto& thread : threads) thread.join();
        }
    }

    void background(std::function<void()> work) override {
        std::lock_guard lock(mutex_);
        threads_.emplace_back(std::move(work));
    }
    void post(std::function<void()> work) override {
        std::lock_guard lock(mutex_);
        due_.emplace_back(Clock::now(), std::move(work));
    }
    void after(std::chrono::milliseconds delay, std::function<void()> work) override {
        std::lock_guard lock(mutex_);
        due_.emplace_back(Clock::now() + delay, std::move(work));
    }

    // Runs, on the calling thread, everything whose time has come.
    void runDue() {
        std::vector<std::function<void()>> ready;
        {
            std::lock_guard lock(mutex_);
            const auto now = Clock::now();
            std::erase_if(due_, [&](auto& item) {
                if (item.first > now) return false;
                ready.push_back(std::move(item.second));
                return true;
            });
        }
        for (auto& work : ready) work();
    }

    // Runs what comes due until the condition holds, for up to two seconds.
    bool eventually(const std::function<bool()>& condition) {
        for (int i = 0; i < 400; ++i) {
            if (condition()) return true;
            runDue();
            std::this_thread::sleep_for(std::chrono::milliseconds(5));
        }
        return condition();
    }

private:
    std::mutex mutex_;
    std::vector<std::thread> threads_;
    std::vector<std::pair<Clock::time_point, std::function<void()>>> due_;
};

}  // namespace kannu::win::test
