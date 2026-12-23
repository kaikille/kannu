#pragma once

#include <condition_variable>
#include <mutex>

namespace kannu::test {

// Holds whoever passes while it is shut.
class Gate {
public:
    Gate() = default;
    // A test may end while it is shut, as one that fails does.
    ~Gate() {
        open();
        std::unique_lock lock(mutex_);
        changed_.wait(lock, [this] { return waiting_ == 0; });
    }
    Gate(const Gate&) = delete;
    Gate& operator=(const Gate&) = delete;

    void shut() {
        std::lock_guard lock(mutex_);
        isShut_ = true;
    }
    void open() {
        std::lock_guard lock(mutex_);
        isShut_ = false;
        changed_.notify_all();
    }
    void pass() {
        std::unique_lock lock(mutex_);
        ++waiting_;
        changed_.wait(lock, [this] { return !isShut_; });
        --waiting_;
        changed_.notify_all();
    }
    bool holdsOne() {
        std::lock_guard lock(mutex_);
        return waiting_ > 0;
    }

private:
    std::mutex mutex_;
    std::condition_variable changed_;
    bool isShut_ = false;
    int waiting_ = 0;
};

}  // namespace kannu::test
