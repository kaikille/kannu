#pragma once

#include <chrono>
#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <set>
#include <string>
#include <tuple>
#include <utility>
#include <vector>

#include "kannu/chat_service.h"
#include "kannu/location_share_store.h"
#include "kannu/location_signal.h"
#include "kannu/models.h"
#include "kannu/position_transport.h"

namespace kannu {

template <typename Value>
class Listeners;
class Tasks;

// The location shares in one account's groups: who shares now and where they are, and the shares
// this device runs. src/docs/design.md has the rules, which every platform implements alike.
class LocationShares {
public:
    // A member whose location share counts now.
    struct Sharer {
        std::string accountId;
        // The share's end in seconds since 1970. Empty for one that runs until the person stops it.
        std::optional<std::int64_t> until;
        // When its last 4840 was sent, in seconds since 1970.
        std::int64_t announcedAt = 0;
        // Empty before the first position, after the closing event and for one a day old.
        std::optional<Position> position;
        // How old the position is, in seconds.
        std::int64_t age = 0;

        bool operator==(const Sharer&) const = default;
    };

    // A share this device runs.
    struct Own {
        enum class State {
            running,
            // No relay of the group answered at the last send, so the others get no position.
            // Over with the first send that one answers, which each later send tries for.
            noAnswer,
        };

        std::string groupId;
        std::optional<std::int64_t> until;
        State state = State::running;

        bool operator==(const Own&) const = default;
    };

    // What became of a position in one group.
    enum class Outcome {
        sent,
        // Less than minInterval after the last one under the share's key, or after the last time
        // the relays were asked, which serves every share at once.
        tooSoon,
        // The share is over: its time came, another device of the account ended or replaced it, or
        // this device is no longer in the group.
        ended,
        // No relay of the group answered, so someone taken out of it could still have the key.
        noAnswer,
        // The group could not be read, the position not sent or a new key not handed out.
        failed,
    };

    // How far a stop came.
    enum class Stopped {
        // The group was told, and no position is left on a relay.
        told,
        // It has ended here. The group or a relay is still to be told, which resume does.
        waiting,
        // As waiting, and this device could not write it down. Every later call tries again. An
        // app that is closed before one succeeds may run the share again after its next start, or
        // leave the group untold.
        notKept,
    };

    // Milliseconds since 1970.
    using Clock = std::function<std::int64_t()>;

    // How long a 4840 counts, in milliseconds, how far ahead of the clock one may be, and how old
    // one gets before the next goes out.
    static constexpr std::int64_t noticeLifetime = 7LL * 24 * 3600 * 1000;
    static constexpr std::int64_t renewAfter = 6LL * 24 * 3600 * 1000;
    // Seconds between two positions under one key.
    static constexpr std::int64_t minInterval = 60;
    // How many seconds ahead of the clock a position's event may be before it has to wait.
    static constexpr std::int64_t maxAhead = 600;
    // How long after the relays answered a position may still go out, in milliseconds.
    static constexpr std::int64_t answerLifetime = 10'000;
    static constexpr std::chrono::milliseconds signOutLimit{10'000};

    // Follows the groups' events from here on. Throws when the store cannot be read. An empty
    // clock reads the system's.
    LocationShares(Account account, std::shared_ptr<ChatService> service,
                   std::shared_ptr<PositionTransport> transport,
                   std::shared_ptr<LocationShareStore> store, Clock now = {});
    // Waits for what is under way, which with a silent relay takes some 20 seconds. Not for the
    // thread of a window.
    ~LocationShares();

    LocationShares(const LocationShares&) = delete;
    LocationShares& operator=(const LocationShares&) = delete;

    void setLog(std::function<void(const std::string&)> log);
    // The group in which something changed, a share of this device's too. What only time changes,
    // such as an age or an end, is not told: ask sharers again. The handler calls nothing here that
    // blocks.
    std::unique_ptr<Subscription> changes(std::function<void(const std::string& groupId)> onChange);

    // Reads who shares with a group from this device's storage, which every later event of a
    // share there does too. Blocks, and throws what the service throws.
    void follow(const std::string& groupId);
    // The members who share with the group now, this account too. Does not block.
    std::vector<Sharer> sharers(const std::string& groupId);
    // Takes the group's positions from the relays until closeMap or the next openMap. Reads the
    // group as follow does, and throws only when nothing has read it before.
    void openMap(const std::string& groupId);
    void closeMap();

    // The shares this device runs now. Does not block.
    std::vector<Own> own();
    // Shares with a group until a time in seconds since 1970, or until stop, in place of a share
    // of this account that runs there. An end that has passed starts nothing, nor does a start
    // that a stop or stopAll overtakes. Blocks as ChatService::catchUp does. Throws when no relay
    // of the group answered or the group could not be told, and nothing is shared then.
    // A position goes out in the same call when Marmot published the 4840 at once and the group is
    // still as the relays had it. The next send is due at once when it did not.
    void start(const std::string& groupId, const std::optional<std::int64_t>& until,
               const std::optional<Position>& position = {});
    // Sends the position to every group this device shares with, by group. Empty when there is
    // none and for a position that is not sound or was measured over an hour ago. Blocks as start
    // does when a position is due: it goes only to a group whose relays answered in this call. One
    // that was measured an hour ago by then goes nowhere, and those groups are not among these.
    std::map<std::string, Outcome> send(const Position& position);
    // Ends the account's share with the group, whichever device runs it. Waits for no start or
    // send that is under way, and neither shares anything more. Throws only when the group could
    // not be read and no share of the account is known there.
    Stopped stop(const std::string& groupId);
    // Ends this device's shares of a group whose invitation the person accepts, since one from
    // before it is not to go on. For the app to call before ChatService::acceptInvitation: it
    // sends nothing, and the next resume or look tells the group. A start that waits meanwhile
    // shares nothing. When it cannot be written down
    // the share has ended all the same and every later call tries again, but an app that is closed
    // before one succeeds may run the share again after its next start.
    void endBeforeAccepting(const std::string& groupId);
    // Ends every share of this device before the account signs out, within the limit, and deletes
    // their keys whether that worked or not. This object shares nothing from then on. Gives the
    // groups that were not told, or whose last position is still on a relay. Throws when the store
    // cannot be written.
    std::vector<std::string> stopAll(std::chrono::milliseconds limit = signOutLimit);
    // Goes on with what is left of a stop or a change of key and ends the shares that are over; a
    // new key goes out with the next position. For the app's start and for each time the system
    // wakes it.
    void resume();

private:
    // How far a notice of this account's has come. One the group went on without is no longer
    // among the stored ones.
    enum class Told { no, refused, waiting, published };

    // What one account said of its shares in a group.
    struct Said {
        // The 4840 with the highest at.
        std::optional<LocationShareNotice> latest;
        std::set<std::string> ended;
    };

    // The newest event taken from an account's share.
    struct Taken {
        std::string share;
        std::string author;
        std::string id;
        std::int64_t createdAt = 0;
        std::optional<Position> position;
    };

    // Whether work for a group is under way, and whether it was asked for since that began.
    struct Turn {
        bool isRunning = false;
        bool isDue = false;
    };

    struct Group {
        bool isRead = false;
        // The reads that failed since the last one that worked, and whether the next is set.
        int failures = 0;
        bool isReadAgain = false;
        // How often this device left it.
        int departures = 0;
        Turn reading;
        Turn checking;
        GroupRoster roster;
        // By account, as the rest.
        std::map<std::string, Said> said;
        std::map<std::string, Taken> taken;
        // The newest event of the share that counts that is still too far ahead of the clock.
        std::map<std::string, PositionEvent> early;
    };

    // An account, and the author and the key its share has now.
    using Asked = std::tuple<std::string, std::string, std::string>;

    // One closing event and one 4841 of a share at a time.
    struct Turns {
        std::shared_ptr<std::mutex> closing;
        std::shared_ptr<std::mutex> telling;
    };

    std::int64_t seconds() const { return now_() / 1000; }

    void handle(const GroupEvent& event);
    void inTurn(Turn Group::* kind, const std::string& groupId, std::function<void()> work);
    bool spawn(std::function<void()> work);
    void react(const std::string& groupId);
    GroupRoster look(const std::string& groupId);
    bool isDisbanded(const std::string& groupId);
    void read(const std::string& groupId);
    void ask();
    void take(const PositionEvent& event);
    void publish(const std::string& groupId);
    bool tell(const LocationShareNotice& notice, const std::string& groupId);
    std::vector<std::pair<LocationShareNotice, Told>> ownNotices(const std::string& groupId);
    Told told(const std::string& groupId,
              const std::function<bool(const LocationShareNotice&)>& isIt);

    // Called with the lock held.
    bool counts(const Said& said) const;
    bool takes(const PositionEvent& event, const LocationShareNotice& notice, Taken& taken) const;
    void takeDue(Group& group) const;
    std::int64_t nextAt(const std::string& groupId);
    void save();
    void endNow(OwnLocationShare& share, bool owesOff);
    void endAll(const std::string& groupId);
    bool isWanted(const std::string& groupId, std::uint64_t stops);

    // The shares of this device, by the share's id.
    std::vector<std::string> ownIds(const std::string& groupId = {});
    std::optional<OwnLocationShare> ownShare(const std::string& id);
    std::optional<OwnLocationShare> change(const std::string& id,
                                           const std::function<void(OwnLocationShare&)>& apply);
    void keep();
    void end(const std::string& id, bool owesOff);
    bool isOver(const OwnLocationShare& share) const;
    bool isRecent(std::int64_t at) const;
    bool isCurrent(const Position& position) const;
    bool holds(std::int64_t answeredAt) const;
    bool isNewKeyDue(const OwnLocationShare& share, const GroupRoster& roster, Told told) const;
    Told announced(const OwnLocationShare& share);
    bool isOnItsWay(const OwnLocationShare& share);
    // From here to goesOn with working_ held.
    Told settle(const std::string& id);
    void announce(const std::string& id);
    std::set<std::string> catchUp(const std::vector<std::string>& groupIds);
    void noteAnswer(const std::string& id, const std::string& groupId, bool isAnswered);
    std::optional<Outcome> waitingOutcome(const OwnLocationShare& share);
    void sendAll(const Position& position, std::map<std::string, Outcome>& outcomes,
                 std::vector<std::string>& looked);
    Outcome sendTo(const std::string& id, const Position& position, std::int64_t answeredAt);
    Outcome put(const std::string& id, const Position& position, std::int64_t answeredAt);
    void sendFirst(const std::string& id, const Position& position, std::int64_t answeredAt);
    bool goesOn(const std::string& id);
    // These with or without it.
    void tidy(const std::string& id);
    bool finish(const std::string& id);
    std::set<std::string> finishAll(const std::vector<std::string>& ids,
                                    std::optional<std::chrono::milliseconds> limit = {});
    std::optional<std::string> shareElsewhere(const std::string& groupId);
    bool isStopped(const std::string& id);
    void tellEnd(const std::string& id);
    bool isEndTold(const OwnLocationShare& share);
    Turns turnsOf(const std::string& id);
    void closeReplaced(const std::string& id);
    bool isPositionGone(const std::string& id, const OwnLocationShare::Keys& keys);
    void forget(const std::string& id, const OwnLocationShare::Keys& keys);
    void check(const std::string& id);
    void checkAll(const std::string& groupId);
    void note(const std::string& line);

    const Account account_;
    const std::shared_ptr<ChatService> service_;
    const std::shared_ptr<PositionTransport> transport_;
    const std::shared_ptr<LocationShareStore> store_;
    const Clock now_;
    const std::shared_ptr<Listeners<std::string>> listeners_;

    std::mutex logMutex_;
    std::function<void(const std::string&)> log_;

    // One start, one send or one look at a running share at a time. Ending a share never waits for
    // it. Taken before the others.
    std::mutex working_;
    // One change of what the relays are asked at a time. Taken before mutex_.
    std::mutex asking_;
    std::set<Asked> asked_;
    // One look at a group at a time, so that no older one replaces a newer. Taken before mutex_.
    std::mutex looking_;

    std::mutex mutex_;
    std::map<std::string, Group> groups_;
    std::optional<std::string> openGroup_;
    // How often a map was opened or closed. An openMap that finds another count after its look
    // leaves the map to the later call.
    std::uint64_t mapChanges_ = 0;
    std::vector<OwnLocationShare> own_;
    std::map<std::string, Turns> turns_;
    // The shares that were stopped since the app started and still owe something.
    std::set<std::string> stopped_;
    // The shares for whose group no relay answered at the last look, and when that was.
    std::set<std::string> unanswered_;
    std::int64_t lookedAt_ = 0;
    // How often a group's share was stopped here, or its invitation accepted. A start that finds
    // another count than it began with gives up.
    std::map<std::string, std::uint64_t> stops_;
    bool isSigningOut_ = false;
    bool hasSignedOut_ = false;
    // Whether the store has own_ as it is, and whether it has every end among them.
    bool isSaved_ = true;
    bool isStopSaved_ = true;

    std::unique_ptr<Tasks> tasks_;
    std::unique_ptr<Subscription> events_;
};

}  // namespace kannu
