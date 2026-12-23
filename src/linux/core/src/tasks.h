#pragma once

#include <chrono>
#include <condition_variable>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <thread>
#include <utility>
#include <vector>

namespace kannu {

// Threads of an object's own. Every wait of after() is one thread's, however many there are. stop()
// ends the waits and joins every thread; work handed over after that does not run. Never stopped
// from one of its own threads.
class Tasks {
public:
    Tasks() = default;
    ~Tasks() { stop(); }

    Tasks(const Tasks&) = delete;
    Tasks& operator=(const Tasks&) = delete;

    void spawn(std::function<void()> work) {
        std::lock_guard lock(mutex_);
        start(std::move(work));
    }

    void after(std::chrono::milliseconds delay, std::function<void()> work) {
        std::lock_guard lock(mutex_);
        if (isStopping_) return;
        waits_.emplace(std::chrono::steady_clock::now() + delay, std::move(work));
        if (!timer_.joinable()) timer_ = std::thread([this] { runWaits(); });
        changed_.notify_all();
    }

    void stop() {
        std::vector<std::pair<std::thread, std::shared_ptr<bool>>> running;
        std::thread timer;
        {
            std::lock_guard lock(mutex_);
            isStopping_ = true;
            waits_.clear();
            running.swap(tasks_);
            timer.swap(timer_);
        }
        changed_.notify_all();
        if (timer.joinable()) timer.join();
        for (auto& [thread, done] : running) thread.join();
    }

private:
    // Called with the lock held.
    void start(std::function<void()> work) {
        if (isStopping_) return;
        std::erase_if(tasks_, [](auto& task) {
            if (!*task.second) return false;
            task.first.join();
            return true;
        });
        auto done = std::make_shared<bool>(false);
        tasks_.emplace_back(std::thread([this, work = std::move(work), done] {
                                try {
                                    work();
                                } catch (...) {
                                }
                                std::lock_guard lock(mutex_);
                                *done = true;
                            }),
                            done);
    }

    void runWaits() {
        std::unique_lock lock(mutex_);
        while (!isStopping_) {
            if (waits_.empty()) {
                changed_.wait(lock);
                continue;
            }
            const auto due = waits_.begin()->first;
            if (std::chrono::steady_clock::now() < due) {
                changed_.wait_until(lock, due);
                continue;
            }
            auto work = std::move(waits_.begin()->second);
            waits_.erase(waits_.begin());
            start(std::move(work));
        }
    }

    std::mutex mutex_;
    std::condition_variable changed_;
    bool isStopping_ = false;
    std::vector<std::pair<std::thread, std::shared_ptr<bool>>> tasks_;
    std::thread timer_;
    std::multimap<std::chrono::steady_clock::time_point, std::function<void()>> waits_;
};

}  // namespace kannu
