#pragma once

#include <chrono>
#include <condition_variable>
#include <functional>
#include <future>
#include <map>
#include <memory>
#include <mutex>
#include <thread>
#include <utility>

namespace kannu::win {

// A thread that runs what it is given, in order and each at its time, until it is stopped.
class Loop {
public:
    using Clock = std::chrono::steady_clock;

    Loop() : thread_([this] { run(); }) {}
    ~Loop() { stop(); }

    void post(std::function<void()> work) { after(std::chrono::milliseconds(0), std::move(work)); }

    void after(std::chrono::milliseconds delay, std::function<void()> work) {
        at(Clock::now() + delay, std::move(work));
    }

    void at(Clock::time_point time, std::function<void()> work) {
        {
            std::lock_guard lock(mutex_);
            if (isStopped_) return;
            due_.emplace(time, std::move(work));
        }
        wake_.notify_one();
    }

    // Runs body on the thread and waits for it.
    void perform(const std::function<void()>& body) {
        if (std::this_thread::get_id() == thread_.get_id()) return body();
        const auto done = std::make_shared<std::promise<void>>();
        post([&body, done] {
            body();
            done->set_value();
        });
        done->get_future().wait();
    }

    // Called by its owner alone, once nothing it waits for is left.
    void stop() {
        std::multimap<Clock::time_point, std::function<void()>> dropped;
        {
            std::lock_guard lock(mutex_);
            isStopped_ = true;
            dropped.swap(due_);
        }
        wake_.notify_one();
        if (thread_.joinable()) thread_.join();
    }

private:
    void run() {
        std::unique_lock lock(mutex_);
        while (!isStopped_) {
            if (due_.empty()) {
                wake_.wait(lock);
                continue;
            }
            const auto first = due_.begin()->first;
            if (first > Clock::now()) {
                wake_.wait_until(lock, first);
                continue;
            }
            auto work = std::move(due_.extract(due_.begin()).mapped());
            lock.unlock();
            work();
            work = nullptr;
            lock.lock();
        }
    }

    std::mutex mutex_;
    std::condition_variable wake_;
    std::multimap<Clock::time_point, std::function<void()>> due_;
    bool isStopped_ = false;
    std::thread thread_;
};

}  // namespace kannu::win
