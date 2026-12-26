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

    // Moves it on and waits until a room has looked how long it was away. That is one of the reads
    // of each round, and a round of a voice room that says its join reads it up to six times.
    void pass(std::chrono::seconds time) {
        passed += std::chrono::milliseconds(time).count();
        const int before = looks;
        for (int i = 0; i < 6000 && looks < before + 12; ++i)
            std::this_thread::sleep_for(std::chrono::milliseconds(5));
    }

    std::atomic<long long> passed = 1'000'000;
    std::atomic<int> looks = 0;
};

}  // namespace kannu::test
