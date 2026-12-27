#pragma once

#include <cstdint>
#include <optional>
#include <string>

#include "kannu/call_engine.h"

namespace kannu {

// What the voice room and a guest room keep of a link to another device alike, and the rules on it
// that are the same in both, as RoomLink.swift has them.
struct RoomLink {
    enum class Phase { offering, answering, established };

    // What the two devices call the link in their events. The offering device picked it.
    std::string id;
    // What the engine calls it. Never taken from an event, so no member can aim at another
    // member's link.
    std::string engineId;
    Phase phase = Phase::offering;
    // Whether this device offered it. Set as the link is made, and the phase then moves on.
    bool isOwn = phase == Phase::offering;
    CallLinkState state = CallLinkState::connecting;
    bool hasConnected = false;
    // When the other device sent the answer that the link took, in seconds by that device's clock.
    std::optional<std::int64_t> answeredAt = std::nullopt;

    // Whether it carries sound or is being opened. One that lost its packets does not count.
    bool isAlive() const {
        return state == CallLinkState::connected ||
               (state == CallLinkState::connecting && !hasConnected);
    }

    // Whether it stays when the other device's offer under this id arrives: it is that offer once
    // more, or both devices offered, and the link of the lower one's offer stands while it lives. A
    // relay may hand over the offer that the other gave up after its answer. One sent after the
    // answer is for a new link: the other lost its end, and this one may read as connected for a
    // while.
    bool stands(const std::string& offer, std::int64_t sentAt, bool isOwnLower) const {
        return id == offer ||
               (isOwn && isAlive() && isOwnLower && (!answeredAt || sentAt <= *answeredAt));
    }

    // Whether an answer under this id is the one it waits for.
    bool awaits(const std::string& answer) const {
        return id == answer && phase == Phase::offering;
    }
};

}  // namespace kannu
