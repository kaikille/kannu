#include "kannu/guest_room_call.h"

#include <algorithm>
#include <cmath>
#include <tuple>

#include "chimes.h"
#include "kannu/call_signal.h"
#include "kannu/listeners.h"
#include "kannu/models.h"
#include "one_room.h"
#include "pause_watch.h"
#include "tasks.h"

namespace kannu {

namespace {

std::int64_t systemNow() {
    return std::chrono::duration_cast<std::chrono::milliseconds>(
               std::chrono::system_clock::now().time_since_epoch())
        .count();
}

std::string shortKey(const std::string& key) {
    return key.substr(0, 8);
}

const char* stateName(CallLinkState state) {
    switch (state) {
    case CallLinkState::connecting:
        return "connecting";
    case CallLinkState::connected:
        return "connected";
    case CallLinkState::failed:
        break;
    }
    return "failed";
}

const char* signalName(GuestSignal::Type type) {
    switch (type) {
    case GuestSignal::Type::join:
        return "join";
    case GuestSignal::Type::leave:
        return "leave";
    case GuestSignal::Type::offer:
        return "offer";
    case GuestSignal::Type::answer:
        return "answer";
    case GuestSignal::Type::remove:
        return "remove";
    case GuestSignal::Type::mute:
        return "mute";
    case GuestSignal::Type::end:
        break;
    }
    return "end";
}

bool inOrder(const GuestRoomCall::Participant& left, const GuestRoomCall::Participant& right) {
    static const std::string none;
    const std::string& leftName = left.name ? *left.name : none;
    const std::string& rightName = right.name ? *right.name : none;
    return std::tie(leftName, left.id) < std::tie(rightName, right.id);
}

}  // namespace

GuestRoomCall::GuestRoomCall(std::shared_ptr<CallEngine> engine,
                             GuestRoomTransportFactory makeTransport, Timing timing, Clock now,
                             MakeId makeId, MakeKey makeKey, Uptime uptime)
    : engine_(std::move(engine)),
      makeTransport_(std::move(makeTransport)),
      timing_(timing),
      now_(now ? std::move(now) : Clock(systemNow)),
      makeId_(makeId ? std::move(makeId) : MakeId(CallSignal::randomId)),
      makeKey_(makeKey ? std::move(makeKey) : MakeKey(GuestKey::make)),
      listeners_(std::make_shared<Listeners<State>>()),
      ownRoom_(std::make_shared<OneRoom>()),
      chimes_(std::make_unique<Chimes<std::string>>(timing.chimesApart)),
      pauses_(std::make_unique<PauseWatch>(timing.maxEventAge, std::move(uptime))),
      tasks_(std::make_unique<Tasks>()) {
    engineUpdates_ = engine_->updates([this](const CallLinkUpdate& update) { apply(update); });
    setChoices(std::make_shared<CallChoices>());
}

GuestRoomCall::~GuestRoomCall() {
    choiceChanges_.reset();
    engineUpdates_.reset();
    try {
        leave();
    } catch (...) {
    }
    tasks_->stop();
}

void GuestRoomCall::setLog(std::function<void(const std::string&)> log) {
    std::lock_guard lock(logMutex_);
    log_ = std::move(log);
}

void GuestRoomCall::setOnEnding(std::function<void(const GuestRoom&, Ending)> onEnding) {
    std::lock_guard lock(endingMutex_);
    onEnding_ = std::move(onEnding);
}

void GuestRoomCall::setChoices(std::shared_ptr<CallChoices> choices) {
    choiceChanges_ = choices->changes([this](const CallChoices::State&) { follow(); });
    {
        std::lock_guard lock(mutex_);
        choices_ = std::move(choices);
    }
    follow();
}

std::shared_ptr<CallChoices> GuestRoomCall::choices() {
    std::lock_guard lock(mutex_);
    return choices_;
}

void GuestRoomCall::follow() {
    std::lock_guard lock(mutex_);
    const auto chosen = choices_->state();
    const auto before = std::exchange(followed_, chosen);
    engine_->setTalking(chosen.isKeyOpen(), chosen.releaseDelay);
    engine_->setSending(chosen.sending());
    engine_->setNoiseSuppression(chosen.suppressesNoise);
    if (const auto sound = chosen.keySound(before)) engine_->play(*sound);
    if (chosen.isMicrophoneClosed() != before.isMicrophoneClosed())
        tasks_->spawn([this] { syncMicrophone(); });
    if (chosen.isSilenced() != before.isSilenced())
        for (const auto& [peer, link] : links_)
            tasks_->spawn([this, peer = peer] { syncPlaying(peer); });
    publish();
}

void GuestRoomCall::syncMicrophone() {
    std::lock_guard syncing(mutingMutex_);
    engine_->setMuted(choices()->state().isMicrophoneClosed());
}

MicrophoneLevel GuestRoomCall::microphone() {
    return engine_->microphone();
}

GuestRoomCall::State GuestRoomCall::state() {
    std::lock_guard lock(mutex_);
    return state_;
}

std::unique_ptr<Subscription> GuestRoomCall::changes(
    std::function<void(const State&)> onChange) {
    return listeners_->add(std::move(onChange));
}

void GuestRoomCall::join(const GuestRoom& room, Role role, const std::string& name,
                         std::shared_ptr<RoomTurn> turn, bool isMaker) {
    const bool isOwnTurn = !turn;
    {
        std::lock_guard lock(mutex_);
        if ((isOwnTurn && state_.room && state_.room->id == room.id) ||
            (role == Role::host && !room.isHosted()))
            return;
        if (isOwnTurn) turn = ownRoom_->ask();
        asked_ = turn;
        state_.isJoining = true;
        publish();
    }
    struct Joined {
        GuestRoomCall* call;
        const std::shared_ptr<RoomTurn>& turn;
        ~Joined() {
            std::lock_guard lock(call->mutex_);
            if (call->asked_ != turn) return;
            call->state_.isJoining = false;
            call->publish();
        }
    } joined{this, turn};

    if (isOwnTurn) leaveRoom(nullptr, {});
    if (!turn->takeMicrophone()) return;
    {
        std::lock_guard lock(mutex_);
        state_.ending.reset();
        publish();
    }
    try {
        engine_->start();
        // Before any link, so that a muted person's microphone is not opened.
        syncMicrophone();
    } catch (const std::exception& error) {
        note(std::string("join failed before sending: ") + error.what());
        turn->giveBackMicrophone();
        if (!turn->stands()) return;
        turn->withdraw();
        throw;
    }
    const GuestKey key = makeKey_();
    std::optional<GuestHostProof> proof;
    if (role == Role::host) proof = room.hostProof(key.publicKey());
    auto transport = makeTransport_();
    std::uint64_t stay = 0;
    {
        std::lock_guard lock(mutex_);
        if (turn->stands()) {
            ownKeys_.insert(key.publicKey());
            name_ = GuestSignal::cutName(name);
            key_ = key;
            proof_ = proof;
            transport_ = transport;
            stay = ++stays_;
            stay_ = stay;
            turn_ = turn;
            isMaker_ = isMaker;
            state_.room = room;
            state_.role = role;
            state_.deviceKey = key.publicKey();
            chimes_->start(now_() / 1000, {});
            publish();
            pauses_->start();
            watchForPauses();
        }
    }
    if (stay == 0) {
        stopEngine(*turn);
        return;
    }
    transport->open(room.id, [this, stay](const GuestRoomEvent& event) { receive(event, stay); });
    try {
        send(GuestSignal::join(GuestSignal::cutName(name)), stay);
    } catch (...) {
        std::optional<Departure> departure;
        bool isWanted = false;
        {
            std::lock_guard lock(mutex_);
            isWanted = turn->stands();
            if (stay_ == stay) departure = depart(std::nullopt, std::nullopt);
        }
        if (departure) finish(std::move(*departure));
        if (isWanted) throw;
        return;
    }
    std::lock_guard lock(mutex_);
    if (stay_ != stay) return;
    hasJoined_ = true;
    waitForHosts();
    // Nobody else knew of the room.
    if (isMaker_) aloneFrom_ = std::chrono::milliseconds(0);
}

bool GuestRoomCall::leave() {
    {
        std::lock_guard lock(mutex_);
        if (asked_) asked_->withdraw();
    }
    return leaveRoom(nullptr, {});
}

void GuestRoomCall::end() { endRoom(nullptr, {}); }

bool GuestRoomCall::leave(const RoomTurn& turn, const std::function<void()>& whenEnds) {
    return leaveRoom(&turn, whenEnds);
}

void GuestRoomCall::end(const RoomTurn& turn, const std::function<void()>& whenEnds) {
    endRoom(&turn, whenEnds);
}

void GuestRoomCall::leaveOnly(const RoomTurn& turn) { leaveRoom(&turn, {}, false); }

bool GuestRoomCall::leaveRoom(const RoomTurn* turn, const std::function<void()>& whenEnds,
                              bool mayEnd) {
    std::optional<Departure> departure;
    bool ends = false;
    {
        std::lock_guard lock(mutex_);
        if (!state_.room || (turn && turn != turn_.get())) return false;
        // As it stands now: another host may have come or gone since the person chose to leave, or
        // the computer may have slept.
        look();
        ends = mayEnd && state_.leavingEndsRoom && endsByLeaving();
        departure = depart(ends ? GuestSignal::end() : GuestSignal::leave(), std::nullopt);
    }
    if (departure) finish(std::move(*departure), ends ? whenEnds : std::function<void()>());
    return ends;
}

void GuestRoomCall::endRoom(const RoomTurn* turn, const std::function<void()>& whenEnds) {
    std::optional<Departure> departure;
    bool ends = false;
    {
        std::lock_guard lock(mutex_);
        if (state_.role != Role::host || (turn && turn != turn_.get())) return;
        // Nobody was told of a room whose maker's join no relay took yet.
        ends = !isMaker_ || hasJoined_;
        departure = depart(ends ? GuestSignal::end() : GuestSignal::leave(), std::nullopt);
    }
    if (departure) finish(std::move(*departure), ends ? whenEnds : std::function<void()>());
}

void GuestRoomCall::setVolume(const std::string& device, int percent) {
    percent = std::clamp(percent, 0, CallChoices::maxVolume);
    std::lock_guard lock(mutex_);
    if (!links_.contains(device) || percent == volume(device)) return;
    if (percent == CallChoices::normalVolume)
        volumes_.erase(device);
    else
        volumes_[device] = percent;
    tasks_->spawn([this, device] { syncVolume(device); });
    publish();
}

int GuestRoomCall::volume(const std::string& device) const {
    const auto found = volumes_.find(device);
    return found == volumes_.end() ? CallChoices::normalVolume : found->second;
}

void GuestRoomCall::remove(const std::string& device) {
    std::uint64_t stay = 0;
    {
        std::lock_guard lock(mutex_);
        if (state_.role != Role::host || !key_ || device == key_->publicKey() ||
            hosts_.contains(device))
            return;
        drop(device);
        stay = stay_;
    }
    send(GuestSignal::remove(device), stay);
}

std::function<void()> GuestRoomCall::silencing(bool isSilenced, const std::string& device) {
    std::lock_guard lock(mutex_);
    if (state_.role != Role::host || !key_ || device == key_->publicKey() ||
        hosts_.contains(device))
        return [] {};
    std::int64_t at = now_();
    // A decision replaces the one before it on every device, whatever this clock says.
    if (auto found = decisions_.find(device); found != decisions_.end())
        at = std::max(at, found->second.at + 1);
    const auto mute = GuestSignal::mute(device, isSilenced, std::min(at, GuestSignal::maxAt));
    // Nothing comes after the last moment, so there silenced stands.
    if (!takes(mute)) return [] {};
    silence(device);
    return [this, mute, stay = stay_] { send(mute, stay); };
}

// Events from the room

void GuestRoomCall::receive(const GuestRoomEvent& event, std::uint64_t stay) {
    const std::string& sender = event.pubkey;
    std::optional<GuestRoom> room;
    bool isKnownHost = false;
    {
        std::lock_guard lock(mutex_);
        // The transport of an earlier stay may still deliver.
        if (stay != stay_ || !state_.room) return;
        const std::vector<std::vector<std::string>> tags = {{"h", state_.room->id}};
        // A relay hands a device its own events back.
        if (event.tags != tags || ownKeys_.contains(sender) ||
            (state_.role != Role::host && removed_.contains(sender)))
            return;
        room = state_.room;
        isKnownHost = hosts_.contains(sender);
    }
    auto opened = GuestSignal::open(event, *room);
    if (!opened) {
        note("dropped an event of " + shortKey(sender) + " that does not open");
        return;
    }
    const bool proves = !isKnownHost && opened->host && room->isHost(*opened->host, sender);
    std::optional<Departure> departure;
    {
        std::lock_guard lock(mutex_);
        // The device may have left, or put the sender out, while the event was read.
        if (stay != stay_) return;
        if (proves) {
            hosts_.insert(sender);
            // Taken before this device knew that no decision stands against the sender.
            if (decisions_.erase(sender) != 0) silence(sender);
        }
        if (removed_.contains(sender) && (state_.role != Role::host || hosts_.contains(sender)))
            return;
        departure = take(opened->signal, sender, event.createdAt);
    }
    // The transport waits for this handler to return before it closes.
    if (departure)
        tasks_->spawn([this, departure = std::move(*departure)]() mutable {
            finish(std::move(departure));
        });
}

std::optional<GuestRoomCall::Departure> GuestRoomCall::take(const GuestSignal& signal,
                                                            const std::string& sender,
                                                            std::int64_t createdAt) {
    const std::string me = key_->publicKey();
    const bool isHost = hosts_.contains(sender);
    const double age = static_cast<double>(now_()) / 1000 - static_cast<double>(createdAt);
    note(std::string("got ") + signalName(signal.type) + " from " + shortKey(sender) + ", " +
         std::to_string(static_cast<long long>(age)) + " s old, host: " +
         (isHost ? "yes" : "no"));

    if (signal.type == GuestSignal::Type::leave) {
        gone_.insert(sender);
        hostsHere_.erase(sender);
        names_.erase(sender);
        part(sender);
        publish();
        return std::nullopt;
    }
    const bool opensLink = signal.type == GuestSignal::Type::join ||
                           signal.type == GuestSignal::Type::offer ||
                           signal.type == GuestSignal::Type::answer;
    const auto maxAge = state_.role == Role::host && opensLink
                            ? timing_.maxEventAge * GuestRoomEvent::hostAgeFactor
                            : timing_.maxEventAge;
    if (std::abs(age) > static_cast<double>(maxAge.count())) {
        note("dropped, too old");
        return std::nullopt;
    }
    // A device makes a new key for each stay, so a guest that goes on after its leave, or after it
    // was put out, hides from the hosts, who no longer list it.
    if (state_.role == Role::host && !isHost &&
        (gone_.contains(sender) || removed_.contains(sender))) {
        if (!removed_.contains(sender)) drop(sender);
        tell(sender);
        return std::nullopt;
    }
    if (!gone_.contains(sender)) {
        if (isHost && hostsHere_.insert(sender).second) publish();
        if (state_.role == Role::host && told_.insert(sender).second) tellDecisions();
    }
    switch (signal.type) {
    case GuestSignal::Type::end:
        if (!isHost) return std::nullopt;
        return depart(std::nullopt, Ending::ended);
    case GuestSignal::Type::remove:
        if (!isHost || namesAHost(signal.device)) return std::nullopt;
        if (signal.device == me) return depart(std::nullopt, Ending::removed);
        drop(signal.device);
        break;
    case GuestSignal::Type::mute:
        if (!isHost || namesAHost(signal.device)) return std::nullopt;
        if (!takes(signal)) {
            note("dropped, an older decision");
            return std::nullopt;
        }
        if (signal.device == me) {
            state_.isSilenced = signal.on;
            publish();
        } else {
            silence(signal.device);
        }
        break;
    case GuestSignal::Type::join:
        if (gone_.contains(sender)) return std::nullopt;
        learn(signal.name, sender);
        chimes_->joined(sender, createdAt);
        // A device says its join again when it was paused and lost a link. It may have missed
        // decisions meanwhile, also when the room is full and the dead link stays.
        if (auto held = links_.find(sender);
            held != links_.end() && !held->second.isAlive() && mayOpen(sender)) {
            if (state_.role == Role::host && !std::exchange(held->second.wasToldAgain, true))
                tellDecisions();
            if (hasRoom(sender)) {
                closeLink(sender);
                publish();
            }
        }
        break;
    case GuestSignal::Type::offer:
        if (gone_.contains(sender)) return std::nullopt;
        learn(signal.name, sender);
        if (signal.to == me) receiveOffer(signal.sdp, signal.link, sender, me);
        break;
    case GuestSignal::Type::answer:
        if (gone_.contains(sender)) return std::nullopt;
        learn(signal.name, sender);
        if (signal.to == me) receiveAnswer(signal.sdp, signal.link, sender);
        break;
    case GuestSignal::Type::leave:
        return std::nullopt;
    }
    // Any fresh event shows its sender is in the room, also when its join never arrived.
    if (!links_.contains(sender) && !gone_.contains(sender)) startOffer(sender);
    return std::nullopt;
}

// Whether this device is a host that can know that no other host is in the room.
bool GuestRoomCall::endsByLeaving() const {
    return state_.role == Role::host && aloneFrom_ && hostsHere_.empty() &&
           pauses_->lastLook() >= *aloneFrom_;
}

// Whether a remove or a mute names a host, which no device acts on.
bool GuestRoomCall::namesAHost(const std::string& device) const {
    return hosts_.contains(device) ||
           (key_ && device == key_->publicKey() && state_.role == Role::host);
}

// Whether a new link to the device, in place of the one it may have, finds a place.
bool GuestRoomCall::hasRoom(const std::string& peer) const {
    const auto open = std::count_if(links_.begin(), links_.end(), [&](const auto& entry) {
        return entry.first != peer && entry.second.state != CallLinkState::failed;
    });
    return static_cast<std::size_t>(open) < maxLinks;
}

bool GuestRoomCall::isSilenced(const std::string& device) const {
    auto found = decisions_.find(device);
    return found != decisions_.end() && found->second.on;
}

// Keeps a mute that is newer than the decision held for its device. Of two at the same moment,
// silenced stands.
bool GuestRoomCall::takes(const GuestSignal& mute) {
    if (auto found = decisions_.find(mute.device); found != decisions_.end()) {
        const Decision& held = found->second;
        if (mute.at < held.at || (mute.at == held.at && held.on && !mute.on)) return false;
    }
    decisions_[mute.device] = {mute.on, mute.at};
    return true;
}

void GuestRoomCall::drop(const std::string& device) {
    removed_.insert(device);
    names_.erase(device);
    decisions_.erase(device);
    part(device);
    publish();
}

void GuestRoomCall::silence(const std::string& device) {
    if (links_.contains(device)) tasks_->spawn([this, device] { syncPlaying(device); });
    publish();
}

// Takes the name a join, an offer or an answer carried. One that shows nothing counts as none.
void GuestRoomCall::learn(const std::string& name, const std::string& device) {
    std::string shown = GuestSignal::shownName(name);
    if (shown.empty() || (!links_.contains(device) && !hasRoom(device))) return;
    names_[device] = std::move(shown);
    publish();
}

void GuestRoomCall::tellDecisions() {
    for (const auto& [device, decision] : decisions_) tell(device);
}

// Says to the room what stands about a device: that it was put out, or the newest decision. One
// thread does it for all of them, however fast guests send. A device that goes on after it was put
// out is answered once in a while alone: a remove for each event would let it use up what the
// relays take from this host.
void GuestRoomCall::tell(const std::string& device) {
    toTell_.insert(device);
    if (isTelling_ || answerWait(device).count() > 0) return;
    isTelling_ = true;
    tasks_->spawn([this, stay = stay_] {
        std::string last;
        while (const auto signal = nextToTell(stay, last)) {
            try {
                send(*signal, stay);
            } catch (const std::exception& error) {
                note(std::string("telling the room failed: ") + error.what());
            }
        }
    });
}

std::chrono::milliseconds GuestRoomCall::answerWait(const std::string& device) const {
    const auto found = answered_.find(device);
    if (found == answered_.end()) return std::chrono::milliseconds(0);
    return found->second + timing_.answerPause - pauses_->now();
}

void GuestRoomCall::answerLater(const std::string& device) {
    tasks_->after(answerWait(device), [this, device, at = answered_.at(device)] {
        std::lock_guard lock(mutex_);
        const auto found = answered_.find(device);
        // The stay ended, or another answer went out since, which has a wait of its own.
        if (found == answered_.end() || found->second != at) return;
        if (answerWait(device).count() > 0) return answerLater(device);
        if (toTell_.contains(device)) tell(device);
    });
}

// Goes round the devices from the last one on, so that none waits for another that never stops,
// and passes those whose answer is not due yet.
std::optional<GuestSignal> GuestRoomCall::nextToTell(std::uint64_t stay, std::string& last) {
    std::lock_guard lock(mutex_);
    if (stay != stay_) return std::nullopt;
    for (std::size_t left = toTell_.size(); left > 0; --left) {
        auto next = toTell_.upper_bound(last);
        if (next == toTell_.end()) next = toTell_.begin();
        last = *next;
        if (answerWait(last).count() > 0) continue;
        toTell_.erase(next);
        if (removed_.contains(last)) {
            answered_[last] = pauses_->now();
            answerLater(last);
            return GuestSignal::remove(last);
        }
        if (const auto found = decisions_.find(last); found != decisions_.end())
            return GuestSignal::mute(last, found->second.on, found->second.at);
    }
    isTelling_ = false;
    return std::nullopt;
}

void GuestRoomCall::syncPlaying(const std::string& peer) {
    std::lock_guard playing(playingMutex_);
    std::string engineId;
    bool isPlayed = false;
    {
        std::lock_guard lock(mutex_);
        auto found = links_.find(peer);
        if (found == links_.end()) return;
        engineId = found->second.engineId;
        isPlayed = !isSilenced(peer) && !choices_->state().isSilenced();
    }
    engine_->setPlaying(isPlayed, engineId);
}

void GuestRoomCall::syncVolume(const std::string& peer) {
    std::lock_guard syncing(volumeMutex_);
    std::string engineId;
    int percent = CallChoices::normalVolume;
    {
        std::lock_guard lock(mutex_);
        const auto found = links_.find(peer);
        if (found == links_.end()) return;
        engineId = found->second.engineId;
        percent = volume(peer);
    }
    engine_->setVolume(percent, engineId);
}

// Whether this device may open one more link to a device, whatever became of the latest ones.
bool GuestRoomCall::mayOpen(const std::string& peer) {
    const auto opened = opened_.find(peer);
    if (opened == opened_.end() || opened->second < maxNewLinks) return true;
    note("dropped, too many links to " + shortKey(peer));
    return false;
}

void GuestRoomCall::startOffer(const std::string& peer) {
    if (!hasRoom(peer) || !mayOpen(peer)) return;
    Link link{makeId_(), "link-" + std::to_string(++nextEngineLink_), Link::Phase::offering};
    open(link, peer);
    negotiate(link, peer, [engine = engine_, link, peer, name = name_] {
        return GuestSignal::offer(peer, link.id, engine->offer(link.engineId), name);
    });
}

void GuestRoomCall::receiveOffer(const std::string& sdp, const std::string& linkId,
                                 const std::string& peer, const std::string& me) {
    if (auto existing = links_.find(peer); existing != links_.end()) {
        if (existing->second.id == linkId) return;
        // Both devices offered. The link of the lower key's offer stands while it lives, also once it
        // is answered: a relay may hand over the offer that the other gave up after its answer.
        if (existing->second.isOwn && existing->second.isAlive() && me < peer) return;
    }
    if (!mayOpen(peer) || !hasRoom(peer)) return;
    closeLink(peer);
    Link link{linkId, "link-" + std::to_string(++nextEngineLink_), Link::Phase::answering};
    open(link, peer);
    negotiate(link, peer, [engine = engine_, link, peer, sdp, name = name_] {
        return GuestSignal::answer(peer, link.id, engine->answer(link.engineId, sdp), name);
    });
}

void GuestRoomCall::receiveAnswer(const std::string& sdp, const std::string& linkId,
                                  const std::string& peer) {
    auto found = links_.find(peer);
    if (found == links_.end() || found->second.id != linkId ||
        found->second.phase != Link::Phase::offering)
        return;
    found->second.phase = Link::Phase::established;
    tasks_->spawn([this, engineId = found->second.engineId, sdp] {
        try {
            engine_->accept(sdp, engineId);
        } catch (const std::exception& error) {
            note(std::string("the answer was refused: ") + error.what());
            std::lock_guard lock(mutex_);
            fail(engineId);
        }
    });
}

void GuestRoomCall::open(const Link& link, const std::string& peer) {
    links_[peer] = link;
    ++opened_[peer];
    publish();
    tasks_->after(timing_.connectTimeout, [this, peer, engineId = link.engineId, stay = stay_] {
        std::lock_guard lock(mutex_);
        if (stay != stay_) return;
        if (--opened_[peer] == 0) opened_.erase(peer);
        auto found = links_.find(peer);
        if (found != links_.end() && found->second.engineId == engineId &&
            !found->second.hasConnected)
            fail(engineId);
    });
}

// Asks the engine for the link's description and sends it, unless the link was closed or
// replaced while the engine gathered its candidates.
void GuestRoomCall::negotiate(const Link& link, const std::string& peer,
                              std::function<GuestSignal()> describe) {
    tasks_->spawn([this, link, peer, describe = std::move(describe), stay = stay_] {
        auto isCurrent = [&] {
            auto found = links_.find(peer);
            return found != links_.end() && found->second.engineId == link.engineId;
        };
        try {
            const GuestSignal signal = describe();
            {
                std::lock_guard lock(mutex_);
                if (!isCurrent()) {
                    // Closed while the engine worked: its close may have come before the link.
                    tasks_->spawn([this, engineId = link.engineId] { engine_->close(engineId); });
                    return;
                }
            }
            syncPlaying(peer);
            syncVolume(peer);
            send(signal, stay);
            std::lock_guard lock(mutex_);
            if (isCurrent() && link.phase == Link::Phase::answering)
                links_[peer].phase = Link::Phase::established;
        } catch (const std::exception& error) {
            note("link to " + shortKey(peer) + " failed while negotiating: " + error.what());
            std::lock_guard lock(mutex_);
            fail(link.engineId);
        }
    });
}

// Links

void GuestRoomCall::apply(const CallLinkUpdate& update) {
    std::lock_guard lock(mutex_);
    auto found = std::find_if(links_.begin(), links_.end(), [&](const auto& entry) {
        return entry.second.engineId == update.link;
    });
    if (found == links_.end()) return;
    if (update.state == CallLinkState::failed) {
        fail(update.link);
        return;
    }
    // What the engine still says of a link that failed comes from before its close.
    if (found->second.state == CallLinkState::failed) return;
    found->second.state = update.state;
    if (update.state == CallLinkState::connected) {
        found->second.hasConnected = true;
        play(chimes_->connected(found->first, pauses_->now()));
    }
    note("link to " + shortKey(found->first) + " is " + stateName(update.state));
    publish();
}

void GuestRoomCall::fail(const std::string& engineId) {
    auto found = std::find_if(links_.begin(), links_.end(), [&](const auto& entry) {
        return entry.second.engineId == engineId;
    });
    if (found == links_.end() || found->second.state == CallLinkState::failed) return;
    found->second.state = CallLinkState::failed;
    lose(found->first, found->second);
    note("link to " + shortKey(found->first) + " failed");
    publish();
    tasks_->spawn([this, engineId] { engine_->close(engineId); });
}

// A host whose link never connected may be in the room all the same, out of this device's reach. One
// that was lost may be there too, and have said its join again while this end still held the link
// for alive. When the last link was lost, another host may have joined meanwhile.
void GuestRoomCall::lose(const std::string& peer, const Link& link) {
    if (!link.hasConnected) return;
    const bool wasHost = hostsHere_.erase(peer) != 0;
    const bool isLast = std::none_of(links_.begin(), links_.end(), [](const auto& entry) {
        return entry.second.hasConnected && entry.second.state != CallLinkState::failed;
    });
    if (state_.role != Role::host || (!wasHost && !isLast)) return;
    hasLostLink_ = true;
    aloneFrom_.reset();
    pauses_->ask();
}

void GuestRoomCall::closeLink(const std::string& peer) {
    auto found = links_.find(peer);
    if (found == links_.end()) return;
    tasks_->spawn([this, engineId = found->second.engineId] { engine_->close(engineId); });
    links_.erase(found);
}

void GuestRoomCall::part(const std::string& peer) {
    // Before the close, as VoiceRoom has it.
    play(chimes_->left(peer, pauses_->now()));
    closeLink(peer);
}

void GuestRoomCall::play(std::optional<CallChime> chime) {
    const auto chosen = choices_->state();
    if (chime && chosen.hasChimes && !chosen.isSilenced()) engine_->play(*chime);
}

bool GuestRoomCall::look() {
    const bool isBack = pauses_->look();
    if (isBack) aloneFrom_.reset();
    return isBack;
}

// A relay took the join. The hosts that are there now have as long as a link may take to be heard.
void GuestRoomCall::waitForHosts() {
    aloneFrom_ = pauses_->now() + timing_.connectTimeout;
    tasks_->after(timing_.connectTimeout, [this, stay = stay_] {
        std::lock_guard lock(mutex_);
        if (stay != stay_) return;
        look();
        publish();
    });
}

void GuestRoomCall::watchForPauses() {
    tasks_->after(timing_.pauseCheck, [this, stay = stay_] {
        std::string name;
        bool hadLostLink = false;
        {
            std::lock_guard lock(mutex_);
            if (stay != stay_) return;
            const bool eachLives =
                !links_.empty() && std::all_of(links_.begin(), links_.end(), [](const auto& entry) {
                    return entry.second.isAlive();
                });
            const bool isBack = look();
            // The timer of waitForHosts() stands still while the computer sleeps.
            if (endsByLeaving() != state_.leavingEndsRoom) publish();
            if (!isBack || !hasJoined_ || (eachLives && !hasLostLink_)) {
                watchForPauses();
                return;
            }
            name = name_;
            hadLostLink = std::exchange(hasLostLink_, false);
        }
        bool isSent = false;
        try {
            send(GuestSignal::join(name), stay);
            isSent = true;
        } catch (...) {
        }
        std::lock_guard lock(mutex_);
        if (stay != stay_) return;
        if (!isSent) {
            hasLostLink_ = hasLostLink_ || hadLostLink;
        } else if (!hasLostLink_) {
            pauses_->answer();
            waitForHosts();
        }
        watchForPauses();
    });
}

// Leaving

// Clears the stay and returns what finish does with it, empty when the device is in no room.
std::optional<GuestRoomCall::Departure> GuestRoomCall::depart(std::optional<GuestSignal> signal,
                                                              std::optional<Ending> ending) {
    if (!state_.room || !key_) return std::nullopt;
    Departure departure{*state_.room, std::move(signal), *key_, proof_, now_(),
                        std::move(transport_), std::move(turn_), ending};
    departure.turn->withdraw();
    stay_ = 0;
    key_.reset();
    proof_.reset();
    hasJoined_ = false;
    aloneFrom_.reset();
    hasLostLink_ = false;
    links_.clear();
    opened_.clear();
    names_.clear();
    volumes_.clear();
    hosts_.clear();
    hostsHere_.clear();
    gone_.clear();
    removed_.clear();
    decisions_.clear();
    told_.clear();
    toTell_.clear();
    answered_.clear();
    isTelling_ = false;
    isWatchingHosts_ = false;
    ++hostWatch_;
    state_.room.reset();
    state_.role.reset();
    state_.deviceKey.reset();
    state_.isSilenced = false;
    if (ending) state_.ending = ending;
    publish();
    return departure;
}

void GuestRoomCall::stopEngine(RoomTurn& turn) {
    try {
        engine_->stop();
    } catch (const std::exception& error) {
        note(std::string("stopping the engine failed: ") + error.what());
    }
    turn.giveBackMicrophone();
    std::shared_ptr<CallChoices> choices;
    {
        std::lock_guard lock(mutex_);
        choices = choices_;
    }
    choices->release();
}

void GuestRoomCall::finish(Departure departure, const std::function<void()>& whenEnds) {
    stopEngine(*departure.turn);
    if (whenEnds) whenEnds();
    if (departure.signal && departure.transport) {
        auto last = departure.signal->sealed(departure.room, departure.key, departure.proof,
                                             departure.at / 1000);
        try {
            if (last) departure.transport->send(*last);
        } catch (const std::exception& error) {
            note(std::string("sending the last signal failed: ") + error.what());
        }
    }
    if (departure.transport) departure.transport->close();
    if (departure.ending) {
        std::lock_guard lock(endingMutex_);
        if (onEnding_) onEnding_(departure.room, *departure.ending);
    }
}

// Helpers

void GuestRoomCall::send(const GuestSignal& signal, std::uint64_t stay) {
    std::optional<GuestRoom> room;
    std::optional<GuestKey> key;
    std::optional<GuestHostProof> proof;
    std::shared_ptr<GuestRoomTransport> transport;
    {
        std::lock_guard lock(mutex_);
        if (stay == 0 || stay != stay_ || !transport_)
            throw Error(Error::Code::notReady, "not in that guest room any more");
        room = state_.room;
        key = key_;
        proof = proof_;
        transport = transport_;
    }
    auto event = signal.sealed(*room, *key, proof, now_() / 1000);
    if (!event) throw Error(Error::Code::other, "the guest room's event could not be sealed");
    {
        std::lock_guard lock(mutex_);
        // The device left while the event was signed.
        if (stay != stay_) return;
    }
    try {
        transport->send(*event);
        note(std::string("sent ") + signalName(signal.type) + ", " +
             std::to_string(event->frame().size()) + " bytes");
    } catch (const std::exception& error) {
        note(std::string("sending ") + signalName(signal.type) + " failed: " + error.what());
        throw;
    }
}

void GuestRoomCall::publish() {
    std::vector<Participant> participants;
    for (const auto& [peer, link] : links_) {
        auto name = names_.find(peer);
        participants.push_back(
            {peer, name == names_.end() ? std::nullopt : std::optional<std::string>(name->second),
             hosts_.contains(peer), link.state, isSilenced(peer), volume(peer)});
    }
    std::sort(participants.begin(), participants.end(), inOrder);
    state_.participants = std::move(participants);
    state_.connection = roomConnection(state_.participants);
    state_.leavingEndsRoom = endsByLeaving();
    const auto chosen = choices_->state();
    state_.isMuted = chosen.isMuted;
    state_.isDeafened = chosen.isDeafened;
    state_.talking = chosen.talking();
    listeners_->deliver(state_);
    watchHosts();
}

// A guest counts the time it has no connected link to a host, from its join or from the loss of
// its last such link, and leaves when that reaches the time the rules give.
void GuestRoomCall::watchHosts() {
    if (state_.role != Role::guest || !key_) return;
    const bool hearsAHost = std::any_of(links_.begin(), links_.end(), [this](const auto& entry) {
        return hosts_.contains(entry.first) && entry.second.state == CallLinkState::connected;
    });
    if (hearsAHost) {
        isWatchingHosts_ = false;
        ++hostWatch_;
        return;
    }
    if (isWatchingHosts_) return;
    isWatchingHosts_ = true;
    tasks_->after(timing_.hostlessTimeout, [this, watch = ++hostWatch_] {
        std::optional<Departure> departure;
        {
            std::lock_guard lock(mutex_);
            if (watch != hostWatch_) return;
            departure = depart(GuestSignal::leave(), Ending::over);
        }
        if (departure) finish(std::move(*departure));
    });
}

void GuestRoomCall::note(const std::string& line) {
    std::lock_guard lock(logMutex_);
    if (log_) log_("guest room: " + line);
}

}  // namespace kannu
