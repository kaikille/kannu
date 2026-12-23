#include "kannu/location_shares.h"

#include <algorithm>
#include <exception>
#include <future>
#include <system_error>
#include <tuple>
#include <utility>
#include <variant>

#include "kannu/listeners.h"
#include "tasks.h"

namespace kannu {

namespace {

const std::vector<std::uint64_t> kinds{LocationShareNotice::onKind, LocationShareNotice::offKind};

// Seconds after which a notice that Marmot still holds back counts as refused: Marmot keeps the
// row of one it refused as it keeps that of one that waits.
constexpr std::int64_t refusedAfter = 3600;

std::int64_t systemNow() {
    return std::chrono::duration_cast<std::chrono::milliseconds>(
               std::chrono::system_clock::now().time_since_epoch())
        .count();
}

OwnLocationShare::Keys makeKeys() {
    return {GuestKey::make().secretHex(), guest_crypto::hex(guest_crypto::randomBytes(32))};
}

std::string authorOf(const OwnLocationShare::Keys& keys) {
    const auto author = GuestKey::fromSecretHex(keys.secret);
    return author ? author->publicKey() : std::string();
}

// Whether an event is newer than one with that time and id. Of two with the same time the one with
// the lower id counts, as relays have it.
bool isNewer(const PositionEvent& event, std::int64_t createdAt, const std::string& id) {
    return std::tie(event.createdAt, id) > std::tie(createdAt, event.id);
}

}  // namespace

LocationShares::LocationShares(Account account, std::shared_ptr<ChatService> service,
                               std::shared_ptr<PositionTransport> transport,
                               std::shared_ptr<LocationShareStore> store, Clock now)
    : account_(std::move(account)),
      service_(std::move(service)),
      transport_(std::move(transport)),
      store_(std::move(store)),
      now_(now ? std::move(now) : Clock(systemNow)),
      listeners_(std::make_shared<Listeners<std::string>>()),
      own_(store_->load(account_.id)),
      tasks_(std::make_unique<Tasks>()) {
    // A change of these groups is heeded from the start on.
    for (const auto& share : own_) groups_[share.groupId];
    events_ = service_->groupEvents([this](const GroupEvent& event) { handle(event); });
}

LocationShares::~LocationShares() {
    events_.reset();
    closeMap();
    transport_->close();
    tasks_->stop();
    keep();
}

void LocationShares::setLog(std::function<void(const std::string&)> log) {
    std::lock_guard lock(logMutex_);
    log_ = std::move(log);
}

std::unique_ptr<Subscription> LocationShares::changes(
    std::function<void(const std::string&)> onChange) {
    return listeners_->add(std::move(onChange));
}

// What the group says

void LocationShares::handle(const GroupEvent& event) {
    if (event.accountId != account_.id) return;
    const std::string& groupId = event.groupId;
    if (const auto* message = std::get_if<GroupMessage>(&event.payload)) {
        if (!LocationShareNotice::parse(message->kind, message->content)) return;
    } else {
        // A join or a change of the group: who is a member may have changed.
        std::lock_guard lock(mutex_);
        const auto found = groups_.find(groupId);
        if (found == groups_.end()) return;
        if (std::holds_alternative<GroupLeft>(event.payload)) {
            found->second.isRead = true;
            found->second.roster.isThisDeviceIn = false;
            ++found->second.departures;
            // Now and not by the look, which may find this device back in the group already.
            endAll(groupId);
        }
    }
    // Reading the group, telling it and asking the relays wait, which the service's thread does
    // not. A check waits for a send too, which what the others share does not.
    inTurn(&Group::reading, groupId, [this, groupId] {
        read(groupId);
        publish(groupId);
        if (!ownIds(groupId).empty())
            inTurn(&Group::checking, groupId, [this, groupId] { checkAll(groupId); });
    });
}

// Runs one kind of work for a group on a thread of its own, one at a time. However often it is
// asked for meanwhile, it runs once more after that.
void LocationShares::inTurn(Turn Group::* kind, const std::string& groupId,
                            std::function<void()> work) {
    {
        std::lock_guard lock(mutex_);
        Turn& turn = groups_[groupId].*kind;
        turn.isDue = true;
        if (std::exchange(turn.isRunning, true)) return;
    }
    const bool isStarted = spawn([this, kind, groupId, work = std::move(work)] {
        while (true) {
            {
                std::lock_guard lock(mutex_);
                Turn& turn = groups_[groupId].*kind;
                turn.isRunning = std::exchange(turn.isDue, false);
                if (!turn.isRunning) return;
            }
            try {
                work();
            } catch (const std::exception& error) {
                note(std::string("heeding a change failed: ") + error.what());
            }
        }
    });
    if (isStarted) return;
    std::lock_guard lock(mutex_);
    Group& group = groups_[groupId];
    group.*kind = {};
    // The next resume reads it.
    ++group.failures;
}

// False when the system has no thread left.
bool LocationShares::spawn(std::function<void()> work) {
    try {
        tasks_->spawn(std::move(work));
        return true;
    } catch (const std::system_error& error) {
        note(std::string("a thread could not be made: ") + error.what());
        return false;
    }
}

void LocationShares::react(const std::string& groupId) {
    read(groupId);
    publish(groupId);
    checkAll(groupId);
}

void LocationShares::checkAll(const std::string& groupId) {
    for (const auto& id : ownIds(groupId)) check(id);
}

bool LocationShares::counts(const Said& said) const {
    if (!said.latest || said.ended.contains(said.latest->share)) return false;
    const auto now = now_();
    return said.latest->at <= now + noticeLifetime && now - said.latest->at < noticeLifetime &&
           (!said.latest->until || now / 1000 < *said.latest->until);
}

// Judges everything that is stored of the group anew: what counted before may be invalidated now.
GroupRoster LocationShares::look(const std::string& groupId) {
    std::lock_guard looking(looking_);
    std::map<std::string, Said> everyone;
    int departures = 0;
    // One that is through meanwhile is gone from own_, and its 4841 may not be among those read.
    const auto addEnded = [&] {
        for (const auto& share : own_)
            if (share.hasEnded && share.groupId == groupId)
                everyone[account_.id].ended.insert(share.share);
    };
    {
        std::lock_guard lock(mutex_);
        departures = groups_[groupId].departures;
        addEnded();
    }
    auto roster = service_->roster(groupId, account_);
    const auto last = now_() + noticeLifetime;
    for (const auto& [message, isPublished] :
         service_->storedGroupEvents(groupId, kinds, account_)) {
        const auto notice = LocationShareNotice::parse(message.kind, message.content);
        if (!notice || !isPublished) continue;
        Said& said = everyone[message.senderId];
        if (notice->type == LocationShareNotice::Type::off)
            said.ended.insert(notice->share);
        else if (notice->at <= last &&
                 (!said.latest || std::tie(notice->at, notice->author) >
                                      std::tie(said.latest->at, said.latest->author)))
            said.latest = notice;
    }
    std::lock_guard lock(mutex_);
    addEnded();
    Group& group = groups_[groupId];
    // The roster may be from before this device was taken out.
    if (group.departures != departures) roster.isThisDeviceIn = false;
    group.isRead = true;
    group.failures = 0;
    group.roster = roster;
    group.said = std::move(everyone);
    return roster;
}

// Looks whether the group still is one. Marmot may not have told that an admin disbanded it.
bool LocationShares::isDisbanded(const std::string& groupId) {
    try {
        return look(groupId).isDisbanded;
    } catch (const std::exception& error) {
        note(std::string("reading a group failed: ") + error.what());
        return false;
    }
}

// Looks at a group that was read before. When that fails, what was read stays, and it goes again
// after a second and then at longer and longer intervals.
void LocationShares::read(const std::string& groupId) {
    try {
        look(groupId);
        return;
    } catch (const std::exception& error) {
        note(std::string("reading a group failed: ") + error.what());
    }
    std::chrono::seconds delay{};
    {
        std::lock_guard lock(mutex_);
        Group& group = groups_[groupId];
        delay = std::chrono::seconds(1 << std::min(group.failures++, 6));
        const bool hasLeft = group.isRead && !group.roster.isThisDeviceIn;
        if (hasLeft || std::exchange(group.isReadAgain, true)) return;
    }
    try {
        tasks_->after(delay, [this, groupId] {
            {
                std::lock_guard lock(mutex_);
                Group& group = groups_[groupId];
                group.isReadAgain = false;
                if (group.failures == 0) return;
            }
            react(groupId);
        });
    } catch (const std::system_error& error) {
        note(std::string("a thread could not be made: ") + error.what());
        std::lock_guard lock(mutex_);
        groups_[groupId].isReadAgain = false;
    }
}

void LocationShares::follow(const std::string& groupId) {
    look(groupId);
    publish(groupId);
}

void LocationShares::publish(const std::string& groupId) {
    ask();
    listeners_->deliver(groupId);
}

// False while Marmot holds the notice back.
bool LocationShares::tell(const LocationShareNotice& notice, const std::string& groupId) {
    const bool isPublished =
        service_->sendGroupEvent(notice.kind(), notice.content(), {}, groupId, account_);
    read(groupId);
    publish(groupId);
    return isPublished;
}

// What this account told a group, and how far each notice came.
std::vector<std::pair<LocationShareNotice, LocationShares::Told>> LocationShares::ownNotices(
    const std::string& groupId) {
    std::vector<std::pair<LocationShareNotice, Told>> result;
    for (const auto& [message, isPublished] :
         service_->storedGroupEvents(groupId, kinds, account_)) {
        const auto notice = LocationShareNotice::parse(message.kind, message.content);
        if (message.senderId != account_.id || !notice) continue;
        const bool isWaiting = seconds() - message.sentAt < refusedAfter;
        result.emplace_back(*notice, isPublished ? Told::published
                                     : isWaiting ? Told::waiting
                                                 : Told::refused);
    }
    return result;
}

LocationShares::Told LocationShares::told(
    const std::string& groupId, const std::function<bool(const LocationShareNotice&)>& isIt) {
    auto result = Told::no;
    for (const auto& [notice, told] : ownNotices(groupId))
        if (isIt(notice)) result = std::max(result, told);
    return result;
}

// The map

std::vector<LocationShares::Sharer> LocationShares::sharers(const std::string& groupId) {
    std::lock_guard lock(mutex_);
    std::vector<Sharer> result;
    const auto found = groups_.find(groupId);
    if (found == groups_.end() || !found->second.roster.isThisDeviceIn) return result;
    Group& group = found->second;
    takeDue(group);
    const auto now = seconds();
    for (const auto& [accountId, said] : group.said) {
        if (!counts(said) || !group.roster.devices.contains(accountId)) continue;
        Sharer sharer{accountId, said.latest->until, said.latest->at / 1000, std::nullopt, 0};
        const auto taken = group.taken.find(accountId);
        if (taken != group.taken.end() && taken->second.share == said.latest->share &&
            taken->second.position &&
            now - taken->second.position->measuredAt < PositionEvent::lifetime) {
            sharer.position = taken->second.position;
            sharer.age = std::max<std::int64_t>(0, now - sharer.position->measuredAt);
        }
        result.push_back(std::move(sharer));
    }
    return result;
}

void LocationShares::openMap(const std::string& groupId) {
    bool isRead = false;
    std::uint64_t change = 0;
    {
        std::lock_guard lock(mutex_);
        isRead = groups_[groupId].isRead;
        change = ++mapChanges_;
    }
    // What counted when it was read may have been left out since, with no event of its own.
    if (isRead)
        read(groupId);
    else
        look(groupId);
    {
        std::lock_guard lock(mutex_);
        if (mapChanges_ != change) return;
        openGroup_ = groupId;
    }
    ask();
}

void LocationShares::closeMap() {
    {
        std::lock_guard lock(mutex_);
        ++mapChanges_;
        openGroup_.reset();
    }
    ask();
}

void LocationShares::ask() {
    std::lock_guard asking(asking_);
    std::set<Asked> wanted;
    {
        std::lock_guard lock(mutex_);
        const Group* group = openGroup_ ? &groups_[*openGroup_] : nullptr;
        if (group && group->roster.isThisDeviceIn)
            for (const auto& [accountId, said] : group->said)
                if (counts(said) && group->roster.devices.contains(accountId))
                    wanted.emplace(accountId, said.latest->author, said.latest->key);
    }
    // Asked again also for the same authors under another account or key: a relay hands an event
    // over once, and one that no key opened then may open now.
    if (wanted == asked_) return;
    asked_ = std::move(wanted);
    std::set<std::string> authors;
    for (const auto& [accountId, author, key] : asked_) authors.insert(author);
    transport_->subscribe({authors.begin(), authors.end()},
                          [this](const PositionEvent& event) { take(event); });
}

void LocationShares::take(const PositionEvent& event) {
    if (!event.isSound()) return;
    std::string groupId;
    bool isTaken = false;
    {
        std::lock_guard lock(mutex_);
        if (!openGroup_) return;
        groupId = *openGroup_;
        Group& group = groups_[groupId];
        // Two accounts can name the same author: a member can copy another one's 4840.
        for (const auto& [accountId, said] : group.said) {
            if (!counts(said) || said.latest->author != event.pubkey) continue;
            if (event.createdAt <= seconds() + maxAhead) {
                if (takes(event, *said.latest, group.taken[accountId])) isTaken = true;
                continue;
            }
            // The relay hands it over once, so it waits here for its time.
            const auto early = group.early.find(accountId);
            const bool isNewest = early == group.early.end() ||
                                  early->second.pubkey != event.pubkey ||
                                  isNewer(event, early->second.createdAt, early->second.id);
            if (isNewest && event.open(said.latest->key))
                group.early.insert_or_assign(accountId, event);
        }
    }
    if (isTaken) listeners_->deliver(groupId);
}

bool LocationShares::takes(const PositionEvent& event, const LocationShareNotice& notice,
                           Taken& taken) const {
    const auto expiration = event.expiration();
    if (!expiration || *expiration <= seconds() ||
        (notice.until && event.createdAt >= *notice.until) ||
        (taken.author == event.pubkey && !isNewer(event, taken.createdAt, taken.id)))
        return false;
    const auto opened = event.open(notice.key);
    if (!opened) return false;
    taken = {notice.share, event.pubkey, event.id, event.createdAt, opened->position};
    return true;
}

// Takes the events that came too early and are no longer.
void LocationShares::takeDue(Group& group) const {
    std::erase_if(group.early, [&](const auto& early) {
        const auto& [accountId, event] = early;
        if (event.createdAt > seconds() + maxAhead) return false;
        const Said& said = group.said[accountId];
        if (counts(said) && said.latest->author == event.pubkey)
            takes(event, *said.latest, group.taken[accountId]);
        return true;
    });
}

// The shares of this device

std::vector<std::string> LocationShares::ownIds(const std::string& groupId) {
    std::lock_guard lock(mutex_);
    std::vector<std::string> ids;
    for (const auto& share : own_)
        if (groupId.empty() || share.groupId == groupId) ids.push_back(share.share);
    return ids;
}

std::optional<OwnLocationShare> LocationShares::ownShare(const std::string& id) {
    std::lock_guard lock(mutex_);
    for (const auto& share : own_)
        if (share.share == id) return share;
    return std::nullopt;
}

// Keeps the shares as they are now, and none of them once the account has signed out. Called with
// the lock held.
void LocationShares::save() {
    isSaved_ = false;
    store_->save(account_.id, hasSignedOut_ ? std::vector<OwnLocationShare>() : own_);
    isSaved_ = true;
    isStopSaved_ = true;
}

// Tries again to keep what could not be kept.
void LocationShares::keep() {
    std::lock_guard lock(mutex_);
    if (isSaved_) return;
    try {
        save();
        return;
    } catch (const std::exception& error) {
        note(std::string("keeping the shares failed: ") + error.what());
    }
    if (isStopSaved_) return;
    // The older list would have a share that was stopped run again after a restart. On a full disk
    // it can still be deleted.
    try {
        store_->save(account_.id, {});
        isStopSaved_ = true;
    } catch (const std::exception&) {
    }
}

LocationShares::Turns LocationShares::turnsOf(const std::string& id) {
    std::lock_guard lock(mutex_);
    auto& turns = turns_[id];
    if (!turns.closing) turns = {std::make_shared<std::mutex>(), std::make_shared<std::mutex>()};
    return turns;
}

// Applies and keeps a change of a share. Empty when the share is gone.
std::optional<OwnLocationShare> LocationShares::change(
    const std::string& id, const std::function<void(OwnLocationShare&)>& apply) {
    std::lock_guard lock(mutex_);
    for (auto& share : own_) {
        if (share.share != id) continue;
        apply(share);
        save();
        return share;
    }
    return std::nullopt;
}

std::vector<LocationShares::Own> LocationShares::own() {
    std::lock_guard lock(mutex_);
    std::vector<Own> result;
    for (const auto& share : own_)
        if (!share.hasEnded && (!share.until || seconds() < *share.until))
            result.push_back(
                {share.groupId, share.until,
                 unanswered_.contains(share.share) ? Own::State::noAnswer : Own::State::running});
    return result;
}

// Ends a share here, which keep then writes down. Called with the lock held.
void LocationShares::endNow(OwnLocationShare& share, bool owesOff) {
    groups_[share.groupId].said[account_.id].ended.insert(share.share);
    if (owesOff) stopped_.insert(share.share);
    if (share.hasEnded) return;
    isSaved_ = false;
    // Without keys it is another device's, which no restart runs here.
    if (!share.current.secret.empty()) isStopSaved_ = false;
    share.hasEnded = true;
    share.owesOff = owesOff;
    share.replaced.push_back(std::exchange(share.current, {}));
}

// Ends every share of this device in a group. Called with the lock held.
void LocationShares::endAll(const std::string& groupId) {
    for (auto& share : own_)
        if (share.groupId == groupId) endNow(share, true);
}

// Ends a share, here also when that cannot be written down.
void LocationShares::end(const std::string& id, bool owesOff) {
    std::string groupId;
    {
        std::lock_guard lock(mutex_);
        for (auto& share : own_) {
            if (share.share != id) continue;
            groupId = share.groupId;
            endNow(share, owesOff);
        }
    }
    if (groupId.empty()) return;
    keep();
    publish(groupId);
}

void LocationShares::endBeforeAccepting(const std::string& groupId) {
    {
        std::lock_guard lock(mutex_);
        ++stops_[groupId];
        endAll(groupId);
    }
    keep();
    listeners_->deliver(groupId);
}

// Above the highest at of the account's own 4840s in the group, this device's unpublished ones too,
// also when its clock is behind.
std::int64_t LocationShares::nextAt(const std::string& groupId) {
    const auto now = now_();
    auto next = now;
    const auto add = [&](std::int64_t at) {
        if (at <= now + noticeLifetime) next = std::max(next, at + 1);
    };
    const Said& said = groups_[groupId].said[account_.id];
    if (said.latest) add(said.latest->at);
    for (const auto& share : own_)
        if (share.groupId == groupId) add(share.at);
    return next;
}

bool LocationShares::isOver(const OwnLocationShare& share) const {
    return share.until && *share.until <= seconds();
}

bool LocationShares::isRecent(std::int64_t at) const {
    const auto since = seconds() - at;
    return since >= 0 && since < minInterval;
}

bool LocationShares::isNewKeyDue(const OwnLocationShare& share, const GroupRoster& roster,
                                 Told told) const {
    if (share.epoch != roster.epoch || share.devices != roster.devices) return true;
    // A clock that was set back leaves the next event under the key, or the 4840, too far ahead
    // for a reader.
    if (share.current.lastEventAt > seconds() + maxAhead) return true;
    const auto age = now_() - share.at;
    return told >= Told::waiting && (age >= renewAfter || age < -noticeLifetime);
}

// How far the 4840 with the share's current keys has come.
LocationShares::Told LocationShares::announced(const OwnLocationShare& share) {
    const auto author = authorOf(share.current);
    return told(share.groupId, [&](const LocationShareNotice& notice) {
        return notice.share == share.share && notice.author == author;
    });
}

// Looks up how far the 4840 has come, and keeps whether it was published.
LocationShares::Told LocationShares::settle(const std::string& id) {
    const auto share = ownShare(id);
    if (!share || share->hasEnded) return Told::no;
    const auto told = announced(*share);
    const bool isAnnounced = told == Told::published;
    if (share->isAnnounced != isAnnounced)
        change(id, [&](OwnLocationShare& share) { share.isAnnounced = isAnnounced; });
    return told;
}

// Hands the share's current keys to the group.
void LocationShares::announce(const std::string& id) {
    const auto share = change(id, [&](OwnLocationShare& share) {
        if (share.hasEnded) return;
        share.at = nextAt(share.groupId);
        share.isAnnounced = false;
    });
    if (!share || share->hasEnded) return;
    const bool isPublished = tell({.type = LocationShareNotice::Type::on,
                                   .share = id,
                                   .at = share->at,
                                   .author = authorOf(share->current),
                                   .key = share->current.key,
                                   .until = share->until},
                                  share->groupId);
    if (isPublished) change(id, [](OwnLocationShare& share) { share.isAnnounced = true; });
}

// Whether nobody stopped the group's share or signed out since the count was read. Called with the
// lock held.
bool LocationShares::isWanted(const std::string& groupId, std::uint64_t stops) {
    return !isSigningOut_ && stops_[groupId] == stops;
}

bool LocationShares::isCurrent(const Position& position) const {
    return position.isSound() &&
           seconds() - position.measuredAt <= PositionEvent::maxMeasuredBefore;
}

// Whether what the relays answered then still says who is in the group. Not after a sleep, nor
// once the clock was set back.
bool LocationShares::holds(std::int64_t answeredAt) const {
    const auto since = now_() - answeredAt;
    return since >= 0 && since <= answerLifetime;
}

void LocationShares::start(const std::string& groupId, const std::optional<std::int64_t>& until,
                           const std::optional<Position>& position) {
    std::uint64_t stops = 0;
    int departures = 0;
    {
        std::lock_guard lock(mutex_);
        stops = stops_[groupId];
        departures = groups_[groupId].departures;
    }
    const auto isWanted = [&] {
        std::lock_guard lock(mutex_);
        return this->isWanted(groupId, stops);
    };
    std::lock_guard working(working_);
    keep();
    if (!isWanted() || (until && *until <= seconds())) return;
    const Error notIn(Error::Code::notReady, "this device is not in the group");
    if (isDisbanded(groupId)) {
        for (const auto& id : ownIds(groupId)) {
            end(id, false);
            tidy(id);
        }
        throw notIn;
    }
    const bool isCaughtUp = catchUp({groupId}).contains(groupId);
    const auto answeredAt = now_();
    if (!isWanted()) return;
    if (!isCaughtUp) throw Error(Error::Code::other, "no relay of the group answered");
    const auto roster = look(groupId);
    if (!roster.isThisDeviceIn) throw notIn;
    for (const auto& id : ownIds(groupId)) {
        end(id, true);
        finish(id);
    }
    OwnLocationShare share;
    share.groupId = groupId;
    share.share = guest_crypto::hex(guest_crypto::randomBytes(16));
    share.until = until;
    share.current = makeKeys();
    share.epoch = roster.epoch;
    share.devices = roster.devices;
    {
        std::lock_guard lock(mutex_);
        if (!this->isWanted(groupId, stops)) return;
        if (groups_[groupId].departures != departures) throw notIn;
        // From here on a stop finds it and ends it.
        own_.push_back(share);
        try {
            save();
        } catch (...) {
            own_.pop_back();
            throw;
        }
    }
    try {
        announce(share.share);
    } catch (...) {
        // The 4840 may have gone out all the same.
        end(share.share, true);
        if (isWanted()) throw;
    }
    if (position) sendFirst(share.share, *position, answeredAt);
}

// Sends a new share's position right after its 4840, while the relays' answer from before that
// still holds. One that cannot go is left to the next send, which asks the relays itself.
void LocationShares::sendFirst(const std::string& id, const Position& position,
                               std::int64_t answeredAt) {
    try {
        const auto share = ownShare(id);
        if (!share || !share->isAnnounced || !isCurrent(position)) return;
        const auto roster = look(share->groupId);
        if (holds(answeredAt) && goesOn(id) && !isNewKeyDue(*share, roster, Told::published))
            put(id, position, answeredAt);
    } catch (const std::exception& error) {
        note(std::string("sending the first position failed: ") + error.what());
    }
    tidy(id);
}

std::map<std::string, LocationShares::Outcome> LocationShares::send(const Position& position) {
    std::map<std::string, Outcome> outcomes;
    std::vector<std::string> looked;
    {
        std::lock_guard working(working_);
        sendAll(position, outcomes, looked);
    }
    // Only now, so that a relay which is silent to one of these holds up no position and no start.
    for (const auto& id : looked) tidy(id);
    return outcomes;
}

// Sends the position and gives the shares that may owe something else since.
void LocationShares::sendAll(const Position& position, std::map<std::string, Outcome>& outcomes,
                             std::vector<std::string>& looked) {
    keep();
    if (!isCurrent(position)) return;
    std::vector<std::pair<std::string, std::string>> due;
    std::vector<std::string> groupIds;
    for (const auto& id : ownIds()) {
        const auto share = ownShare(id);
        if (!share || share->hasEnded) continue;
        if (isOver(*share)) {
            end(id, false);
            looked.push_back(id);
            outcomes[share->groupId] = Outcome::ended;
        } else if (const auto waiting = waitingOutcome(*share)) {
            outcomes[share->groupId] = *waiting;
        } else if (isDisbanded(share->groupId)) {
            end(id, false);
            looked.push_back(id);
            outcomes[share->groupId] = Outcome::ended;
        } else {
            due.emplace_back(id, share->groupId);
            groupIds.push_back(share->groupId);
        }
    }
    if (due.empty()) return;
    const auto caughtUp = catchUp(groupIds);
    const auto answeredAt = now_();
    {
        std::lock_guard lock(mutex_);
        lookedAt_ = answeredAt / 1000;
    }
    const bool isStillCurrent = isCurrent(position);
    for (const auto& [id, groupId] : due) {
        const bool isAnswered = caughtUp.contains(groupId);
        const auto share = ownShare(id);
        if (isAnswered) looked.push_back(id);
        if (isAnswered && !isStillCurrent) continue;
        const auto outcome = !share || share->hasEnded ? Outcome::ended
                             : isAnswered              ? sendTo(id, position, answeredAt)
                                                       : Outcome::noAnswer;
        noteAnswer(id, groupId, isAnswered && outcome != Outcome::noAnswer);
        outcomes[groupId] = outcome;
    }
}

// Sends what a share owes besides its positions, by what is known of it now.
void LocationShares::tidy(const std::string& id) {
    const auto share = ownShare(id);
    if (!share) return;
    if (share->hasEnded)
        finish(id);
    else if (share->isAnnounced)
        closeReplaced(id);
}

void LocationShares::noteAnswer(const std::string& id, const std::string& groupId,
                                bool isAnswered) {
    bool isChanged = false;
    {
        std::lock_guard lock(mutex_);
        isChanged = isAnswered ? unanswered_.erase(id) > 0 : unanswered_.insert(id).second;
    }
    if (isChanged) listeners_->deliver(groupId);
}

// The groups whose roster is as their relays have it. Someone who was taken out still has the key
// of a group that is not among them, so nothing goes there.
std::set<std::string> LocationShares::catchUp(const std::vector<std::string>& groupIds) {
    try {
        return service_->catchUp(groupIds, account_);
    } catch (const std::exception& error) {
        note(std::string("catching up failed: ") + error.what());
        return {};
    }
}

// Whether the group has the share's current keys, or will without another 4840.
bool LocationShares::isOnItsWay(const OwnLocationShare& share) {
    try {
        return share.isAnnounced || announced(share) >= Told::waiting;
    } catch (const std::exception& error) {
        note(std::string("reading a group failed: ") + error.what());
        return false;
    }
}

// What becomes of a share's next position when it has to wait, by what is known of its group.
std::optional<LocationShares::Outcome> LocationShares::waitingOutcome(
    const OwnLocationShare& share) {
    const bool isOnItsWay = this->isOnItsWay(share);
    std::lock_guard lock(mutex_);
    // Every share goes out after the same look at the relays, so none asks for another within the
    // minute, apart from the first position under a key.
    const bool hasLooked = isRecent(lookedAt_);
    if (unanswered_.contains(share.share))
        return hasLooked ? std::optional(Outcome::noAnswer) : std::nullopt;
    const auto last = share.current.lastSentAt;
    if (!isOnItsWay || !(isRecent(last) || (last > 0 && hasLooked))) return std::nullopt;
    const Group& group = groups_[share.groupId];
    const bool isKeyDue = group.isRead && isNewKeyDue(share, group.roster, Told::published);
    return isKeyDue ? std::nullopt : std::optional(Outcome::tooSoon);
}

LocationShares::Outcome LocationShares::sendTo(const std::string& id, const Position& position,
                                               std::int64_t answeredAt) {
    const auto share = ownShare(id);
    if (!share) return Outcome::ended;
    try {
        const auto roster = look(share->groupId);
        if (!goesOn(id)) return Outcome::ended;
        auto told = settle(id);
        if (isNewKeyDue(*share, roster, told)) {
            change(id, [&](OwnLocationShare& share) {
                if (share.hasEnded) return;
                share.replaced.push_back(std::exchange(share.current, makeKeys()));
                share.epoch = roster.epoch;
                share.devices = roster.devices;
                share.isAnnounced = false;
            });
            told = Told::no;
        }
        // Before the 4840, so that whoever reads the new key finds a position under it.
        const auto outcome = put(id, position, answeredAt);
        if (outcome == Outcome::ended || outcome == Outcome::noAnswer) return outcome;
        if (told < Told::waiting) announce(id);
        return outcome;
    } catch (const std::exception& error) {
        note(std::string("sending a position failed: ") + error.what());
        return Outcome::failed;
    }
}

// Sends the position under the share's current keys.
LocationShares::Outcome LocationShares::put(const std::string& id, const Position& position,
                                            std::int64_t answeredAt) {
    auto share = ownShare(id);
    if (share && !share->hasEnded && isRecent(share->current.lastSentAt)) return Outcome::tooSoon;
    share = change(id, [this](OwnLocationShare& share) {
        if (share.hasEnded) return;
        share.current.lastEventAt = std::max(seconds(), share.current.lastEventAt + 1);
    });
    if (!share || share->hasEnded || (share->until && *share->until <= share->current.lastEventAt))
        return Outcome::ended;
    const auto author = GuestKey::fromSecretHex(share->current.secret);
    const auto event = author ? PositionEvent::make(position, *author, share->current.key,
                                                    share->current.lastEventAt)
                              : std::nullopt;
    if (!event) throw Error(Error::Code::other, "the position could not be encrypted");
    if (!holds(answeredAt)) return Outcome::noAnswer;
    transport_->send(*event, PositionTransport::Reach::one);
    change(id, [this](OwnLocationShare& share) { share.current.lastSentAt = seconds(); });
    return Outcome::sent;
}

// Ends a share that is over by what the group said at the last look. False for one that has ended.
bool LocationShares::goesOn(const std::string& id) {
    const auto share = ownShare(id);
    if (!share || share->hasEnded) return false;
    bool isIn = false;
    bool isStopped = false;
    std::optional<LocationShareNotice> latest;
    {
        std::lock_guard lock(mutex_);
        const Group& group = groups_[share->groupId];
        const auto said = group.said.find(account_.id);
        isIn = !group.isRead || group.roster.isThisDeviceIn;
        if (said != group.said.end()) {
            isStopped = said->second.ended.contains(id);
            latest = said->second.latest;
        }
    }
    bool isReplaced = false;
    bool isStopping = false;
    if (isIn && !isStopped) {
        // One that was refused or left out holds no place against a share started since.
        std::optional<std::pair<std::int64_t, std::string>> newest;
        for (const auto& [notice, told] : ownNotices(share->groupId)) {
            if (notice.share != id) continue;
            if (notice.type == LocationShareNotice::Type::off)
                // Of a stop that this device could not keep before a restart.
                isStopping = true;
            else if (told >= Told::waiting)
                newest = std::max(newest, std::optional(std::pair(notice.at, notice.author)));
        }
        isReplaced = latest && latest->share != id &&
                     std::pair(latest->at, latest->author) >
                         newest.value_or(std::pair(share->at, authorOf(share->current)));
    }
    if (isIn && !isStopped && !isStopping && !isReplaced) return true;
    // A device that is out of the group owes it the 4841 until it is in it again: a new invitation
    // would show the person as sharing, with no device that does.
    end(id, !isReplaced);
    return false;
}

// Sends what an ended share still owes. True once nothing is left and its keys are gone. Never
// waits for a start or a send.
bool LocationShares::finish(const std::string& id) {
    const auto share = ownShare(id);
    if (!share) return true;
    if (!share->hasEnded) return false;
    // Neither waits for the other: the group's relays can be silent while the position's answer.
    auto closing = std::make_shared<std::promise<void>>();
    const auto isClosed = closing->get_future();
    spawn([this, id, closing = std::move(closing)] {
        closeReplaced(id);
        closing->set_value();
    });
    tellEnd(id);
    isClosed.wait();

    std::lock_guard lock(mutex_);
    const auto left = std::find_if(own_.begin(), own_.end(),
                                   [&](const OwnLocationShare& each) { return each.share == id; });
    if (left == own_.end()) return true;
    if (left->owesOff || !left->replaced.empty()) return false;
    own_.erase(left);
    stopped_.erase(id);
    turns_.erase(id);
    unanswered_.erase(id);
    try {
        save();
    } catch (const std::exception& error) {
        note(std::string("deleting the keys of a share failed: ") + error.what());
    }
    return true;
}

// Finishes shares side by side, and gives those that are not through, or not within a limit.
std::set<std::string> LocationShares::finishAll(const std::vector<std::string>& ids,
                                                std::optional<std::chrono::milliseconds> limit) {
    const auto from = std::chrono::steady_clock::now();
    std::map<std::string, std::future<bool>> all;
    for (const auto& id : ids) {
        auto finished = std::make_shared<std::promise<bool>>();
        all.emplace(id, finished->get_future());
        spawn([this, id, finished = std::move(finished)] { finished->set_value(finish(id)); });
    }
    std::set<std::string> left;
    for (auto& [id, isFinished] : all) {
        try {
            const bool isLate =
                limit && isFinished.wait_until(from + *limit) != std::future_status::ready;
            if (isLate || !isFinished.get()) left.insert(id);
        } catch (const std::future_error&) {
            // No thread ran it.
            left.insert(id);
        }
    }
    return left;
}

// Whether a share was stopped since the app started. What that owes then goes out whatever the
// clock says, which may have been moved ahead.
bool LocationShares::isStopped(const std::string& id) {
    std::lock_guard lock(mutex_);
    return stopped_.contains(id);
}

void LocationShares::tellEnd(const std::string& id) {
    const auto turns = turnsOf(id);
    std::lock_guard telling(*turns.telling);
    const auto share = ownShare(id);
    if (!share || !share->owesOff) return;
    try {
        if (isEndTold(*share)) change(id, [](OwnLocationShare& share) { share.owesOff = false; });
    } catch (const std::exception& error) {
        note(std::string("telling the group that a share ended failed: ") + error.what());
    }
}

// Tells the group that a share has ended. True once the 4841 is published or changes nothing.
bool LocationShares::isEndTold(const OwnLocationShare& share) {
    if (!isStopped(share.share) && (isOver(share) || now_() - share.at >= noticeLifetime))
        return true;
    const auto roster = service_->roster(share.groupId, account_);
    if (roster.isDisbanded) return true;
    const auto off = LocationShareNotice::off(share.share);
    const auto told =
        this->told(share.groupId, [&](const LocationShareNotice& notice) { return notice == off; });
    if (told >= Told::waiting) return told == Told::published;
    return roster.isThisDeviceIn && tell(off, share.groupId);
}

// Takes away the position under each earlier key of the share, and then deletes the key.
void LocationShares::closeReplaced(const std::string& id) {
    const auto turns = turnsOf(id);
    std::lock_guard closing(*turns.closing);
    const auto share = ownShare(id);
    // The key may have changed again since, and the group has the last one until the next 4840.
    if (!share || (!share->hasEnded && !share->isAnnounced)) return;
    // Side by side, since a silent relay keeps each waiting.
    std::vector<std::future<void>> all;
    for (const auto& keys : share->replaced) {
        auto closed = std::make_shared<std::promise<void>>();
        all.push_back(closed->get_future());
        spawn([this, id, keys, closed = std::move(closed)] {
            if (isPositionGone(id, keys)) forget(id, keys);
            closed->set_value();
        });
    }
    for (const auto& isClosed : all) isClosed.wait();
}

// Takes away the position under a key. False when a relay may still have it.
bool LocationShares::isPositionGone(const std::string& id, const OwnLocationShare::Keys& keys) {
    const auto author = GuestKey::fromSecretHex(keys.secret);
    if (keys.lastEventAt <= 0 || !author) return true;
    const auto now = seconds();
    const auto next = keys.lastEventAt + 1;
    std::vector<std::int64_t> dates{std::max(now, next)};
    if (now >= keys.lastEventAt + PositionEvent::lifetime) {
        // By this clock the relays have dropped the position.
        if (!isStopped(id)) return true;
        // With a clock that was moved ahead they take the first of these, otherwise the second.
        dates = {next, now};
    }
    for (const auto date : dates) {
        const auto event = PositionEvent::make(std::nullopt, *author, keys.key, date);
        if (!event) return true;
        try {
            // A relay that missed it would go on handing out the position.
            transport_->send(*event, PositionTransport::Reach::all);
            return true;
        } catch (const std::exception& error) {
            note(std::string("taking a position away failed: ") + error.what());
        }
    }
    return false;
}

// Deletes an earlier key of a share.
void LocationShares::forget(const std::string& id, const OwnLocationShare::Keys& keys) {
    try {
        change(id, [&](OwnLocationShare& share) {
            std::erase_if(share.replaced, [&](const OwnLocationShare::Keys& each) {
                return each.secret == keys.secret;
            });
        });
    } catch (const std::exception& error) {
        note(std::string("deleting a key failed: ") + error.what());
    }
}

LocationShares::Stopped LocationShares::stop(const std::string& groupId) {
    {
        std::lock_guard lock(mutex_);
        ++stops_[groupId];
    }
    const auto ids = ownIds(groupId);
    for (const auto& id : ids) end(id, true);
    // Beside the look, which takes longer the more the group has said.
    auto finished = std::make_shared<std::promise<bool>>();
    auto isFinished = finished->get_future();
    spawn([this, ids, finished = std::move(finished)] {
        finished->set_value(finishAll(ids).empty());
    });
    std::exception_ptr failure;
    try {
        look(groupId);
    } catch (const std::exception& error) {
        // What was read last stands.
        failure = std::current_exception();
        note(std::string("reading a group failed: ") + error.what());
    }
    const auto elsewhere = shareElsewhere(groupId);
    if (elsewhere) end(*elsewhere, true);
    if (failure && ids.empty() && !elsewhere) std::rethrow_exception(failure);
    bool isTold = !elsewhere || finishAll({*elsewhere}).empty();
    try {
        isTold = isFinished.get() && isTold;
    } catch (const std::future_error&) {
        // No thread ran it.
        isTold = false;
    }
    keep();
    std::lock_guard lock(mutex_);
    if (!isStopSaved_ || (!isTold && !isSaved_)) return Stopped::notKept;
    return isTold ? Stopped::told : Stopped::waiting;
}

// The account's share that another device runs, kept here without its keys until its 4841 is
// published. The clock has no say in it: one that was moved ahead would call the share over.
std::optional<std::string> LocationShares::shareElsewhere(const std::string& groupId) {
    std::lock_guard lock(mutex_);
    const Said& said = groups_[groupId].said[account_.id];
    const auto isLatest = [&](const auto& share) { return share.share == said.latest->share; };
    if (!said.latest || said.ended.contains(said.latest->share) ||
        std::any_of(own_.begin(), own_.end(), isLatest))
        return std::nullopt;
    OwnLocationShare share;
    share.groupId = groupId;
    share.share = said.latest->share;
    share.until = said.latest->until;
    share.at = said.latest->at;
    own_.push_back(share);
    return share.share;
}

std::vector<std::string> LocationShares::stopAll(std::chrono::milliseconds limit) {
    {
        std::lock_guard lock(mutex_);
        isSigningOut_ = true;
    }
    const auto ids = ownIds();
    std::map<std::string, std::string> groupOf;
    for (const auto& id : ids) {
        if (const auto share = ownShare(id)) groupOf[id] = share->groupId;
        end(id, true);
    }
    std::set<std::string> groups;
    for (const auto& id : finishAll(ids, limit)) groups.insert(groupOf[id]);
    // What is still under way has its keys in memory alone from here on.
    std::lock_guard lock(mutex_);
    hasSignedOut_ = true;
    save();
    return {groups.begin(), groups.end()};
}

void LocationShares::resume() {
    keep();
    std::set<std::string> groupIds;
    {
        std::lock_guard lock(mutex_);
        for (const auto& share : own_) groupIds.insert(share.groupId);
        for (const auto& [groupId, group] : groups_)
            if (group.failures > 0) groupIds.insert(groupId);
    }
    for (const auto& groupId : groupIds) react(groupId);
}

// Goes on with a share by what the group said at the last look.
void LocationShares::check(const std::string& id) {
    const auto share = ownShare(id);
    if (!share) return;
    if (share->hasEnded || isOver(*share)) {
        end(id, false);
    } else {
        std::lock_guard working(working_);
        try {
            if (goesOn(id)) settle(id);
        } catch (const std::exception& error) {
            note(std::string("checking a share failed: ") + error.what());
            return;
        }
    }
    tidy(id);
}

void LocationShares::note(const std::string& line) {
    std::lock_guard lock(logMutex_);
    if (log_) log_("location shares: " + line);
}

}  // namespace kannu
