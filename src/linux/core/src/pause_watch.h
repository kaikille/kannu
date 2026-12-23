#pragma once

#include <chrono>
#include <functional>
#include <optional>
#include <utility>

#ifndef _WIN32
#include <time.h>
#endif

namespace kannu {

// The time since the computer started, its sleep counted, whatever its clock is set to.
// steady_clock counts sleep on Windows, where it is QueryPerformanceCounter, and not on Linux.
inline std::chrono::milliseconds uptime() {
    using std::chrono::milliseconds;
#ifdef _WIN32
    return std::chrono::duration_cast<milliseconds>(
        std::chrono::steady_clock::now().time_since_epoch());
#else
    timespec now{};
    clock_gettime(CLOCK_BOOTTIME, &now);
    return std::chrono::duration_cast<milliseconds>(std::chrono::seconds(now.tv_sec) +
                                                    std::chrono::nanoseconds(now.tv_nsec));
#endif
}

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
