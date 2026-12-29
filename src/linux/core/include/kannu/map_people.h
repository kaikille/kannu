#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include "kannu/location_shares.h"
#include "kannu/models.h"

namespace kannu {

// A member of a group beside its map.
struct MapPerson {
    std::string accountId;
    std::string name;
    bool isOwn = false;
    bool isSharing = false;
    // The share's end in seconds since 1970. Empty for one that runs until the person stops it.
    std::optional<std::int64_t> until;
    std::optional<Position> position;
    // How old the position is, in seconds.
    std::int64_t age = 0;
    // Whether a share that was announced a day ago or longer has no position to show.
    bool isSilent = false;

    bool operator==(const MapPerson&) const = default;
};

// The group's members as the map lists them: those who share first, the person's own account first
// among them, and otherwise in the group's order. now is in seconds since 1970.
std::vector<MapPerson> mapPeople(const std::vector<GroupMember>& members,
                                 const std::vector<LocationShares::Sharer>& sharers,
                                 const std::string& ownId, std::int64_t now);

}  // namespace kannu
