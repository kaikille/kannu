#include "kannu/location_signal.h"

#include <algorithm>
#include <array>
#include <charconv>
#include <cmath>

#include "json.h"
#include "kannu/guest_signal.h"

namespace kannu {

namespace {

using guest_crypto::fromHex;
using json::quoted;

constexpr std::size_t shareBytes = 16;

bool isHex(const std::string& text, std::size_t bytes) {
    auto decoded = fromHex(text);
    return decoded && decoded->size() == bytes;
}

// Whether a number is beyond what a double holds, at any depth. Readers differ in what they make
// of one.
bool hasUnsoundNumber(const json::Value& value) {
    if (const auto* number = value.number()) return !std::isfinite(*number);
    if (const auto* array = value.array())
        return std::any_of(array->begin(), array->end(), hasUnsoundNumber);
    const auto* object = value.object();
    return object && std::any_of(object->begin(), object->end(), [](const auto& member) {
               return hasUnsoundNumber(member.second);
           });
}

std::optional<json::Value> objectOf(const std::string& text) {
    auto value = json::parse(text);
    if (!value || !value->object() || hasUnsoundNumber(*value)) return std::nullopt;
    return value;
}

std::optional<std::int64_t> whole(const json::Value& object, const std::string& key,
                                  std::int64_t least, std::int64_t most) {
    const json::Value* value = object.member(key);
    const double* number = value ? value->number() : nullptr;
    if (!number || std::floor(*number) != *number || *number < static_cast<double>(least) ||
        *number > static_cast<double>(most))
        return std::nullopt;
    return static_cast<std::int64_t>(*number);
}

std::optional<double> degrees(const json::Value& object, const std::string& key) {
    const json::Value* value = object.member(key);
    const double* number = value ? value->number() : nullptr;
    return number ? std::optional(*number) : std::nullopt;
}

std::optional<std::string> hexOf(const json::Value& object, const std::string& key,
                                 std::size_t bytes) {
    const json::Value* value = object.member(key);
    const std::string* text = value ? value->string() : nullptr;
    return text && isHex(*text, bytes) ? std::optional(*text) : std::nullopt;
}

bool hasVersion(const json::Value& object) {
    constexpr std::int64_t version = LocationShareNotice::version;
    return whole(object, "v", version, version).has_value();
}

// Degrees with a point in every language, without an exponent and without zeros at the end.
std::string written(double degrees) {
    std::array<char, 16> digits;
    const auto end = std::to_chars(digits.data(), digits.data() + digits.size(), degrees,
                                   std::chars_format::fixed, 6);
    std::string out(digits.data(), end.ptr);
    out.erase(out.find_last_not_of('0') + 1);
    if (out.back() == '.') out.pop_back();
    return out == "-0" ? "0" : out;
}

std::vector<std::vector<std::string>> tagsOf(std::int64_t expiration) {
    return {{"d", "position"}, {"expiration", std::to_string(expiration)}};
}

// What NIP-01 hashes for the event's id. Nothing in a position's event needs its escapes.
std::string serialized(const PositionEvent& event, std::int64_t expiration) {
    return "[0,\"" + event.pubkey + "\"," + std::to_string(event.createdAt) + "," +
           std::to_string(event.kind) + ",[[\"d\",\"position\"],[\"expiration\",\"" +
           std::to_string(expiration) + "\"]],\"" + event.content + "\"]";
}

}  // namespace

// The group's notices

std::string LocationShareNotice::content() const {
    const std::string end = "\"v\":" + std::to_string(version) + "}";
    if (type == Type::off) return "{\"share\":" + quoted(share) + "," + end;
    std::string out = "{\"at\":" + std::to_string(at) + ",\"author\":" + quoted(author) +
                      ",\"key\":" + quoted(key) + ",\"share\":" + quoted(share) + ",";
    if (until) out += "\"until\":" + std::to_string(*until) + ",";
    return out + end;
}

std::optional<LocationShareNotice> LocationShareNotice::parse(std::uint64_t kind,
                                                              const std::string& content) {
    if ((kind != onKind && kind != offKind) || content.size() > maxContentBytes)
        return std::nullopt;
    const auto wire = objectOf(content);
    if (!wire || !hasVersion(*wire)) return std::nullopt;
    auto share = hexOf(*wire, "share", shareBytes);
    if (!share) return std::nullopt;
    if (kind == offKind) return off(*share);
    auto at = whole(*wire, "at", 0, maxAt);
    auto author = hexOf(*wire, "author", 32);
    auto key = hexOf(*wire, "key", 32);
    if (!at || !author || !key) return std::nullopt;
    std::optional<std::int64_t> until;
    if (wire->member("until")) {
        until = whole(*wire, "until", 0, maxAt);
        if (!until) return std::nullopt;
    }
    return LocationShareNotice{Type::on, *share, *at, *author, *key, until};
}

// The position

bool Position::isSound() const {
    // False for a NaN, which compares as neither.
    return latitude >= -90 && latitude <= 90 && longitude >= -180 && longitude <= 180 &&
           accuracy >= 0 && accuracy <= maxAccuracy;
}

std::optional<PositionEvent> PositionEvent::make(const std::optional<Position>& position,
                                                 const GuestKey& author, const std::string& key,
                                                 std::int64_t createdAt) {
    const auto secret = fromHex(key);
    const auto device = fromHex(author.publicKey());
    if (!secret || secret->size() != 32 || !device) return std::nullopt;
    std::string text = "{\"end\":true,";
    if (position) {
        // The satellites' clock can run ahead of the phone's own.
        const auto measuredAt = std::min(position->measuredAt, createdAt);
        if (!position->isSound() || createdAt - measuredAt > maxMeasuredBefore) return std::nullopt;
        text = "{\"acc\":" + std::to_string(position->accuracy) +
               ",\"lat\":" + written(position->latitude) +
               ",\"lon\":" + written(position->longitude) +
               ",\"ts\":" + std::to_string(measuredAt) + ",";
    }
    text += "\"v\":" + std::to_string(LocationShareNotice::version) + "}";
    text.resize(textBytes, ' ');
    auto sealed = guest_crypto::seal(guest_crypto::bytes(text), *secret, *device);
    if (!sealed) return std::nullopt;

    // Never the share's end, which would write the phone's midnight for anyone to read.
    const auto expiration = createdAt + lifetime;
    PositionEvent event;
    event.pubkey = author.publicKey();
    event.createdAt = createdAt;
    event.tags = tagsOf(expiration);
    event.content = guest_crypto::base64(*sealed);
    const Bytes hash = guest_crypto::sha256(guest_crypto::bytes(serialized(event, expiration)));
    auto signature = author.signature(hash);
    if (!signature) return std::nullopt;
    event.id = guest_crypto::hex(hash);
    event.sig = guest_crypto::hex(*signature);
    return event;
}

std::optional<PositionEvent> PositionEvent::fromJson(const std::string& text) {
    auto event = GuestRoomEvent::fromJson(text);
    if (!event) return std::nullopt;
    return of(*event);
}

PositionEvent PositionEvent::of(const GuestRoomEvent& event) {
    return {event.id,   event.pubkey,  event.createdAt, event.kind,
            event.tags, event.content, event.sig};
}

std::optional<std::int64_t> PositionEvent::expiration() const {
    if (tags.size() != 2 || tags[1].size() != 2) return std::nullopt;
    const std::string& text = tags[1][1];
    // 15 digits stay below 2^53 and need no check for overflow.
    if (text.empty() || text.size() > 15 || text.find_first_not_of("0123456789") != text.npos)
        return std::nullopt;
    const std::int64_t expiration = std::stoll(text);
    // Also refuses zeros in front, which another device would hash as they stand.
    return tags == tagsOf(expiration) ? std::optional(expiration) : std::nullopt;
}

bool PositionEvent::isSound() const {
    const auto expiration = this->expiration();
    const auto key = fromHex(pubkey);
    const auto signature = fromHex(sig);
    if (kind != positionKind || !expiration || *expiration - lifetime != createdAt ||
        content.size() != contentLength || !key || key->size() != 32 || !signature ||
        signature->size() != 64 || !guest_crypto::fromBase64(content))
        return false;
    const Bytes hash = guest_crypto::sha256(guest_crypto::bytes(serialized(*this, *expiration)));
    return guest_crypto::hex(hash) == id && GuestKey::isValid(*signature, hash, *key);
}

std::optional<OpenedPosition> PositionEvent::open(const std::string& key) const {
    const auto sealed = guest_crypto::fromBase64(content);
    const auto secret = fromHex(key);
    const auto device = fromHex(pubkey);
    if (!sealed || !secret || !device) return std::nullopt;
    const auto plaintext = guest_crypto::open(*sealed, *secret, *device);
    if (!plaintext || plaintext->size() != textBytes) return std::nullopt;
    const auto wire = objectOf(std::string(plaintext->begin(), plaintext->end()));
    if (!wire || !hasVersion(*wire)) return std::nullopt;
    if (const json::Value* end = wire->member("end")) {
        if (!end->boolean() || !*end->boolean()) return std::nullopt;
        return OpenedPosition{};
    }
    const auto latitude = degrees(*wire, "lat");
    const auto longitude = degrees(*wire, "lon");
    const auto accuracy = whole(*wire, "acc", 0, Position::maxAccuracy);
    const auto measuredAt = whole(*wire, "ts", createdAt - maxMeasuredBefore, createdAt);
    if (!latitude || !longitude || !accuracy || !measuredAt) return std::nullopt;
    const Position position{*latitude, *longitude, *accuracy, *measuredAt};
    if (!position.isSound()) return std::nullopt;
    return OpenedPosition{position};
}

std::string PositionEvent::json() const {
    return GuestRoomEvent{id, pubkey, createdAt, kind, tags, content, sig}.json();
}

std::string PositionEvent::request(const std::vector<std::string>& authors) {
    std::string listed;
    for (const auto& author : authors) listed += (listed.empty() ? "" : ",") + quoted(author);
    return "[\"REQ\",\"kannu\",{\"#d\":[\"position\"],\"authors\":[" + listed + "],\"kinds\":[" +
           std::to_string(positionKind) + "]}]";
}

}  // namespace kannu
