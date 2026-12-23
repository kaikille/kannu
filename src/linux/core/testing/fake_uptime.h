#pragma once

#include <atomic>
#include <chrono>
#include <thread>

namespace kannu::test {

// The computer's uptime as a test sets it, and how often a room looked at it.
struct FakeUptime {
    std::chrono::milliseconds read() {
        ++looks;
        return std::chrono::milliseconds(passed.load());
    }

    // Moves it on between two looks and waits until a room has seen that.
    void pass(std::chrono::seconds time) {
        passed += std::chrono::milliseconds(time).count();
        const int before = looks;
        for (int i = 0; i < 6000 && looks < before + 2; ++i)
            std::this_thread::sleep_for(std::chrono::milliseconds(5));
    }

    std::atomic<long long> passed = 1'000'000;
    std::atomic<int> looks = 0;
};

}  // namespace kannu::test
