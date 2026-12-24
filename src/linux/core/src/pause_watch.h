#pragma once

#include <chrono>
#include <functional>
#include <optional>
#include <utility>

#include "kannu/uptime.h"

namespace kannu {

// Notices that the app did not run for a while, as when the computer slept, by the time between
// two looks at the clock. A room then says its join again. Called under the room's lock.
class PauseWatch {
public:
    using Clock = std::function<std::chrono::milliseconds()>;

    PauseWatch(std::chrono::milliseconds longest, Clock clock)
        : longest_(longest), clock_(clock ? std::move(clock) : Clock(uptime)) {}

    void start() {
        last_ = clock_();
        until_.reset();
    }

    // Whether a pause of more than `longest` ended no longer ago than that, and no join answered it.
    bool look() {
        const auto now = clock_();
        if (now - last_ > longest_) until_ = now + longest_;
        if (until_ && now > *until_) until_.reset();
        last_ = now;
        return until_.has_value();
    }

    // Has a join said as after a pause that ends now.
    void ask() { until_ = clock_() + longest_; }
    void answer() { until_.reset(); }

    std::chrono::milliseconds now() const { return clock_(); }
    // The time of the newest look, or of the start.
    std::chrono::milliseconds lastLook() const { return last_; }

private:
    const std::chrono::milliseconds longest_;
    const Clock clock_;
    std::chrono::milliseconds last_{0};
    std::optional<std::chrono::milliseconds> until_;
};

}  // namespace kannu
