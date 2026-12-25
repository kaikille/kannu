#pragma once

#include <array>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <set>
#include <utility>

#include "kannu/call_engine.h"

namespace kannu {

// Which of the others came and went while this device is in a room, and which chime that calls
// for. Called under the room's lock.
template <typename Peer>
class Chimes {
public:
    explicit Chimes(std::chrono::milliseconds apart) : apart_(apart) {}

    // The device entered a room, at that second of its clock, where those are known to be already.
    void start(std::int64_t enteredAt, std::set<Peer> present) {
        enteredAt_ = enteredAt;
        present_ = std::move(present);
        coming_.clear();
        heard_.clear();
        last_ = {};
    }

    void joined(const Peer& peer, std::int64_t sentAt) {
        if (sentAt >= enteredAt_ && !present_.contains(peer)) coming_.insert(peer);
    }

    std::optional<CallChime> connected(const Peer& peer, std::chrono::milliseconds now) {
        const bool isFirst = heard_.insert(peer).second;
        const bool isComing = coming_.erase(peer) != 0;
        return isFirst && isComing ? due(CallChime::came, now) : std::nullopt;
    }

    std::optional<CallChime> left(const Peer& peer, std::chrono::milliseconds now) {
        coming_.erase(peer);
        return heard_.erase(peer) != 0 ? due(CallChime::went, now) : std::nullopt;
    }

private:
    std::optional<CallChime> due(CallChime chime, std::chrono::milliseconds now) {
        auto& last = last_[static_cast<std::size_t>(chime)];
        if (last && now - *last < apart_) return std::nullopt;
        last = now;
        return chime;
    }

    const std::chrono::milliseconds apart_;
    std::int64_t enteredAt_ = 0;
    std::set<Peer> present_;
    std::set<Peer> coming_;
    // Those whose link connected in this stay.
    std::set<Peer> heard_;
    // When a chime of each kind was last due.
    std::array<std::optional<std::chrono::milliseconds>, 2> last_;
};

}  // namespace kannu
