#include "kannu/guest_signal.h"

#include <cmath>

#include "json.h"
#include "kannu/call_signal.h"

namespace kannu {

namespace {

using guest_crypto::fromBase64;
using guest_crypto::fromHex;
using json::quoted;

// A key that is absent or null counts as missing, as Swift's decodeIfPresent has it. A key of
// another type makes the whole message malformed.
const json::Value* field(const json::Value& object, const std::string& key) {
    const json::Value* value = object.member(key);
    if (!value || value->isNull()) return nullptr;
    return value;
}

// A whole number that a double holds exactly. 2^53 is none: 2^53 + 1 reads as the same double.
std::optional<std::int64_t> integer(const json::Value& value) {
    const double* number = value.number();
    constexpr double limit = 9007199254740991.0;  // 2^53 - 1
    if (!number || std::floor(*number) != *number || *number > limit || *number < -limit)
        return std::nullopt;
    return static_cast<std::int64_t>(*number);
}

struct Reading {
    const json::Value& object;
    bool bad = false;

    std::optional<std::string> text(const std::string& key) {
        const json::Value* value = field(object, key);
        if (!value) return std::nullopt;
        if (!value->string()) {
            bad = true;
            return std::nullopt;
        }
        return *value->string();
    }

    std::optional<std::int64_t> whole(const std::string& key) {
        const json::Value* value = field(object, key);
        if (!value) return std::nullopt;
        auto number = integer(*value);
        if (!number) bad = true;
        return number;
    }

    std::optional<bool> flag(const std::string& key) {
        const json::Value* value = field(object, key);
        if (!value) return std::nullopt;
        if (!value->boolean()) {
            bad = true;
            return std::nullopt;
        }
        return *value->boolean();
    }
};

bool isHex(const std::string& text, std::size_t bytes) {
    auto decoded = fromHex(text);
    return decoded && decoded->size() == bytes;
}

std::size_t codePoints(const std::string& text) {
    std::size_t count = 0;
    for (const char c : text)
        if ((static_cast<unsigned char>(c) & 0xc0) != 0x80) ++count;
    return count;
}

// What NIP-01 hashes for the event's id.
std::string serialized(const GuestRoomEvent& event) {
    const std::string room =
        event.tags.empty() || event.tags.front().empty() ? "" : event.tags.front().back();
    return "[0,\"" + event.pubkey + "\"," + std::to_string(event.createdAt) + "," +
           std::to_string(event.kind) + ",[[\"h\",\"" + room + "\"]],\"" + event.content + "\"]";
}

std::optional<GuestRoomEvent> eventOf(const json::Value& value) {
    if (!value.object()) return std::nullopt;
    Reading reading{value};
    GuestRoomEvent event;
    auto id = reading.text("id");
    auto pubkey = reading.text("pubkey");
    auto createdAt = reading.whole("created_at");
    auto kind = reading.whole("kind");
    auto content = reading.text("content");
    auto sig = reading.text("sig");
    const json::Value* tags = field(value, "tags");
    if (reading.bad || !id || !pubkey || !createdAt || !kind || !content || !sig || !tags ||
        !tags->array())
        return std::nullopt;
    for (const auto& tag : *tags->array()) {
        if (!tag.array()) return std::nullopt;
        std::vector<std::string> parts;
        for (const auto& part : *tag.array()) {
            if (!part.string()) return std::nullopt;
            parts.push_back(*part.string());
        }
        event.tags.push_back(std::move(parts));
    }
    event.id = *id;
    event.pubkey = *pubkey;
    event.createdAt = *createdAt;
    event.kind = *kind;
    event.content = *content;
    event.sig = *sig;
    return event;
}

std::string hostJson(const GuestHostProof& host) {
    return "{\"key\":" + quoted(host.key) + ",\"sig\":" + quoted(host.sig) + "}";
}

}  // namespace

// The event

std::optional<GuestRoomEvent> GuestRoomEvent::make(const std::string& content,
                                                   const std::string& roomId, const GuestKey& key,
                                                   std::int64_t createdAt) {
    if (!isHex(roomId, 32) || !fromBase64(content)) return std::nullopt;
    GuestRoomEvent event;
    event.pubkey = key.publicKey();
    event.createdAt = createdAt;
    event.kind = roomKind;
    event.tags = {{"h", roomId}};
    event.content = content;
    const Bytes hash = guest_crypto::sha256(guest_crypto::bytes(serialized(event)));
    auto signature = key.signature(hash);
    if (!signature) return std::nullopt;
    event.id = guest_crypto::hex(hash);
    event.sig = guest_crypto::hex(*signature);
    return event;
}

std::optional<GuestRoomEvent> GuestRoomEvent::fromJson(const std::string& text) {
    auto value = json::parse(text);
    if (!value) return std::nullopt;
    return eventOf(*value);
}

bool GuestRoomEvent::isSound(const std::string& roomId) const {
    const std::vector<std::vector<std::string>> roomTags = {{"h", roomId}};
    auto key = fromHex(pubkey);
    auto signature = fromHex(sig);
    if (kind != roomKind || tags != roomTags || !key || key->size() != 32 || !signature ||
        signature->size() != 64 || !fromBase64(content))
        return false;
    const Bytes hash = guest_crypto::sha256(guest_crypto::bytes(serialized(*this)));
    return guest_crypto::hex(hash) == id && GuestKey::isValid(*signature, hash, *key);
}

std::string GuestRoomEvent::json() const {
    std::string out = "{\"content\":" + quoted(content) +
                      ",\"created_at\":" + std::to_string(createdAt) + ",\"id\":" + quoted(id) +
                      ",\"kind\":" + std::to_string(kind) + ",\"pubkey\":" + quoted(pubkey) +
                      ",\"sig\":" + quoted(sig) + ",\"tags\":[";
    for (std::size_t tag = 0; tag < tags.size(); ++tag) {
        out += tag == 0 ? "[" : ",[";
        for (std::size_t part = 0; part < tags[tag].size(); ++part)
            out += (part == 0 ? "" : ",") + quoted(tags[tag][part]);
        out += "]";
    }
    return out + "]}";
}

// The signal

std::string GuestSignal::cutName(const std::string& text) {
    std::size_t count = 0;
    for (std::size_t index = 0; index < text.size(); ++index) {
        if ((static_cast<unsigned char>(text[index]) & 0xc0) == 0x80) continue;
        if (++count > maxNameLength) return text.substr(0, index);
    }
    return text;
}

std::string GuestSignal::plaintext(const std::optional<GuestHostProof>& host) const {
    const char* t = "join";
    switch (type) {
    case Type::join: break;
    case Type::leave: t = "leave"; break;
    case Type::offer: t = "offer"; break;
    case Type::answer: t = "answer"; break;
    case Type::remove: t = "remove"; break;
    case Type::mute: t = "mute"; break;
    case Type::end: t = "end"; break;
    }
    const bool linking = type == Type::offer || type == Type::answer;
    std::string out = "{";
    if (type == Type::mute) out += "\"at\":" + std::to_string(at) + ",";
    if (type == Type::remove || type == Type::mute) out += "\"device\":" + quoted(device) + ",";
    if (host) out += "\"host\":" + hostJson(*host) + ",";
    if (linking) out += "\"link\":" + quoted(link) + ",";
    if (type == Type::join || linking) out += "\"name\":" + quoted(name) + ",";
    if (type == Type::mute) out += std::string("\"on\":") + (on ? "true" : "false") + ",";
    if (linking) out += "\"sdp\":" + quoted(sdp) + ",";
    out += "\"t\":" + quoted(t) + ",";
    if (linking) out += "\"to\":" + quoted(to) + ",";
    return out + "\"v\":" + std::to_string(version) + "}";
}

std::optional<OpenedGuestSignal> GuestSignal::parse(const std::string& plaintext) {
    auto wire = json::parse(plaintext);
    if (!wire || !wire->object()) return std::nullopt;
    Reading reading{*wire};
    auto v = reading.whole("v");
    auto t = reading.text("t");
    auto name = reading.text("name");
    auto to = reading.text("to");
    auto device = reading.text("device");
    auto link = reading.text("link");
    auto sdp = reading.text("sdp");
    auto on = reading.flag("on");
    auto at = reading.whole("at");
    std::optional<GuestHostProof> host;
    if (const json::Value* proof = field(*wire, "host")) {
        if (!proof->object()) return std::nullopt;
        Reading inner{*proof};
        auto key = inner.text("key");
        auto sig = inner.text("sig");
        if (inner.bad || !key || !sig) return std::nullopt;
        host = GuestHostProof{*key, *sig};
    }
    if (reading.bad || !v || *v != version || !t) return std::nullopt;
    auto opened = [&](GuestSignal signal) { return OpenedGuestSignal{std::move(signal), host}; };
    if (*t == "join") {
        if (!name || codePoints(*name) > maxNameLength) return std::nullopt;
        return opened(join(*name));
    }
    if (*t == "leave") return opened(leave());
    if (*t == "offer" || *t == "answer") {
        if (!to || !isKey(*to) || !link || !CallSignal::isId(*link) || !sdp || sdp->empty() ||
            sdp->size() > CallSignal::maxDescriptionBytes)
            return std::nullopt;
        if (name && codePoints(*name) > maxNameLength) return std::nullopt;
        const auto described = *t == "offer" ? offer : answer;
        return opened(described(*to, *link, *sdp, name.value_or("")));
    }
    if (*t == "remove") {
        if (!device || !isKey(*device)) return std::nullopt;
        return opened(remove(*device));
    }
    if (*t == "mute") {
        if (!device || !isKey(*device) || !on || !at || *at < 0) return std::nullopt;
        return opened(mute(*device, *on, *at));
    }
    if (*t == "end") return opened(end());
    return std::nullopt;
}

std::optional<GuestRoomEvent> GuestSignal::sealed(const GuestRoom& room, const GuestKey& key,
                                                  const std::optional<GuestHostProof>& host,
                                                  std::int64_t createdAt) const {
    auto device = fromHex(key.publicKey());
    if (!device) return std::nullopt;
    auto sealed = guest_crypto::seal(guest_crypto::bytes(plaintext(host)), room.contentKey, *device);
    if (!sealed) return std::nullopt;
    return GuestRoomEvent::make(guest_crypto::base64(*sealed), room.id, key, createdAt);
}

std::optional<OpenedGuestSignal> GuestSignal::open(const GuestRoomEvent& event,
                                                   const GuestRoom& room) {
    auto sealed = fromBase64(event.content);
    auto device = fromHex(event.pubkey);
    if (!sealed || !device) return std::nullopt;
    auto plaintext = guest_crypto::open(*sealed, room.contentKey, *device);
    if (!plaintext) return std::nullopt;
    return parse(std::string(plaintext->begin(), plaintext->end()));
}

bool GuestSignal::isKey(const std::string& text) {
    return isHex(text, 32);
}

// The group's notices

std::string GuestRoomNotice::content() const {
    std::string out = "{\"code\":" + quoted(code.characters) + ",";
    if (type == Type::open) out += "\"secret\":" + quoted(secret) + ",";
    return out + "\"v\":" + std::to_string(GuestSignal::version) + "}";
}

std::optional<GuestRoomNotice> GuestRoomNotice::parse(std::uint64_t kind,
                                                      const std::string& content) {
    if (kind != openKind && kind != closedKind) return std::nullopt;
    auto wire = json::parse(content);
    if (!wire || !wire->object()) return std::nullopt;
    Reading reading{*wire};
    auto v = reading.whole("v");
    auto text = reading.text("code");
    auto secret = reading.text("secret");
    if (reading.bad || !v || *v != GuestSignal::version || !text) return std::nullopt;
    auto code = GuestRoomCode::read(*text);
    if (!code) return std::nullopt;
    if (kind == closedKind) return closed(*code);
    if (!secret) return std::nullopt;
    auto key = GuestKey::fromSecretHex(*secret);
    if (!key || GuestRoom::codeOf(*key) != *code) return std::nullopt;
    return open(*code, *secret);
}

// The relays

GuestRelayMessage GuestRelayMessage::parse(const std::string& text) {
    GuestRelayMessage message;
    auto value = json::parse(text);
    const json::Array* parts = value ? value->array() : nullptr;
    if (!parts || parts->empty() || !parts->front().string()) return message;
    const std::string& type = *parts->front().string();
    if (type == "EVENT") {
        if (parts->size() != 3) return message;
        auto event = eventOf((*parts)[2]);
        if (!event) return message;
        message.type = Type::event;
        message.event = std::move(event);
    } else if (type == "OK") {
        if (parts->size() < 3 || !(*parts)[1].string() || !(*parts)[2].boolean()) return message;
        message.type = Type::ok;
        message.id = *(*parts)[1].string();
        message.took = *(*parts)[2].boolean();
        if (parts->size() > 3 && parts->back().string()) message.reason = *parts->back().string();
    } else if (type == "CLOSED") {
        message.type = Type::closed;
    }
    return message;
}

std::string GuestRelayMessage::request(const std::string& roomId, std::int64_t now) {
    return "[\"REQ\",\"kannu\",{\"#h\":[" + quoted(roomId) +
           "],\"kinds\":[" + std::to_string(GuestRoomEvent::roomKind) +
           "],\"since\":" + std::to_string(now - GuestRoomEvent::maxAge) + "}]";
}

bool GuestEventFilter::takes(const GuestRoomEvent& event, const std::string& roomId) {
    if (seen_.contains(event.id) || !event.isSound(roomId)) return false;
    seen_.insert(event.id);
    return true;
}

}  // namespace kannu
