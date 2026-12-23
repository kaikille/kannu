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

    ~TestDispatcher() override { finish(); }

    void background(std::function<void()> work) override {
        std::lock_guard lock(mutex_);
        if (isHeld_)
            held_.push_back(std::move(work));
        else
            threads_.emplace_back(std::move(work));
    }
    // Keeps what goes to the background until letGo, as while every thread is busy.
    void hold() {
        std::lock_guard lock(mutex_);
        isHeld_ = true;
    }
    // Starts what was kept, the last first, since the background promises no order.
    void letGo() {
        std::lock_guard lock(mutex_);
        isHeld_ = false;
        for (; !held_.empty(); held_.pop_back()) threads_.emplace_back(std::move(held_.back()));
    }
    // Runs what was kept first, to its end, and goes on keeping the rest.
    void runFirstKept() {
        std::function<void()> work;
        {
            std::lock_guard lock(mutex_);
            work = std::move(held_.front());
            held_.erase(held_.begin());
        }
        work();
    }
    // Waits for all that runs in the background.
    void finish() {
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
    void post(std::function<void()> work) override {
        std::lock_guard lock(mutex_);
        due_.emplace_back(Clock::now(), std::move(work));
    }
    void after(std::chrono::milliseconds delay, std::function<void()> work) override {
        std::lock_guard lock(mutex_);
        due_.emplace_back(Clock::now() + delay, std::move(work));
    }

    // Makes what was put off come due sooner, as if the time had passed.
    void skip(std::chrono::milliseconds time) {
        std::lock_guard lock(mutex_);
        for (auto& [due, work] : due_) due -= time;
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

    // Runs what comes due until the condition holds, for a while that no test needs unless it
    // fails.
    bool eventually(const std::function<bool()>& condition) {
        const auto deadline = Clock::now() + std::chrono::seconds(10);
        while (!condition()) {
            if (Clock::now() > deadline) return false;
            runDue();
            std::this_thread::sleep_for(std::chrono::milliseconds(5));
        }
        return true;
    }

private:
    std::mutex mutex_;
    std::vector<std::thread> threads_;
    std::vector<std::function<void()>> held_;
    bool isHeld_ = false;
    std::vector<std::pair<Clock::time_point, std::function<void()>>> due_;
};

}  // namespace kannu::win::test
