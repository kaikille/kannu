#pragma once

#include <condition_variable>
#include <memory>
#include <mutex>
#include <set>

namespace kannu::models {

// The calls to this device's rooms that are on their way, such as a join. Each runs on the thread
// pool and may wait for relays, so signing out and closing the app have to wait for those before
// it: a join that ends after the leave would leave the device in the room.
class RoomCalls : public std::enable_shared_from_this<RoomCalls> {
public:
    // One call, on its way for as long as this is there.
    class Call {
    public:
        Call(std::shared_ptr<RoomCalls> calls, int number)
            : calls_(std::move(calls)), number_(number) {}
        ~Call() { calls_->end(number_); }
        Call(const Call&) = delete;
        Call& operator=(const Call&) = delete;

        // Blocks until every call begun before this one has ended. The thread pool starts its jobs
        // in their order, so by then those have a thread of their own.
        void waitForEarlier() const {
            std::unique_lock lock(calls_->mutex_);
            calls_->ended_.wait(lock, [this] { return *calls_->running_.begin() == number_; });
        }

    private:
        const std::shared_ptr<RoomCalls> calls_;
        const int number_;
    };

    // Call it as the person decides, before the work waits for a thread.
    std::shared_ptr<const Call> begin() {
        std::lock_guard lock(mutex_);
        const int number = ++last_;
        running_.insert(number);
        return std::make_shared<const Call>(shared_from_this(), number);
    }
    bool areRunning() {
        std::lock_guard lock(mutex_);
        return !running_.empty();
    }

private:
    void end(int number) {
        {
            std::lock_guard lock(mutex_);
            running_.erase(number);
        }
        ended_.notify_all();
    }

    std::mutex mutex_;
    std::condition_variable ended_;
    std::set<int> running_;
    int last_ = 0;
};

}  // namespace kannu::models
