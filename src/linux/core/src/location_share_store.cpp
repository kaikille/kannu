#include "kannu/location_share_store.h"

#include <cmath>
#include <sstream>
#include <utility>

#include "json.h"
#include "kannu/models.h"

namespace kannu {

namespace {

constexpr int version = 1;
constexpr double maxWhole = 9'007'199'254'740'991;

[[noreturn]] void refuse() {
    throw Error(Error::Code::other, "the kept location shares cannot be read");
}

const json::Value& field(const json::Value& object, const char* name) {
    const auto* value = object.member(name);
    if (!value) refuse();
    return *value;
}

std::string text(const json::Value& object, const char* name) {
    const auto* value = field(object, name).string();
    if (!value) refuse();
    return *value;
}

std::int64_t whole(const json::Value& value) {
    const auto* number = value.number();
    if (!number || std::trunc(*number) != *number || std::abs(*number) > maxWhole) refuse();
    return static_cast<std::int64_t>(*number);
}

bool flag(const json::Value& object, const char* name) {
    const auto* value = field(object, name).boolean();
    if (!value) refuse();
    return *value;
}

const char* written(bool value) { return value ? "true" : "false"; }

void write(std::ostream& out, const OwnLocationShare::Keys& keys) {
    out << R"({"secret":)" << json::quoted(keys.secret) << R"(,"key":)" << json::quoted(keys.key)
        << R"(,"lastEventAt":)" << keys.lastEventAt << R"(,"lastSentAt":)" << keys.lastSentAt
        << "}";
}

OwnLocationShare::Keys keysOf(const json::Value& value) {
    return {text(value, "secret"), text(value, "key"), whole(field(value, "lastEventAt")),
            whole(field(value, "lastSentAt"))};
}

void write(std::ostream& out, const OwnLocationShare& share) {
    out << R"({"group":)" << json::quoted(share.groupId) << R"(,"share":)"
        << json::quoted(share.share);
    if (share.until) out << R"(,"until":)" << *share.until;
    out << R"(,"current":)";
    write(out, share.current);
    out << R"(,"replaced":[)";
    for (std::size_t i = 0; i < share.replaced.size(); ++i) {
        if (i > 0) out << ",";
        write(out, share.replaced[i]);
    }
    out << R"(],"at":)" << share.at << R"(,"isAnnounced":)" << written(share.isAnnounced)
        << R"(,"epoch":)" << share.epoch << R"(,"devices":{)";
    bool isFirst = true;
    for (const auto& [accountId, count] : share.devices) {
        if (!std::exchange(isFirst, false)) out << ",";
        out << json::quoted(accountId) << ":" << count;
    }
    out << R"(},"hasEnded":)" << written(share.hasEnded) << R"(,"owesOff":)"
        << written(share.owesOff) << "}";
}

OwnLocationShare shareOf(const json::Value& value) {
    OwnLocationShare share;
    share.groupId = text(value, "group");
    share.share = text(value, "share");
    if (const auto* until = value.member("until")) share.until = whole(*until);
    share.current = keysOf(field(value, "current"));
    const auto* replaced = field(value, "replaced").array();
    const auto* devices = field(value, "devices").object();
    if (!replaced || !devices) refuse();
    for (const auto& keys : *replaced) share.replaced.push_back(keysOf(keys));
    for (const auto& [accountId, count] : *devices)
        share.devices[accountId] = static_cast<int>(whole(count));
    share.at = whole(field(value, "at"));
    share.isAnnounced = flag(value, "isAnnounced");
    share.epoch = static_cast<std::uint64_t>(whole(field(value, "epoch")));
    share.hasEnded = flag(value, "hasEnded");
    share.owesOff = flag(value, "owesOff");
    return share;
}

}  // namespace

std::string OwnLocationShare::json(const std::vector<OwnLocationShare>& shares) {
    std::ostringstream out;
    out << R"({"version":)" << version << R"(,"shares":[)";
    for (std::size_t i = 0; i < shares.size(); ++i) {
        if (i > 0) out << ",";
        write(out, shares[i]);
    }
    out << "]}";
    return out.str();
}

std::vector<OwnLocationShare> OwnLocationShare::fromJson(const std::string& text) {
    const auto value = kannu::json::parse(text);
    if (!value || whole(field(*value, "version")) != version) refuse();
    const auto* listed = field(*value, "shares").array();
    if (!listed) refuse();
    std::vector<OwnLocationShare> shares;
    for (const auto& share : *listed) shares.push_back(shareOf(share));
    return shares;
}

}  // namespace kannu
