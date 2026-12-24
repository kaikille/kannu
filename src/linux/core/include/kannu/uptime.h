#pragma once

#include <chrono>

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

}  // namespace kannu
