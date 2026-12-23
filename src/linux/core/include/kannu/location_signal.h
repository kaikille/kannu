#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "kannu/guest_room.h"

namespace kannu {

struct GuestRoomEvent;

// The two events that tell a group of a member's location share, sent and read like the voice
// room's. src/docs/design.md has the spec every platform implements.
struct LocationShareNotice {
    enum class Type { on, off };

    static constexpr std::uint64_t onKind = 4840;
    static constexpr std::uint64_t offKind = 4841;
    static constexpr int version = 1;
    // 2^53 - 1, the largest whole number that every platform's JSON reads exactly.
    static constexpr std::int64_t maxAt = 9'007'199'254'740'991;
    // A 4840 has some 300 bytes. A longer content is not read, since every look reads each notice
    // that the group has stored.
    static constexpr std::size_t maxContentBytes = 1024;

    Type type = Type::on;
    // The share's id, which every change of key keeps: 16 bytes in lowercase hex.
    std::string share{};
    // When it was sent, in milliseconds since 1970.
    std::int64_t at = 0;
    // The public key that signs the positions, and the key that encrypts them: 32 bytes each, in
    // lowercase hex.
    std::string author{};
    std::string key{};
    // The share's end in seconds since 1970. Empty for one that runs until the person stops it.
    std::optional<std::int64_t> until{};

    static LocationShareNotice off(std::string share) {
        return {.type = Type::off, .share = std::move(share)};
    }

    std::uint64_t kind() const { return type == Type::on ? onKind : offKind; }
    std::string content() const;

    // Empty for another kind, another version and a malformed or too long content.
    static std::optional<LocationShareNotice> parse(std::uint64_t kind, const std::string& content);

    bool operator==(const LocationShareNotice&) const = default;
};

// Where a phone was.
struct Position {
    static constexpr std::int64_t maxAccuracy = 100'000;

    // WGS 84 degrees.
    double latitude = 0;
    double longitude = 0;
    // Whole metres. A phone that does not know it gives a negative one, which is never sent.
    std::int64_t accuracy = -1;
    // Seconds since 1970.
    std::int64_t measuredAt = 0;

    bool isSound() const;

    bool operator==(const Position&) const = default;
};

// What a position's event holds: a position, or nothing in the closing event that takes the last
// one away.
struct OpenedPosition {
    std::optional<Position> position;

    bool operator==(const OpenedPosition&) const = default;
};

// A position as it travels through a relay: a Nostr event of kind 34830, which a relay replaces
// with the next one of the same key, with the encrypted position as its content.
struct PositionEvent {
    static constexpr std::int64_t positionKind = 34830;
    // How long a relay keeps one, in seconds.
    static constexpr std::int64_t lifetime = 24 * 3600;
    // How long before its event a position may have been measured, in seconds.
    static constexpr std::int64_t maxMeasuredBefore = 3600;
    // Every plaintext is filled up to this, so that its size does not tell a position from an end.
    static constexpr std::size_t textBytes = 256;
    static constexpr std::size_t contentLength = 380;

    std::string id;
    // The share's author.
    std::string pubkey;
    std::int64_t createdAt = 0;
    std::int64_t kind = positionKind;
    std::vector<std::vector<std::string>> tags;
    std::string content;
    std::string sig;

    // Encrypts and signs a position, or without one the closing event, at createdAt in seconds
    // since 1970. Empty for a position that is not sound and for one measured too long before.
    static std::optional<PositionEvent> make(const std::optional<Position>& position,
                                             const GuestKey& author, const std::string& key,
                                             std::int64_t createdAt);
    // An event as a relay sends it. Empty for JSON that is no event.
    static std::optional<PositionEvent> fromJson(const std::string& json);
    // The event GuestRelayMessage read, which reads an EVENT of any kind.
    static PositionEvent of(const GuestRoomEvent& event);

    // Whether this is a position's event, whole and signed by the key it names: its kind, its two
    // tags, its length, its id and its signature.
    bool isSound() const;
    // When a relay deletes it, in seconds since 1970. Empty when the tags are not a position's.
    std::optional<std::int64_t> expiration() const;
    // Empty for an event that does not decrypt under the share's key and for a malformed text.
    std::optional<OpenedPosition> open(const std::string& key) const;

    std::string json() const;
    // The message that hands the event to a relay.
    std::string frame() const { return "[\"EVENT\"," + json() + "]"; }
    // What asks a relay for the newest position of each author.
    static std::string request(const std::vector<std::string>& authors);

    bool operator==(const PositionEvent&) const = default;
};

}  // namespace kannu
