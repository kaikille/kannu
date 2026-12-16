#pragma once

#include <chrono>
#include <functional>
#include <memory>
#include <string>
#include <vector>

#include "kannu/guest_room_transport.h"

class QThread;

namespace kannu::models {

// The times RelayGuestRoomTransport waits, apart so that a test can shorten them.
struct RelayGuestRoomTiming {
    // A send that no relay took within this time has failed.
    std::chrono::milliseconds takeTimeout{10000};
    std::chrono::milliseconds retryDelay{2000};
    // A connection that has not answered one ping by the next is dropped.
    std::chrono::milliseconds pingInterval{30000};
};

// A guest room's events over Nostr relays, as RelayGuestRoomTransport on the Mac: one
// connection to each relay, opened again after a drop while the room stays open. The sockets
// live on a thread of the transport's own, and onEvent runs there.
class RelayGuestRoomTransport final : public GuestRoomTransport {
public:
    using Timing = RelayGuestRoomTiming;

    explicit RelayGuestRoomTransport(std::vector<std::string> relays, Timing timing = Timing());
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
    class Worker;

    // Runs body on the transport's thread and waits for it.
    void onWorker(std::function<void()> body);

    std::unique_ptr<QThread> thread_;
    Worker* worker_ = nullptr;
};

}  // namespace kannu::models
