#pragma once

#include <chrono>
#include <functional>
#include <string>
#include <vector>

#include "kannu/location_signal.h"

namespace kannu {

// What carries the positions between the members' devices, outside the group's messages: the
// Nostr relays of Configuration::positionRelays. Tests use a fake.
class PositionTransport {
public:
    // How many of the relays have to take an event.
    enum class Reach { one, all };

    // How long one send may take, connecting included.
    static constexpr std::chrono::seconds sendLimit{5};

    virtual ~PositionTransport() = default;

    // Hands the event to every relay side by side and blocks until as many took it, no longer than
    // sendLimit. Throws when they did not. A relay that refuses it as "duplicate:" or "replaced:"
    // has it or a later one of the same key, and counts as one that took it.
    virtual void send(const PositionEvent& event, Reach reach) = 0;
    // Asks the relays for the newest event of each author and for the next ones as they come, in
    // place of the authors asked for before. Without authors it asks for nothing. Does not wait
    // for a relay. onEvent gets each event unchecked, on a thread of the transport's, and never
    // once the next subscribe or close has returned.
    virtual void subscribe(const std::vector<std::string>& authors,
                           std::function<void(const PositionEvent&)> onEvent) = 0;
    // A send still waiting fails, and every later one at once. Never called from onEvent.
    virtual void close() = 0;
};

}  // namespace kannu
