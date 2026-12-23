#pragma once

#include <cstddef>
#include <cstdint>
#include <functional>
#include <optional>
#include <set>
#include <string>
#include <utility>
#include <vector>

#include "kannu/guest_room.h"

namespace kannu {

// A guest room's event as it travels through a relay: a Nostr event of kind 24810 with the
// room's id as its one tag and the encrypted signal as its content.
struct GuestRoomEvent {
    static constexpr std::int64_t roomKind = 24810;
    // How old an event may be, in seconds either way, for a device to take it, and how far back
    // a device asks the relays.
    static constexpr std::int64_t maxAge = 60;
    // How many times as old a join, an offer or an answer may be for a host. A newcomer takes one
    // that is maxAge off its own clock, which may be maxAge off the host's, and a host that did not
    // hear it would not tell the newcomer that its sender was put out.
    static constexpr std::int64_t hostAgeFactor = 2;
    // The furthest time an event can have, either way: 2^53 - 1, the largest whole number the
    // page holds safely.
    static constexpr std::int64_t maxCreatedAt = 9'007'199'254'740'991;

    std::string id;
    // The sending device's key, which is its name in the room.
    std::string pubkey;
    std::int64_t createdAt = 0;
    std::int64_t kind = roomKind;
    std::vector<std::vector<std::string>> tags;
    std::string content;
    std::string sig;

    // Signs content as an event of key in a room, at createdAt in seconds since 1970. Empty when
    // the room's id is not 32 bytes of hex or the content not base64, which is what lets the
    // hashed form do without NIP-01's escapes.
    static std::optional<GuestRoomEvent> make(const std::string& content, const std::string& roomId,
                                              const GuestKey& key, std::int64_t createdAt);
    // An event as a relay sends it. Empty for JSON that is no event.
    static std::optional<GuestRoomEvent> fromJson(const std::string& json);

    // Whether this is an event of the room, whole and signed by the key it names: its kind, its
    // time, its one tag, its id and its signature.
    bool isSound(const std::string& roomId) const;

    // The event as JSON, its keys sorted as the Mac writes them.
    std::string json() const;
    // The message that hands the event to a relay.
    std::string frame() const { return "[\"EVENT\"," + json() + "]"; }

    bool operator==(const GuestRoomEvent&) const = default;
};

struct OpenedGuestSignal;

// What a device says in a guest room. src/docs/guest-rooms.md has the spec the page and the other
// platforms implement.
struct GuestSignal {
    enum class Type { join, leave, offer, answer, remove, mute, end };

    static constexpr int version = 1;
    static constexpr std::size_t maxNameLength = 32;
    // The last moment a mute can carry, for the same reason as an event's time.
    static constexpr std::int64_t maxAt = GuestRoomEvent::maxCreatedAt;

    Type type = Type::join;
    // The name of a join, an offer or an answer, empty in one of the last two that carries none.
    std::string name{};
    // The device an offer or an answer is for, the link's name and the session description.
    std::string to{};
    std::string link{};
    std::string sdp{};
    // The device a remove or a mute names.
    std::string device{};
    // A mute's decision: true silences the device, false lifts that.
    bool on = false;
    // When a host decided a mute, in milliseconds since 1970, at most maxAt.
    std::int64_t at = 0;

    static GuestSignal join(std::string name) {
        return {.type = Type::join, .name = std::move(name)};
    }
    static GuestSignal leave() { return {.type = Type::leave}; }
    static GuestSignal offer(std::string to, std::string link, std::string sdp,
                             std::string name = {}) {
        return {.type = Type::offer, .name = std::move(name), .to = std::move(to),
                .link = std::move(link), .sdp = std::move(sdp)};
    }
    static GuestSignal answer(std::string to, std::string link, std::string sdp,
                              std::string name = {}) {
        return {.type = Type::answer, .name = std::move(name), .to = std::move(to),
                .link = std::move(link), .sdp = std::move(sdp)};
    }
    static GuestSignal remove(std::string device) {
        return {.type = Type::remove, .device = std::move(device)};
    }
    static GuestSignal mute(std::string device, bool on, std::int64_t at) {
        return {.type = Type::mute, .device = std::move(device), .on = on, .at = at};
    }
    static GuestSignal end() { return {.type = Type::end}; }

    // A name as a room shows it: one line, each run of white space, control characters and
    // characters that turn the writing direction made one space, and none at its ends. Empty when
    // nothing that shows is left.
    static std::string shownName(const std::string& text);
    // A name as an event may carry it: the first 32 Unicode code points of what is shown.
    static std::string cutName(const std::string& text);

    // The JSON object the event encrypts, its keys sorted as the Mac writes them.
    std::string plaintext(const std::optional<GuestHostProof>& host) const;
    // Empty for another version and for a malformed signal.
    static std::optional<OpenedGuestSignal> parse(const std::string& plaintext);

    // The signal as an event of key in the room. host goes into every event of a host.
    std::optional<GuestRoomEvent> sealed(const GuestRoom& room, const GuestKey& key,
                                         const std::optional<GuestHostProof>& host,
                                         std::int64_t createdAt) const;
    // Empty for an event that does not decrypt under the room's key and its sender's key, for
    // another version and for a malformed signal. The event's id and signature are the
    // transport's to check.
    static std::optional<OpenedGuestSignal> open(const GuestRoomEvent& event,
                                                 const GuestRoom& room);

    // 32 bytes in lowercase hex, as a device's key is written.
    static bool isKey(const std::string& text);

    bool operator==(const GuestSignal&) const = default;
};

struct OpenedGuestSignal {
    GuestSignal signal;
    std::optional<GuestHostProof> host;
};

// The two events that tell a group of a guest room, sent and read like the voice room's.
struct GuestRoomNotice {
    enum class Type { open, closed };

    static constexpr std::uint64_t openKind = 4820;
    static constexpr std::uint64_t closedKind = 4821;

    Type type = Type::open;
    GuestRoomCode code;
    // An open's secret key, so every member can host.
    std::string secret{};

    static GuestRoomNotice open(GuestRoomCode code, std::string secret) {
        return {Type::open, std::move(code), std::move(secret)};
    }
    static GuestRoomNotice closed(GuestRoomCode code) {
        return {.type = Type::closed, .code = std::move(code)};
    }

    std::uint64_t kind() const { return type == Type::open ? openKind : closedKind; }
    std::string content() const;

    // Empty for another kind, another version, a malformed event, and an open whose code is not
    // the code of its secret key.
    static std::optional<GuestRoomNotice> parse(std::uint64_t kind, const std::string& content);

    bool operator==(const GuestRoomNotice&) const = default;
};

// One message from a relay, as far as a guest room reads them.
struct GuestRelayMessage {
    enum class Type { event, ok, closed, other };

    Type type = Type::other;
    // An EVENT's event, not yet checked.
    std::optional<GuestRoomEvent> event;
    // An OK's event id, whether the relay took the event, and its reason.
    std::string id;
    bool took = false;
    std::string reason;

    static GuestRelayMessage parse(const std::string& text);

    // What asks a relay for a room's events from maxAge before now, in seconds since 1970.
    static std::string request(const std::string& roomId, std::int64_t now);
};

// Lets an event of the room through once, and only whole and signed. It remembers an event while
// a host may take it, so what a stranger sends to the room's id does not pile up: one further off
// passes each time, and there only a leave counts, which counts the same said twice.
class GuestEventFilter {
public:
    // Seconds since 1970.
    using Clock = std::function<std::int64_t()>;

    // An empty clock reads the system's.
    explicit GuestEventFilter(Clock now = {});

    bool takes(const GuestRoomEvent& event, const std::string& roomId);
    std::size_t remembered() const { return seen_.size(); }

private:
    Clock now_;
    // By time, the oldest first.
    std::set<std::pair<std::int64_t, std::string>> seen_;
};

}  // namespace kannu
