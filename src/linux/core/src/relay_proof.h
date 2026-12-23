#pragma once

#include <algorithm>
#include <chrono>
#include <cstdint>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <utility>

namespace kannu {

// Which groups have had an answer from their relays since those were connected anew, judged look by
// look from what Marmot says of them. It has no network and no clock of its own, so that the rule
// can be tested alone. src/docs/design.md has what Marmot does behind it.
class RelayProof {
public:
    // Of uptime(), which counts a sleep too.
    using Time = std::chrono::milliseconds;

    // How long a group has to be quiet for its roster to be as the relays have it.
    static constexpr Time settleTime{3000};
    // How long the relays get to answer with that.
    static constexpr Time answerTime{10'000};
    // How soon after a new connection Marmot lists the group whose relay it is.
    static constexpr Time listingTime{2000};
    // Nobody knows what went on between two looks that are further apart.
    static constexpr Time longestGap{1000};
    // After a longer one the computer slept, and the connections are from before that.
    static constexpr Time longestPause{5000};
    // How far into a second of the system's clock a new connection is still made.
    static constexpr Time latestStart{100};

    // How long a new connection waits, by the system's clock. Marmot counts in whole seconds what
    // a relay owes: with the connection in one second and the answer in the next it lists the
    // group on, for seconds or until the connection after that.
    static Time untilConnecting(Time wallClock) {
        const auto into = wallClock % 1000;
        return into > latestStart ? Time(1000) - into : Time(0);
    }

    struct Group {
        // Whether Marmot lists it as catching up.
        bool isListed = false;
        // Whether every relay it has is connected.
        bool isConnected = false;
        // Whether Marmot takes in what others change there.
        bool takesChangesIn = false;
        std::uint64_t epoch = 0;
    };

    struct Look {
        // When it began and when all of it was read.
        Time from{0};
        Time to{0};
        // Whether the account's worker answered at once. The rest is an old copy when it did not.
        bool isRenewed = false;
        std::map<std::string, Group> groups;
    };

    // For relays that were connected at this time, with the groups that were listed before that.
    RelayProof(const std::set<std::string>& groupIds, const std::set<std::string>& listedBefore,
               Time now)
        : begun_(now), connected_(now), last_(now) {
        for (const auto& id : groupIds)
            states_.emplace(id, State{.isOldListing = listedBefore.contains(id), .since = now});
    }

    // A group that is not listed may just as well not have been looked at yet, so it counts only
    // once it was listed after the new connection and is not any more.
    void list(const std::set<std::string>& groupIds) {
        for (auto& [id, state] : states_) {
            state.isListed = groupIds.contains(id);
            if (!state.isListed)
                state.isOldListing = false;
            else if (!state.isOldListing)
                state.wasListed = true;
        }
    }

    void add(const Look& look) {
        const auto gap = look.to - std::exchange(last_, look.to);
        isLate_ = look.to - begun_ > answerTime;
        hasSlept_ = hasSlept_ || gap > longestPause;
        std::set<std::string> listed;
        for (const auto& [id, group] : look.groups)
            if (group.isListed) listed.insert(id);
        list(listed);
        for (auto& [id, state] : states_) {
            const auto found = look.groups.find(id);
            const Group group = found == look.groups.end() ? Group{} : found->second;
            const bool isSameEpoch = std::exchange(state.epoch, group.epoch) == group.epoch;
            const bool hasAnswered =
                look.isRenewed && group.isConnected && state.wasListed && !state.isListed;
            state.isHeldBack = hasAnswered && !group.takesChangesIn;
            if (!hasAnswered || !group.takesChangesIn || !isSameEpoch || gap > longestGap) {
                state.since = look.to;
                state.isProven = false;
            } else if (look.from - state.since >= settleTime && !isLate_) {
                state.isProven = true;
            }
        }
    }

    // Starts the quiet time of every group again.
    void startAgain(Time now) {
        for (auto& [id, state] : states_) {
            state.since = now;
            state.isProven = false;
        }
    }

    // The groups whose relays are to be connected once more, which happens once: the new
    // connection had nothing to ask for, or Marmot has not looked at it yet.
    std::set<std::string> unlisted() const {
        std::set<std::string> ids;
        if (isRepeated_ || last_ - connected_ < listingTime) return ids;
        for (const auto& [id, state] : states_)
            if (!state.wasListed && !state.isListed) ids.insert(id);
        return ids;
    }
    void connectedAgain(Time now) {
        isRepeated_ = true;
        connected_ = now;
    }

    // Whether a listing is still waited for, which can be over within a few milliseconds.
    bool isWaitingForListing() const {
        return last_ - connected_ < listingTime &&
               std::any_of(
                   states_.begin(), states_.end(),
                   [](const auto& each) { return !each.second.wasListed; });
    }
    // Whether Marmot keeps the changes back in a group whose relays answered.
    bool isHeldBack() const {
        return std::any_of(states_.begin(), states_.end(),
                           [](const auto& each) { return each.second.isHeldBack; });
    }

    bool isOver() const { return hasSlept_ || isLate_ || proven().size() == states_.size(); }
    // The groups whose relays answered and which have been quiet since, as of the last look.
    std::set<std::string> proven() const {
        std::set<std::string> ids;
        if (hasSlept_) return ids;
        for (const auto& [id, state] : states_)
            if (state.isProven) ids.insert(id);
        return ids;
    }

private:
    struct State {
        // Listed without a break since before the new connection.
        bool isOldListing = false;
        bool isListed = false;
        // Listed at least once since then.
        bool wasListed = false;
        bool isHeldBack = false;
        bool isProven = false;
        std::optional<std::uint64_t> epoch{};
        // When it was last not quiet.
        Time since{0};
    };

    const Time begun_;
    Time connected_;
    Time last_;
    bool isRepeated_ = false;
    bool isLate_ = false;
    bool hasSlept_ = false;
    std::map<std::string, State> states_;
};

}  // namespace kannu
