#pragma once

#include <chrono>
#include <functional>
#include <utility>

#include "kannu/uptime.h"

namespace kannu {

// Whether the app has been without a relay for so long that it says so. The app looks for one each
// interval. Called on the app's thread.
class ConnectionWatch {
public:
    using Clock = std::function<std::chrono::milliseconds()>;
    static constexpr std::chrono::milliseconds interval{5000};

    explicit ConnectionWatch(Clock clock = uptime) : clock_(std::move(clock)), last_(clock_()) {}

    // Neither a start nor a short break shows.
    bool isLost() const { return isLost_; }

    void look(bool isConnected) {
        const auto now = clock_();
        // The app was paused, and its connections had no time to come back yet.
        if (now - last_ > 2 * interval) misses_ = 0;
        last_ = now;
        misses_ = isConnected ? 0 : misses_ + 1;
        // After a pause too, the line goes only once a relay is there.
        isLost_ = misses_ >= patience || (isLost_ && misses_ > 0);
    }

private:
    static constexpr int patience = 4;

    Clock clock_;
    std::chrono::milliseconds last_;
    int misses_ = 0;
    bool isLost_ = false;
};

}  // namespace kannu
