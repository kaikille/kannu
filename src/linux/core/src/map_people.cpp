#include "kannu/map_people.h"

#include <algorithm>

namespace kannu {

std::vector<MapPerson> mapPeople(const std::vector<GroupMember>& members,
                                 const std::vector<LocationShares::Sharer>& sharers,
                                 const std::string& ownId, std::int64_t now) {
    std::vector<MapPerson> people;
    for (const auto& member : members) {
        MapPerson person;
        person.accountId = member.id;
        person.name = member.displayName;
        person.isOwn = member.id == ownId;
        const auto sharer =
            std::ranges::find(sharers, member.id, &LocationShares::Sharer::accountId);
        if (sharer != sharers.end()) {
            person.isSharing = true;
            person.until = sharer->until;
            person.position = sharer->position;
            person.age = sharer->age;
            person.isSilent =
                !sharer->position && now - sharer->announcedAt >= PositionEvent::lifetime;
        }
        people.push_back(std::move(person));
    }
    std::ranges::stable_sort(people, {}, [](const MapPerson& person) {
        if (!person.isSharing) return 2;
        return person.isOwn ? 0 : 1;
    });
    return people;
}

}  // namespace kannu
