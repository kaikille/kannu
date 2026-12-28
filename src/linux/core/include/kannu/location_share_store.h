#pragma once

#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <vector>

namespace kannu {

// A share this device runs, with what it has to know after a restart to go on with it or to end
// it.
struct OwnLocationShare {
    struct Keys {
        // The secret half of the 4840's author, and its key.
        std::string secret;
        std::string key;
        // The created_at of the last position under them, sent or only tried, 0 before the first.
        std::int64_t lastEventAt = 0;
        // When a relay last took one, in seconds since 1970, 0 before the first.
        std::int64_t lastSentAt = 0;

        bool operator==(const Keys&) const = default;
    };

    std::string groupId;
    std::string share;
    // The share's end in seconds since 1970. Empty for one that runs until the person stops it.
    std::optional<std::int64_t> until;
    Keys current;
    // Earlier keys whose closing event has still to go.
    std::vector<Keys> replaced;
    // The at of the last 4840, and whether one with the current keys was published at the last
    // look.
    std::int64_t at = 0;
    bool isAnnounced = false;
    // The group as it was when the current keys were made: its epoch, and its members with the
    // number of devices of each.
    std::uint64_t epoch = 0;
    std::map<std::string, int> devices;
    // Set before anything is sent. The share stays here until its 4841, while that is owed, was
    // published and its closing events have gone out.
    bool hasEnded = false;
    bool owesOff = false;

    bool operator==(const OwnLocationShare&) const = default;

    // What a store of any platform keeps for an account's shares, and reads back. Throws for a
    // text that json did not write.
    static std::string json(const std::vector<OwnLocationShare>& shares);
    static std::vector<OwnLocationShare> fromJson(const std::string& text);
};

// Where a device keeps the shares it runs, by account. They hold secret keys: a real store is one
// that only this device can read, and nothing of them is logged.
class LocationShareStore {
public:
    virtual ~LocationShareStore() = default;

    // Both throw when the store cannot be read or written.
    virtual std::vector<OwnLocationShare> load(const std::string& accountId) = 0;
    // Replaces what was kept. An empty list leaves nothing of the account.
    virtual void save(const std::string& accountId,
                      const std::vector<OwnLocationShare>& shares) = 0;
};

}  // namespace kannu
