#pragma once

#include <chrono>
#include <ctime>
#include <functional>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#include "guest_test_rooms.h"
#include "kannu/guest_signal.h"
#include "kannu/models.h"
#include "kannu/win/relay_guest_room_transport.h"

namespace kannu::win::test {

// What a transport handed its room, in order.
class Heard {
public:
    std::function<void(const GuestRoomEvent&)> feed() {
        return [this](const GuestRoomEvent& event) {
            std::lock_guard lock(mutex_);
            ids_.push_back(event.id);
        };
    }
    std::vector<std::string> ids() {
        std::lock_guard lock(mutex_);
        return ids_;
    }

private:
    std::mutex mutex_;
    std::vector<std::string> ids_;
};

// Waits until a condition holds, for a while that no test needs unless it fails.
inline bool eventually(const std::function<bool()>& condition,
                       std::chrono::seconds limit = std::chrono::seconds(10)) {
    const auto deadline = std::chrono::steady_clock::now() + limit;
    while (!condition()) {
        if (std::chrono::steady_clock::now() > deadline) return false;
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
    }
    return true;
}

inline GuestRoomEvent eventOf(unsigned sender, const std::string& roomId = kannu::test::roomId,
                              const std::string& content = "aGVsbG8=") {
    return *GuestRoomEvent::make(content, roomId, kannu::test::numberedKey(sender),
                                 std::int64_t(std::time(nullptr)));
}

inline RelayGuestRoomTransport::Timing quick() {
    RelayGuestRoomTransport::Timing timing;
    timing.takeTimeout = std::chrono::seconds(2);
    timing.openTimeout = std::chrono::seconds(2);
    timing.retryDelay = std::chrono::milliseconds(50);
    return timing;
}

inline bool failsUnreachable(RelayGuestRoomTransport& transport, const GuestRoomEvent& event) {
    try {
        transport.send(event);
    } catch (const Error& error) {
        return error.code() == Error::Code::guestRelaysUnreachable;
    }
    return false;
}

// How long a call took.
template <typename Body>
std::chrono::milliseconds timed(Body body) {
    const auto start = std::chrono::steady_clock::now();
    body();
    return std::chrono::duration_cast<std::chrono::milliseconds>(
        std::chrono::steady_clock::now() - start);
}

}  // namespace kannu::win::test
