#pragma once

#include <optional>

#include "kannu/call_engine.h"

namespace kannu {

// How a call is, over all the other devices in its room.
enum class RoomConnection {
    // There is no other device.
    alone,
    // A link is being opened for the first time.
    connecting,
    // Every link is connected.
    connected,
    // A link that was connected is lost and may come back by itself.
    connectingAgain,
    // A link has failed for good.
    incomplete,
};

// Of a room's participants, by the first of the spec's rows that is true
// of any of them.
template <typename Participants>
RoomConnection roomConnection(const Participants& participants) {
    bool isConnecting = false;
    bool hasFailed = false;
    for (const auto& each : participants) {
        const std::optional<CallLinkState> link = each.link;
        // A guest room does not show who is being connected again.
        if constexpr (requires { each.isConnectingAgain; })
            if (each.isConnectingAgain) return RoomConnection::connectingAgain;
        isConnecting = isConnecting || link == CallLinkState::connecting;
        hasFailed = hasFailed || link == CallLinkState::failed;
    }
    if (isConnecting) return RoomConnection::connecting;
    if (hasFailed) return RoomConnection::incomplete;
    return participants.empty() ? RoomConnection::alone : RoomConnection::connected;
}

}  // namespace kannu
