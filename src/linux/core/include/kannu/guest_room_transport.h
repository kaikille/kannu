#pragma once

#include <functional>
#include <memory>
#include <string>

#include "kannu/guest_signal.h"

namespace kannu {

// What carries a guest room's events between its devices. RelayGuestRoomTransport in
// kannu_models is the real one, over Nostr relays; tests use a fake. One transport serves one
// stay in one room.
class GuestRoomTransport {
public:
    virtual ~GuestRoomTransport() = default;

    // Starts taking the room's events, from GuestRoomEvent::maxAge back. onEvent gets each event
    // once, with its id and signature checked, on a thread of the transport's, and never once
    // close has returned.
    virtual void open(const std::string& roomId,
                      std::function<void(const GuestRoomEvent&)> onEvent) = 0;
    // Blocks until one relay took the event. Throws Error::Code::guestRelaysUnreachable when
    // none did.
    virtual void send(const GuestRoomEvent& event) = 0;
    // A send still waiting fails. Never called from onEvent.
    virtual void close() = 0;
};

using GuestRoomTransportFactory = std::function<std::shared_ptr<GuestRoomTransport>()>;

}  // namespace kannu
