#include "kannu/guest_room_call.h"

#include <algorithm>
#include <cmath>
#include <tuple>

#include "kannu/call_signal.h"
#include "kannu/listeners.h"
#include "kannu/models.h"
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
                             MakeId makeId, MakeKey makeKey)
    : engine_(std::move(engine)),
      makeTransport_(std::move(makeTransport)),
      timing_(timing),
      now_(now ? std::move(now) : Clock(systemNow)),
      makeId_(makeId ? std::move(makeId) : MakeId(CallSignal::randomId)),
      makeKey_(makeKey ? std::move(makeKey) : MakeKey(GuestKey::make)),
      listeners_(std::make_shared<Listeners<State>>()),
      tasks_(std::make_unique<Tasks>()) {
    engineUpdates_ = engine_->updates([this](const CallLinkUpdate& update) { apply(update); });
}

GuestRoomCall::~GuestRoomCall() {
    engineUpdates_.reset();
    try {
        leave();
    } catch (...) {
    }
    {
        std::unique_lock lock(mutex_);
        departed_.wait(lock, [this] { return pendingDepartures_ == 0; });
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

GuestRoomCall::State GuestRoomCall::state() {
    std::lock_guard lock(mutex_);
    return state_;
}

std::unique_ptr<Subscription> GuestRoomCall::changes(
    std::function<void(const State&)> onChange) {
    return listeners_->add(std::move(onChange));
}

void GuestRoomCall::join(const GuestRoom& room, Role role, const std::string& name) {
    {
        std::lock_guard lock(mutex_);
        if (state_.isJoining || (state_.room && state_.room->id == room.id) ||
            (role == Role::host && !room.isHosted()))
            return;
        state_.isJoining = true;
        publish();
    }
    struct Joined {
        GuestRoomCall* call;
        ~Joined() {
            std::lock_guard lock(call->mutex_);
            call->state_.isJoining = false;
            call->publish();
        }
    } joined{this};

    leave();
    {
        std::unique_lock lock(mutex_);
        departed_.wait(lock, [this] { return pendingDepartures_ == 0; });
        state_.ending.reset();
        publish();
    }
    try {
        engine_->start();
    } catch (const std::exception& error) {
        note(std::string("join failed before sending: ") + error.what());
        throw;
    }
    const GuestKey key = makeKey_();
    std::optional<GuestHostProof> proof;
    if (role == Role::host) proof = room.hostProof(key.publicKey());
    auto transport = makeTransport_();
    std::uint64_t stay = 0;
    {
        std::lock_guard lock(mutex_);
        ownKeys_.insert(key.publicKey());
        name_ = GuestSignal::cutName(name);
        key_ = key;
        proof_ = proof;
        transport_ = transport;
        stay = ++stays_;
        stay_ = stay;
        state_.room = room;
        state_.role = role;
        state_.deviceKey = key.publicKey();
        publish();
    }
    transport->open(room.id, [this, stay](const GuestRoomEvent& event) { receive(event, stay); });
    try {
        send(GuestSignal::join(GuestSignal::cutName(name)), stay);
    } catch (...) {
        std::optional<Departure> departure;
        {
            std::lock_guard lock(mutex_);
            if (stay_ == stay) departure = depart(std::nullopt, std::nullopt);
        }
        if (departure) finish(std::move(*departure));
        throw;
    }
}

bool GuestRoomCall::leave() {
    std::optional<Departure> departure;
    bool ends = false;
    {
        std::lock_guard lock(mutex_);
        if (!state_.room) return false;
        ends = state_.role == Role::host &&
               std::none_of(links_.begin(), links_.end(), [this](const auto& entry) {
                   return hosts_.contains(entry.first) &&
                          entry.second.state != CallLinkState::failed;
               });
        departure = depart(ends ? GuestSignal::end() : GuestSignal::leave(), std::nullopt);
    }
    if (departure) finish(std::move(*departure));
    return ends;
}

void GuestRoomCall::end() {
    std::optional<Departure> departure;
    {
        std::lock_guard lock(mutex_);
        if (state_.role != Role::host) return;
        departure = depart(GuestSignal::end(), std::nullopt);
    }
    if (departure) finish(std::move(*departure));
}

void GuestRoomCall::setMuted(bool muted) {
    {
        std::lock_guard lock(mutex_);
        if (!state_.room) return;
        state_.isMuted = muted;
        publish();
    }
    std::lock_guard muting(mutingMutex_);
    engine_->setMuted(state().isMuted);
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

void GuestRoomCall::setSilenced(bool isSilenced, const std::string& device) {
    std::uint64_t stay = 0;
    GuestSignal mute;
    {
        std::lock_guard lock(mutex_);
        if (state_.role != Role::host || !key_ || device == key_->publicKey() ||
            hosts_.contains(device))
            return;
        std::int64_t at = now_();
        // A decision replaces the one before it on every device, whatever this clock says.
        if (auto found = decisions_.find(device); found != decisions_.end())
            at = std::max(at, found->second.at + 1);
        mute = GuestSignal::mute(device, isSilenced, std::min(at, GuestSignal::maxAt));
        // Nothing comes after the last moment, so there silenced stands.
        if (!takes(mute)) return;
        silence(device);
        stay = stay_;
    }
    send(mute, stay);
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
        if (event.tags != tags || ownKeys_.contains(sender) || removed_.contains(sender)) return;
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
        if (stay != stay_ || removed_.contains(sender)) return;
        if (proves) {
            hosts_.insert(sender);
            // Taken before this device knew that no decision stands against the sender.
            if (decisions_.erase(sender) != 0) silence(sender);
        }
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
        names_.erase(sender);
        closeLink(sender);
        publish();
        return std::nullopt;
    }
    if (std::abs(age) > static_cast<double>(timing_.maxEventAge.count())) {
        note("dropped, too old");
        return std::nullopt;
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
        if (gone_.contains(sender) || !hasRoom(sender)) return std::nullopt;
        names_[sender] = signal.name;
        publish();
        if (state_.role == Role::host && told_.insert(sender).second) sayDecisions(sender);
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

// Whether a remove or a mute names a host, which no device acts on.
bool GuestRoomCall::namesAHost(const std::string& device) const {
    return hosts_.contains(device) ||
           (key_ && device == key_->publicKey() && state_.role == Role::host);
}

// Whether a link to the device exists or one more may be opened.
bool GuestRoomCall::hasRoom(const std::string& peer) const {
    if (links_.contains(peer)) return true;
    const auto open = std::count_if(links_.begin(), links_.end(), [](const auto& entry) {
        return entry.second.state != CallLinkState::failed;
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
    closeLink(device);
    publish();
}

void GuestRoomCall::silence(const std::string& device) {
    if (links_.contains(device)) tasks_->spawn([this, device] { syncPlaying(device); });
    publish();
}

// Takes the name an offer or an answer carried, for a device whose join never arrived. An empty
// one counts as none.
void GuestRoomCall::learn(const std::string& name, const std::string& device) {
    if (name.empty() || !hasRoom(device)) return;
    names_[device] = name;
    publish();
}

// A host that takes a device's first join says again its newest decision for every device in the
// room, so the new device learns of them.
void GuestRoomCall::sayDecisions(const std::string& joiner) {
    for (const auto& [device, decision] : decisions_) {
        if (device != joiner && !links_.contains(device)) continue;
        tasks_->spawn([this, signal = GuestSignal::mute(device, decision.on, decision.at),
                       stay = stay_] {
            try {
                send(signal, stay);
            } catch (const std::exception& error) {
                note(std::string("saying a decision again failed: ") + error.what());
            }
        });
    }
}

void GuestRoomCall::syncPlaying(const std::string& peer) {
    std::lock_guard playing(playingMutex_);
    std::string engineId;
    bool silenced = false;
    {
        std::lock_guard lock(mutex_);
        auto found = links_.find(peer);
        if (found == links_.end()) return;
        engineId = found->second.engineId;
        silenced = isSilenced(peer);
    }
    engine_->setPlaying(!silenced, engineId);
}

void GuestRoomCall::startOffer(const std::string& peer) {
    if (!hasRoom(peer)) return;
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
        // Both devices offered. The offer of the lower key stands while it can still be answered.
        if (existing->second.phase == Link::Phase::offering &&
            existing->second.state != CallLinkState::failed && me < peer)
            return;
        closeLink(peer);
    }
    if (!hasRoom(peer)) return;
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
    publish();
    tasks_->after(timing_.connectTimeout, [this, peer, engineId = link.engineId] {
        std::lock_guard lock(mutex_);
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
    found->second.state = update.state;
    if (update.state == CallLinkState::connected) found->second.hasConnected = true;
    note("link to " + shortKey(found->first) + " is " + stateName(update.state));
    publish();
}

void GuestRoomCall::fail(const std::string& engineId) {
    auto found = std::find_if(links_.begin(), links_.end(), [&](const auto& entry) {
        return entry.second.engineId == engineId;
    });
    if (found == links_.end()) return;
    found->second.state = CallLinkState::failed;
    note("link to " + shortKey(found->first) + " failed");
    publish();
    tasks_->spawn([this, engineId] { engine_->close(engineId); });
}

void GuestRoomCall::closeLink(const std::string& peer) {
    auto found = links_.find(peer);
    if (found == links_.end()) return;
    tasks_->spawn([this, engineId = found->second.engineId] { engine_->close(engineId); });
    links_.erase(found);
}

// Leaving

// Clears the stay and returns what finish does with it, empty when the device is in no room.
std::optional<GuestRoomCall::Departure> GuestRoomCall::depart(std::optional<GuestSignal> signal,
                                                              std::optional<Ending> ending) {
    if (!state_.room || !key_) return std::nullopt;
    Departure departure{*state_.room, std::move(signal), *key_, proof_, now_(),
                        std::move(transport_), ending};
    stay_ = 0;
    key_.reset();
    proof_.reset();
    links_.clear();
    names_.clear();
    hosts_.clear();
    gone_.clear();
    removed_.clear();
    decisions_.clear();
    told_.clear();
    isWatchingHosts_ = false;
    ++hostWatch_;
    state_.room.reset();
    state_.role.reset();
    state_.deviceKey.reset();
    state_.isMuted = false;
    state_.isSilenced = false;
    if (ending) state_.ending = ending;
    ++pendingDepartures_;
    publish();
    return departure;
}

void GuestRoomCall::finish(Departure departure) {
    try {
        engine_->stop();
    } catch (...) {
    }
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
    {
        std::lock_guard lock(mutex_);
        --pendingDepartures_;
    }
    departed_.notify_all();
    // Last, so that the handler may join another room, which waits for this departure.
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
             hosts_.contains(peer), link.state, isSilenced(peer)});
    }
    std::sort(participants.begin(), participants.end(), inOrder);
    state_.participants = std::move(participants);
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
