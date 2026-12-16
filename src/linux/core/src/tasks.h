#pragma once

#include <chrono>
#include <condition_variable>
#include <functional>
#include <memory>
#include <mutex>
#include <thread>
#include <utility>
#include <vector>

namespace kannu {

// Threads of an object's own, as VoiceRoom keeps them. stop() wakes every wait of after() and
// joins every thread; work handed over after that does not run. Never stopped from one of its
// own threads.
class Tasks {
public:
    Tasks() = default;
    ~Tasks() { stop(); }

    Tasks(const Tasks&) = delete;
    Tasks& operator=(const Tasks&) = delete;

    void spawn(std::function<void()> work) {
        std::lock_guard lock(mutex_);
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

    void after(std::chrono::milliseconds delay, std::function<void()> work) {
        spawn([this, delay, work = std::move(work)] {
            {
                std::unique_lock lock(mutex_);
                if (stopping_.wait_for(lock, delay, [this] { return isStopping_; })) return;
            }
            work();
        });
    }

    void stop() {
        std::vector<std::pair<std::thread, std::shared_ptr<bool>>> running;
        {
            std::lock_guard lock(mutex_);
            isStopping_ = true;
            running.swap(tasks_);
        }
        stopping_.notify_all();
        for (auto& [thread, done] : running) thread.join();
    }

private:
    std::mutex mutex_;
    std::condition_variable stopping_;
    bool isStopping_ = false;
    std::vector<std::pair<std::thread, std::shared_ptr<bool>>> tasks_;
};

}  // namespace kannu
