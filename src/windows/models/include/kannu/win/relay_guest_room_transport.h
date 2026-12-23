#pragma once

#include <chrono>
#include <functional>
#include <memory>
#include <string>
#include <vector>

#include "kannu/guest_room_transport.h"
#include "kannu/win/relay_socket.h"

namespace kannu::win {

// The times RelayGuestRoomTransport waits, apart so that a test can shorten them.
struct RelayGuestRoomTiming {
    // A send that no relay took within this time of the call has failed.
    std::chrono::milliseconds takeTimeout{10000};
    // A connection that has not opened within this time is dropped, whatever it waits for: the
    // relay's name, a proxy, the TLS handshake or the relay's answer.
    std::chrono::milliseconds openTimeout{10000};
    std::chrono::milliseconds retryDelay{2000};
    // How often a relay is asked for the room again. A connection on which nothing arrived
    // since the ask before is dropped.
    std::chrono::milliseconds pingInterval{30000};
};

// A guest room's events over Nostr relays, as RelayGuestRoomTransport on Linux: one connection
// to each relay, opened again after a drop while the room stays open. It works on a thread of
// its own, and onEvent runs there.
class RelayGuestRoomTransport final : public GuestRoomTransport {
public:
    using Timing = RelayGuestRoomTiming;

    RelayGuestRoomTransport(std::vector<std::string> relays, RelaySocketFactory makeSocket,
                            Timing timing = Timing());
    ~RelayGuestRoomTransport() override;

    RelayGuestRoomTransport(const RelayGuestRoomTransport&) = delete;
    RelayGuestRoomTransport& operator=(const RelayGuestRoomTransport&) = delete;

    // What each relay did with each event, and each drop. Called on the transport's thread.
    void setLog(std::function<void(const std::string&)> log);

    void open(const std::string& roomId,
              std::function<void(const GuestRoomEvent&)> onEvent) override;
    void send(const GuestRoomEvent& event) override;
    void close() override;

private:
    class Loop;
    class Worker;

    const std::chrono::milliseconds takeTimeout_;
    // Shared with the sockets' events, which may still come once the transport is gone.
    std::shared_ptr<Loop> loop_;
    std::unique_ptr<Worker> worker_;
};

}  // namespace kannu::win
