#pragma once

#include <chrono>
#include <functional>
#include <memory>
#include <string>
#include <vector>

#include "kannu/position_transport.h"
#include "kannu/win/relay_socket.h"

namespace kannu::win {

class Loop;

// The times RelayPositionTransport waits, apart so that a test can shorten them.
struct RelayPositionTiming {
    std::chrono::milliseconds sendLimit = PositionTransport::sendLimit;
    // A connection that has not opened within this time is dropped, as RelayGuestRoomTiming says.
    std::chrono::milliseconds openTimeout{10000};
    // Doubled after each connection that brought nothing, up to longestRetryDelay.
    std::chrono::milliseconds retryDelay{2000};
    std::chrono::milliseconds longestRetryDelay{30000};
    // How often a relay is asked for the positions again. A connection on which nothing arrived
    // since the ask before is dropped.
    std::chrono::milliseconds pingInterval{30000};
};

// The positions over Nostr relays, as RelayPositionTransport on Linux: one connection to each
// relay, open only while someone's position is asked for or an event waits to be taken, and never
// signed in. It works on a thread of its own, and onEvent runs there.
class RelayPositionTransport final : public PositionTransport {
public:
    using Timing = RelayPositionTiming;

    RelayPositionTransport(std::vector<std::string> relays, RelaySocketFactory makeSocket,
                           Timing timing = Timing());
    ~RelayPositionTransport() override;

    RelayPositionTransport(const RelayPositionTransport&) = delete;
    RelayPositionTransport& operator=(const RelayPositionTransport&) = delete;

    // Each drop, and whether an event was taken, without its id or key. Called on the transport's
    // thread.
    void setLog(std::function<void(const std::string&)> log);

    void send(const PositionEvent& event, Reach reach) override;
    void subscribe(const std::vector<std::string>& authors,
                   std::function<void(const PositionEvent&)> onEvent) override;
    void close() override;

private:
    class Worker;

    const std::chrono::milliseconds sendLimit_;
    // Shared with the sockets' events, which may still come once the transport is gone.
    std::shared_ptr<Loop> loop_;
    std::unique_ptr<Worker> worker_;
};

}  // namespace kannu::win
