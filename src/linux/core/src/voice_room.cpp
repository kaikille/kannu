#include "kannu/voice_room.h"

#include <algorithm>
#include <tuple>
#include <utility>

#include "chimes.h"
#include "kannu/listeners.h"
#include "one_room.h"
#include "pause_watch.h"
#include "sound_watch.h"
#include "tasks.h"

namespace kannu {

namespace {

Timestamp systemNow() {
    return static_cast<Timestamp>(
        std::chrono::duration_cast<std::chrono::seconds>(
            std::chrono::system_clock::now().time_since_epoch())
            .count());
}

// The seconds between two times. A sender may claim any 64 bits, so no signed number holds it.
Timestamp apart(Timestamp left, Timestamp right) {
    return left > right ? left - right : right - left;
}

std::string shortId(const std::string& accountId) {
    return accountId.substr(0, 8);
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

bool inOrder(const VoiceRoom::Participant& left, const VoiceRoom::Participant& right) {
    static const std::string none;
    const std::string& leftName = left.name ? *left.name : none;
    const std::string& rightName = right.name ? *right.name : none;
    return std::tie(leftName, left.id) < std::tie(rightName, right.id);
}

}  // namespace

VoiceRoom::VoiceRoom(Account account, std::shared_ptr<ChatService> service,
                     std::shared_ptr<CallEngine> engine, Timing timing, Clock now, MakeId makeId,
                     Uptime uptime)
    : account_(std::move(account)),
      service_(std::move(service)),
      engine_(std::move(engine)),
      timing_(timing),
      now_(now ? std::move(now) : Clock(systemNow)),
      makeId_(makeId ? std::move(makeId) : MakeId(CallSignal::randomId)),
      listeners_(std::make_shared<Listeners<State>>()),
      oneRoom_(std::make_shared<OneRoom>()),
      chimes_(std::make_unique<Chimes<CallPeer>>(timing.chimesApart)),
      pauses_(std::make_unique<PauseWatch>(timing.maxEventAge, std::move(uptime))),
      tasks_(std::make_unique<Tasks>()) {
    events_ = service_->groupEvents([this](const GroupEvent& event) { handle(event); });
    engineUpdates_ = engine_->updates([this](const CallLinkUpdate& update) { apply(update); });
    screenUpdates_ =
        engine_->screenUpdates([this](const CallScreenUpdate& update) { apply(update); });
    setChoices(std::make_shared<CallChoices>());
}

VoiceRoom::~VoiceRoom() {
    choiceChanges_.reset();
    events_.reset();
    engineUpdates_.reset();
    screenUpdates_.reset();
    try {
        leave();
    } catch (...) {
    }
    tasks_->stop();
}

void VoiceRoom::setLog(std::function<void(const std::string&)> log) {
    std::lock_guard lock(logMutex_);
    log_ = std::move(log);
}

void VoiceRoom::setBeforeJoining(std::function<void(const RoomTurn&)> beforeJoining) {
    std::lock_guard lock(beforeJoiningMutex_);
    beforeJoining_ = std::move(beforeJoining);
}

void VoiceRoom::setChoices(std::shared_ptr<CallChoices> choices) {
    choiceChanges_ = choices->changes([this](const CallChoices::State&) { follow(); });
    {
        std::lock_guard lock(mutex_);
        choices_ = std::move(choices);
    }
    follow();
}

std::shared_ptr<CallChoices> VoiceRoom::choices() {
    std::lock_guard lock(mutex_);
    return choices_;
}

void VoiceRoom::follow() {
    std::lock_guard lock(mutex_);
    const auto chosen = choices_->state();
    const auto before = std::exchange(followed_, chosen);
    engine_->setTalking(chosen.isKeyOpen(), chosen.releaseDelay);
    engine_->setSending(chosen.sending());
    engine_->setNoiseSuppression(chosen.suppressesNoise);
    if (const auto sound = chosen.keySound(before)) engine_->play(*sound);
    if (chosen.talking() == Talking::closed) {
        state_.isSpeaking = false;
        ownSpeech_.reset();
    }
    if (chosen.isMicrophoneClosed() != before.isMicrophoneClosed())
        tasks_->spawn([this] { syncMicrophone(); });
    if (chosen.isSilenced() != before.isSilenced())
        for (const auto& [peer, link] : links_)
            tasks_->spawn([this, peer = peer] { syncPlaying(peer); });
    if (chosen.isDeafened != before.isDeafened) oweHere();
    for (auto& [peer, link] : links_) {
        const int volume = chosen.volume(peer.accountId);
        if (std::exchange(link.volume, volume) != volume)
            tasks_->spawn([this, peer = peer] { syncVolume(peer); });
    }
    publish();
}

void VoiceRoom::syncVolume(const CallPeer& peer) {
    std::lock_guard syncing(volumeMutex_);
    std::string engineId;
    int volume = CallChoices::normalVolume;
    {
        std::lock_guard lock(mutex_);
        const auto found = links_.find(peer);
        if (found == links_.end()) return;
        engineId = found->second.engineId;
        volume = found->second.volume;
    }
    engine_->setVolume(volume, engineId);
}

void VoiceRoom::syncPlaying(const CallPeer& peer) {
    std::lock_guard syncing(playingMutex_);
    std::string engineId;
    bool isSilenced = false;
    {
        std::lock_guard lock(mutex_);
        const auto found = links_.find(peer);
        if (found == links_.end()) return;
        engineId = found->second.engineId;
        isSilenced = choices_->state().isSilenced();
    }
    engine_->setPlaying(!isSilenced, engineId);
}

void VoiceRoom::syncMicrophone() {
    std::lock_guard syncing(mutingMutex_);
    engine_->setMuted(choices()->state().isMicrophoneClosed());
}

MicrophoneLevel VoiceRoom::microphone() {
    return engine_->microphone();
}

VoiceRoom::State VoiceRoom::state() {
    std::lock_guard lock(mutex_);
    return state_;
}

std::unique_ptr<Subscription> VoiceRoom::changes(std::function<void(const State&)> onChange) {
    return listeners_->add(std::move(onChange));
}

std::function<void()> VoiceRoom::joining(const std::string& groupId) {
    std::lock_guard lock(mutex_);
    // In that room, or on the way there, and nothing else asked for since.
    if (asked_ && asked_->stands() && askedGroupId_ == groupId) return [] {};
    asked_ = oneRoom_->ask();
    askedGroupId_ = groupId;
    state_.isJoining = true;
    publish();
    return [this, groupId, turn = asked_] { enter(groupId, turn); };
}

void VoiceRoom::enter(const std::string& groupId, const std::shared_ptr<RoomTurn>& turn) {
    struct Joined {
        VoiceRoom* room;
        const std::shared_ptr<RoomTurn>& turn;
        ~Joined() {
            std::lock_guard lock(room->mutex_);
            if (room->asked_ != turn) return;
            room->state_.isJoining = false;
            room->publish();
        }
    } joined{this, turn};

    {
        std::lock_guard lock(beforeJoiningMutex_);
        if (beforeJoining_) beforeJoining_(*turn);
    }
    giveWay(*turn);
    Members list;
    try {
        list = memberList(groupId);
        if (!turn->takeMicrophone()) return;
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
    const std::string sessionId = makeId_();
    bool isIn = false;
    {
        std::lock_guard lock(mutex_);
        members_[groupId] = std::move(list);
        isIn = turn->stands();
        if (isIn) {
            ownSessions_.insert(sessionId);
            session_ = sessionId;
            turn_ = turn;
            state_.joinedGroupId = groupId;
            std::set<CallPeer> present;
            for (const auto& [peer, sentAt] : hints_[groupId]) present.insert(peer);
            chimes_->start(static_cast<std::int64_t>(now_()), std::move(present));
            hints_.erase(groupId);
            publish();
            pauses_->start();
            saidAt_ = pauses_->now();
            watchLinks(sessionId);
            watchSounds(sessionId);
        }
    }
    if (!isIn) {
        stopEngine(*turn);
        return;
    }
    try {
        send(CallSignal::join(), sessionId, groupId);
    } catch (...) {
        std::optional<Departure> departure;
        bool isWanted = false;
        {
            std::lock_guard lock(mutex_);
            isWanted = turn->stands();
            if (turn_ == turn) departure = depart();
        }
        if (departure) finish(*departure);
        if (isWanted) throw;
    }
}

std::function<void()> VoiceRoom::leaving() {
    std::lock_guard lock(mutex_);
    if (asked_) asked_->withdraw();
    const bool wasJoining = std::exchange(state_.isJoining, false);
    auto departure = depart();
    if (wasJoining && !departure) publish();
    return [this, departure = std::move(departure)] {
        if (departure) finish(*departure);
        oneRoom_->waitForPartings();
    };
}

void VoiceRoom::giveWay(const RoomTurn& turn) {
    std::lock_guard lock(mutex_);
    const bool wasJoining =
        asked_ && asked_->isBefore(turn) && std::exchange(state_.isJoining, false);
    if (turn_ && turn_->isBefore(turn)) {
        tasks_->spawn(
            [this, departure = *depart(), parting = oneRoom_->parting()] { finish(departure); });
        return;
    }
    if (wasJoining) publish();
}

void VoiceRoom::setIsOpeningGuestRoom(bool isOpening) {
    std::lock_guard lock(mutex_);
    if (std::exchange(isOpeningGuestRoom_, isOpening) != isOpening) publish();
}

void VoiceRoom::finish(const Departure& departure) {
    stopEngine(*departure.turn);
    try {
        send(CallSignal::leave(), departure.session, departure.groupId);
    } catch (...) {
    }
}

void VoiceRoom::stopEngine(RoomTurn& turn) {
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

bool VoiceRoom::canShareScreen() {
    return engine_->canShareScreen();
}

void VoiceRoom::startScreenShare() {
    {
        std::lock_guard lock(mutex_);
        if (!state_.joinedGroupId || state_.isSharingScreen || isStartingScreenShare_) return;
        isStartingScreenShare_ = true;
        shareEndedWhileStarting_ = false;
    }
    struct Started {
        VoiceRoom* room;
        ~Started() {
            std::lock_guard lock(room->mutex_);
            room->isStartingScreenShare_ = false;
        }
    } started{this};
    if (!engine_->canShareScreen()) return;
    bool sharing = false;
    try {
        // The engine answers false too when the room was left while the person picked.
        sharing = engine_->startScreenShare();
    } catch (const std::exception& error) {
        note(std::string("sharing the screen failed: ") + error.what());
        throw;
    }
    note(std::string("sharing the screen: ") + (sharing ? "yes" : "no"));
    std::lock_guard lock(mutex_);
    if (!sharing || shareEndedWhileStarting_ || !state_.joinedGroupId) return;
    state_.isSharingScreen = true;
    publish();
}

void VoiceRoom::stopScreenShare() {
    {
        std::lock_guard lock(mutex_);
        if (!state_.isSharingScreen) return;
        state_.isSharingScreen = false;
        publish();
    }
    engine_->stopScreenShare();
}

void VoiceRoom::setShareSettings(const ShareSettings& settings) {
    {
        std::lock_guard lock(mutex_);
        if (state_.shareSettings == settings) return;
        state_.shareSettings = settings;
        publish();
    }
    tasks_->spawn([this] {
        std::lock_guard lock(shareSettingsMutex_);
        engine_->setShareSettings(state().shareSettings);
    });
}

void VoiceRoom::watchScreen(const CallPeer& peer) {
    std::lock_guard lock(mutex_);
    const auto found = links_.find(peer);
    if (found == links_.end() || !found->second.screenIsOn) return;
    watchedScreen_ = peer;
    publish();
}

void VoiceRoom::stopWatching() {
    std::lock_guard lock(mutex_);
    if (!watchedScreen_) return;
    endWatch();
    publish();
}

std::unique_ptr<Subscription> VoiceRoom::screenFrames(
    const CallPeer& peer, std::function<void(const ScreenFrame&)> onFrame) {
    std::string engineId;
    {
        std::lock_guard lock(mutex_);
        auto found = links_.find(peer);
        if (found == links_.end()) return std::make_unique<Subscription>();
        engineId = found->second.engineId;
    }
    return engine_->screenFrames(engineId, std::move(onFrame));
}

// Events from the group

void VoiceRoom::handle(const GroupEvent& event) {
    if (event.accountId != account_.id) return;
    const std::string& groupId = event.groupId;
    if (std::holds_alternative<GroupLeft>(event.payload)) {
        std::shared_ptr<RoomTurn> ended;
        {
            std::lock_guard lock(mutex_);
            members_.erase(groupId);
            hints_.erase(groupId);
            if (state_.joinedGroupId == groupId) {
                ended = turn_;
                endRoom();
            }
            publish();
        }
        // Nothing this device sends would reach the group any more.
        if (ended) {
            stopEngine(*ended);
            note("the room ended: this device is in the group no more");
        }
        return;
    }
    if (!std::holds_alternative<GroupMessage>(event.payload)) {
        {
            std::lock_guard lock(mutex_);
            if (!members_.contains(groupId)) return;
        }
        Members list;
        try {
            list = memberList(groupId);
        } catch (const std::exception& error) {
            note(std::string("the group changed and its members could not be read: ") +
                 error.what());
            return;
        }
        std::shared_ptr<RoomTurn> removed;
        {
            std::lock_guard lock(mutex_);
            members_[groupId] = std::move(list);
            removed = dropNonMembers(groupId);
        }
        // Removed from the group: nothing this device sends would reach it any more.
        if (removed) stopEngine(*removed);
        return;
    }

    const auto& message = std::get<GroupMessage>(event.payload);
    auto parsed = CallSignal::parse(message.kind, message.content);
    if (!parsed) return;
    const CallPeer peer{message.senderId, parsed->session};
    {
        // Marmot may hand a device its own events back.
        std::lock_guard lock(mutex_);
        if (peer.accountId == account_.id && ownSessions_.contains(peer.sessionId)) return;
    }
    const Timestamp now = now_();
    note("got " + std::to_string(message.kind) + " from " + shortId(peer.accountId) + "/" +
         peer.sessionId + ", " + (message.sentAt > now ? "-" : "") +
         std::to_string(apart(now, message.sentAt)) + " s old");
    if (!isMember(peer.accountId, groupId)) {
        note("dropped: " + shortId(peer.accountId) + " is not a member");
        return;
    }
    std::lock_guard lock(mutex_);
    receive(parsed->signal, peer, groupId, message.sentAt);
}

void VoiceRoom::receive(const CallSignal& signal, const CallPeer& peer,
                        const std::string& groupId, Timestamp sentAt) {
    if (signal.type == CallSignal::Type::leave) {
        gone_.insert(peer);
        if (auto found = hints_.find(groupId); found != hints_.end()) found->second.erase(peer);
        if (state_.joinedGroupId == groupId) part(peer);
        publish();
        return;
    }
    const bool isHere = state_.joinedGroupId == groupId && session_;
    const Timestamp now = now_();
    const auto oldest = isHere ? timing_.maxEventAge : timing_.recordHolds;
    if (apart(now, sentAt) >
            static_cast<Timestamp>((sentAt > now ? timing_.maxEventAge : oldest).count()) ||
        gone_.contains(peer)) {
        note("dropped: too old, or its sender has left");
        return;
    }
    if (!isHere) {
        record(peer, groupId, sentAt);
        publish();
        return;
    }
    Said& said = said_.try_emplace(peer, Said{sentAt, sentAt}).first->second;
    said = {std::min(said.first, sentAt), std::max(said.last, sentAt)};
    const CallPeer me{account_.id, *session_};
    const auto sent = static_cast<std::int64_t>(sentAt);
    if (signal.type == CallSignal::Type::offer && signal.to == me)
        receiveOffer(signal, sent, peer, me);
    else if (signal.type == CallSignal::Type::answer && signal.to == me)
        receiveAnswer(signal, sent, peer);
    if (signal.type == CallSignal::Type::join) {
        chimes_->joined(peer, sent);
        // A device says its join again when it lost a link.
        if (auto held = links_.find(peer); held != links_.end() && !held->second.isAlive())
            closeLink(peer);
    }
    if (signal.type == CallSignal::Type::here) {
        Heard& heard = heard_[peer];
        if (signal.number > heard.number) heard = {signal.number, signal.isDeafened};
        publish();
    }
    // Any fresh event shows its sender is in the room, also when its join never arrived.
    if (!links_.contains(peer)) startOffer(peer);
}

void VoiceRoom::startOffer(const CallPeer& peer) {
    Link link{{makeId_(), "link-" + std::to_string(++nextEngineLink_), Link::Phase::offering}};
    open(link, peer);
    negotiate(link, peer, [engine = engine_, link, peer] {
        return CallSignal::offer(peer, link.id, engine->offer(link.engineId));
    });
}

void VoiceRoom::receiveOffer(const CallSignal& offer, std::int64_t sentAt, const CallPeer& peer,
                             const CallPeer& me) {
    if (auto existing = links_.find(peer); existing != links_.end()) {
        if (existing->second.stands(offer.link, sentAt, me < peer)) return;
        closeLink(peer);
    }
    Link link{{offer.link, "link-" + std::to_string(++nextEngineLink_), Link::Phase::answering}};
    open(link, peer);
    negotiate(link, peer, [engine = engine_, link, peer, sdp = offer.sdp] {
        return CallSignal::answer(peer, link.id, engine->answer(link.engineId, sdp));
    });
}

void VoiceRoom::receiveAnswer(const CallSignal& answer, std::int64_t sentAt,
                              const CallPeer& peer) {
    auto found = links_.find(peer);
    if (found == links_.end() || !found->second.awaits(answer.link)) return;
    found->second.phase = Link::Phase::established;
    found->second.answeredAt = sentAt;
    tasks_->spawn([this, engineId = found->second.engineId, sdp = answer.sdp] {
        try {
            engine_->accept(sdp, engineId);
        } catch (const std::exception& error) {
            note(std::string("the answer was refused: ") + error.what());
            std::lock_guard lock(mutex_);
            fail(engineId);
        }
    });
}

void VoiceRoom::open(const Link& link, const CallPeer& peer) {
    links_[peer] = link;
    links_[peer].volume = choices_->state().volume(peer.accountId);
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
void VoiceRoom::negotiate(const Link& link, const CallPeer& peer,
                          std::function<CallSignal()> describe) {
    if (!state_.joinedGroupId || !session_) return;
    tasks_->spawn([this, link, peer, describe = std::move(describe),
                   groupId = *state_.joinedGroupId, session = *session_] {
        auto isCurrent = [&] {
            auto found = links_.find(peer);
            return found != links_.end() && found->second.engineId == link.engineId;
        };
        try {
            const CallSignal signal = describe();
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
            send(signal, session, groupId);
            std::lock_guard lock(mutex_);
            // The other device may have joined after this one was deafened.
            if (session_ == session && state_.isDeafened) oweHere();
            if (isCurrent() && link.phase == Link::Phase::answering)
                links_[peer].phase = Link::Phase::established;
        } catch (const std::exception& error) {
            note("link to " + shortId(peer.accountId) + " failed while negotiating: " +
                 error.what());
            std::lock_guard lock(mutex_);
            fail(link.engineId);
        }
    });
}

// Links

void VoiceRoom::apply(const CallLinkUpdate& update) {
    std::lock_guard lock(mutex_);
    auto found = std::find_if(links_.begin(), links_.end(),
                              [&](const auto& entry) { return entry.second.engineId == update.link; });
    if (found == links_.end()) return;
    if (update.state == CallLinkState::failed) {
        fail(update.link);
        return;
    }
    // What the engine still says of a link that failed comes from before its close.
    if (found->second.state == CallLinkState::failed) return;
    found->second.state = update.state;
    if (update.state != CallLinkState::connected)
        found->second.sound.reset();
    else if (!found->second.sound)
        found->second.sound = std::make_shared<SoundWatch>(looksIn(timing_.speechHolds),
                                                           looksIn(timing_.mutedAfter));
    if (update.state == CallLinkState::connected &&
        !std::exchange(found->second.hasConnected, true)) {
        reached_[found->first].connectedAt = pauses_->now();
        play(chimes_->connected(found->first, pauses_->now()));
        // Its pictures take a moment to come.
        if (watchedScreen_ == found->first && !found->second.screenIsOn) holdWatch();
    }
    note("link to " + shortId(found->first.accountId) + " is " + stateName(update.state));
    if (update.state == CallLinkState::connected) {
        tasks_->spawn([this, link = update.link, name = shortId(found->first.accountId)] {
            if (const auto route = engine_->route(link))
                note("link to " + name + " goes " + routeName(*route));
        });
        dropReplaced();
    }
    publish();
}

void VoiceRoom::apply(const CallScreenUpdate& update) {
    std::lock_guard lock(mutex_);
    if (update.kind == CallScreenUpdate::Kind::shareEnded) {
        if (isStartingScreenShare_) shareEndedWhileStarting_ = true;
        state_.isSharingScreen = false;
        note("the share ended by itself");
        publish();
        return;
    }
    auto found = std::find_if(links_.begin(), links_.end(),
                              [&](const auto& entry) { return entry.second.engineId == update.link; });
    if (found == links_.end() || (found->second.state == CallLinkState::failed && update.isOn))
        return;
    found->second.screenIsOn = update.isOn;
    if (watchedScreen_ == found->first && !update.isOn) holdWatch();
    note("screen of " + shortId(found->first.accountId) + " is " + (update.isOn ? "on" : "off"));
    publish();
}

void VoiceRoom::holdWatch() {
    isWatchHeld_ = true;
    tasks_->after(timing_.watchHolds, [this, hold = ++watchHold_] {
        std::lock_guard lock(mutex_);
        if (hold != watchHold_) return;
        isWatchHeld_ = false;
        publish();
    });
}

void VoiceRoom::endWatch() {
    watchedScreen_.reset();
    isWatchHeld_ = false;
    ++watchHold_;
}

void VoiceRoom::fail(const std::string& engineId) {
    auto found = std::find_if(links_.begin(), links_.end(),
                              [&](const auto& entry) { return entry.second.engineId == engineId; });
    if (found == links_.end() || found->second.state == CallLinkState::failed) return;
    found->second.state = CallLinkState::failed;
    found->second.screenIsOn = false;
    found->second.sound.reset();
    note("link to " + shortId(found->first.accountId) + " failed");
    if (auto reached = reached_.find(found->first); reached != reached_.end()) {
        Reached& device = reached->second;
        const auto now = pauses_->now();
        if (found->second.hasConnected && now - device.connectedAt >= timing_.linkHolds)
            device.joins = 0;
        device.due.reset();
        if (device.joins < timing_.joinAgainAfter.size()) {
            const auto wait = timing_.joinAgainAfter[device.joins];
            device.due = now + wait;
            if (device.joins == 0)
                tasks_->after(wait, [this, session = *session_] { joinAgain(session); });
        }
    }
    dropReplaced();
    publish();
    tasks_->spawn([this, engineId] { engine_->close(engineId); });
}

void VoiceRoom::closeLink(const CallPeer& peer) {
    auto found = links_.find(peer);
    if (found == links_.end()) return;
    tasks_->spawn([this, engineId = found->second.engineId] { engine_->close(engineId); });
    links_.erase(found);
}

void VoiceRoom::part(const CallPeer& peer) {
    // Before the close: a chime plays to its end when the last link closes, and does not begin
    // once the speaker is closed.
    play(chimes_->left(peer, pauses_->now()));
    forget(peer);
}

void VoiceRoom::forget(const CallPeer& peer) {
    closeLink(peer);
    reached_.erase(peer);
    heard_.erase(peer);
}

void VoiceRoom::dropReplaced() {
    const auto isBack = [&](const CallPeer& lost) {
        return std::any_of(links_.begin(), links_.end(), [&](const auto& entry) {
            return entry.first.accountId == lost.accountId &&
                   entry.second.state == CallLinkState::connected &&
                   said_.at(entry.first).first > said_.at(lost).last;
        });
    };
    std::vector<CallPeer> replaced;
    for (const auto& [peer, link] : links_)
        if (link.state == CallLinkState::failed && isBack(peer)) replaced.push_back(peer);
    for (const auto& peer : replaced) {
        forget(peer);
        note(shortId(peer.accountId) + "/" + peer.sessionId + " is back as another device");
    }
}

void VoiceRoom::play(std::optional<CallChime> chime) {
    const auto chosen = choices_->state();
    if (chime && chosen.hasChimes && !chosen.isSilenced()) engine_->play(*chime);
}

void VoiceRoom::watchLinks(const std::string& session) {
    tasks_->after(timing_.pauseCheck, [this, session] {
        joinAgain(session);
        std::lock_guard lock(mutex_);
        if (session_ != session) return;
        sayHereWhenDue();
        watchLinks(session);
    });
}

void VoiceRoom::joinAgain(const std::string& session) {
    std::string groupId;
    bool isAfterPause = false;
    {
        std::lock_guard lock(mutex_);
        if (session_ != session) return;
        const bool eachLives =
            !links_.empty() && std::all_of(links_.begin(), links_.end(), [](const auto& entry) {
                return entry.second.isAlive();
            });
        isAfterPause = pauses_->look() && !eachLives;
        if (isJoiningAgain_ || state_.isJoining || (!isAfterPause && lost().empty())) return;
        isJoiningAgain_ = true;
        groupId = *state_.joinedGroupId;
    }
    struct Done {
        VoiceRoom* room;
        ~Done() {
            std::lock_guard lock(room->mutex_);
            room->isJoiningAgain_ = false;
        }
    } done{this};

    const bool isConnected = isAfterPause || hasRelay();
    {
        std::lock_guard lock(mutex_);
        if (session_ != session) return;
        if (!isConnected) {
            for (Reached* device : lost()) *device = {device->connectedAt, 0, pauses_->now()};
            publish();
            return;
        }
        if (!isAfterPause && !isJoinDue()) return;
        countJoin();
    }
    try {
        send(CallSignal::join(), session, groupId);
    } catch (...) {
        return;
    }
    std::lock_guard lock(mutex_);
    if (session_ == session && isAfterPause) pauses_->answer();
}

bool VoiceRoom::hasRelay() {
    try {
        return service_->isConnected();
    } catch (...) {
        // Marmot could not tell, which says nothing of the relays.
        return true;
    }
}

std::vector<VoiceRoom::Reached*> VoiceRoom::lost() {
    std::vector<Reached*> found;
    for (auto& [peer, device] : reached_)
        if (auto link = links_.find(peer);
            link != links_.end() && link->second.state == CallLinkState::failed)
            found.push_back(&device);
    return found;
}

bool VoiceRoom::isJoinDue() {
    const auto now = pauses_->now();
    bool isDue = false;
    bool isGivenUp = false;
    for (Reached* device : lost()) {
        if (!device->due || now < *device->due) continue;
        if (device->joins < timing_.joinAgainAfter.size()) {
            isDue = true;
        } else {
            device->due.reset();
            isGivenUp = true;
        }
    }
    if (isGivenUp) publish();
    return isDue;
}

// The join that is about to be sent reaches every device, so it counts for each that is lost.
void VoiceRoom::countJoin() {
    const auto& waits = timing_.joinAgainAfter;
    for (Reached* device : lost()) {
        if (device->joins < waits.size()) ++device->joins;
        device->due = pauses_->now() + (device->joins < waits.size() ? waits[device->joins]
                                                                     : timing_.connectTimeout);
    }
    publish();
}

void VoiceRoom::watchSounds(const std::string& session) {
    tasks_->after(timing_.soundCheck, [this, session] {
        lookAtSounds(session);
        std::lock_guard lock(mutex_);
        if (session_ == session) watchSounds(session);
    });
}

void VoiceRoom::oweHere() {
    if (!session_ || std::exchange(isGatheringHere_, true)) return;
    tasks_->after(timing_.hereGathers, [this, session = *session_] {
        std::lock_guard lock(mutex_);
        if (session_ != session) return;
        isGatheringHere_ = false;
        sayHere();
    });
}

void VoiceRoom::sayHere() {
    isHereOwed_ = isSayingHere_;
    if (std::exchange(isSayingHere_, true)) return;
    tasks_->spawn([this, session = *session_, isDeafened = choices_->state().isDeafened,
                   number = ++hereNumber_] { sendHere(session, isDeafened, number); });
}

void VoiceRoom::sayHereWhenDue() {
    if (isSayingHere_) return;
    if (isHereOwed_ || pauses_->now() - saidAt_ >= timing_.hereEvery) sayHere();
}

void VoiceRoom::sendHere(const std::string& session, bool isDeafened, std::uint64_t number) {
    std::string groupId;
    {
        std::lock_guard lock(mutex_);
        if (session_ != session) return;
        groupId = *state_.joinedGroupId;
    }
    bool isSent = hasRelay();
    if (isSent) {
        try {
            send(CallSignal::here(isDeafened, number), session, groupId);
        } catch (...) {
            isSent = false;
        }
    }
    std::lock_guard lock(mutex_);
    if (session_ != session) return;
    isSayingHere_ = false;
    if (!isSent)
        isHereOwed_ = true;
    else if (isHereOwed_)
        sayHere();
}

void VoiceRoom::lookAtSounds(const std::string& session) {
    std::map<std::string, std::optional<CallSound>> sounds;
    {
        std::lock_guard lock(mutex_);
        if (session_ != session) return;
        for (const auto& [peer, link] : links_)
            if (link.sound) sounds.emplace(link.engineId, std::nullopt);
    }
    for (auto& [engineId, sound] : sounds) sound = engine_->sound(engineId);
    const auto own = sounds.empty() ? MicrophoneLevel{} : engine_->microphone();

    std::lock_guard lock(mutex_);
    if (session_ != session) return;
    bool hasChanged = false;
    for (auto& [peer, link] : links_) {
        const auto found = sounds.find(link.engineId);
        if (!link.sound || found == sounds.end() || !found->second) continue;
        const auto shown = [&watch = *link.sound] {
            return std::pair(watch.isSpeaking(), watch.isMuted());
        };
        const auto before = shown();
        link.sound->look(*found->second);
        hasChanged = hasChanged || shown() != before;
    }
    if (state_.talking != Talking::closed) {
        if (!ownSpeech_) ownSpeech_ = std::make_unique<SpeechWatch>(looksIn(timing_.speechHolds));
        ownSpeech_->look(own.isSending ? own.loudness : std::nullopt);
        const bool isSpeaking = ownSpeech_->isSpeaking();
        hasChanged = std::exchange(state_.isSpeaking, isSpeaking) != isSpeaking || hasChanged;
    }
    if (hasChanged) publish();
}

int VoiceRoom::looksIn(std::chrono::milliseconds time) const {
    return static_cast<int>(time / timing_.soundCheck);
}

std::optional<VoiceRoom::Departure> VoiceRoom::depart() {
    if (!state_.joinedGroupId || !session_) return std::nullopt;
    Departure departure{*state_.joinedGroupId, *session_, turn_};
    std::vector<CallPeer> connected;
    for (const auto& [peer, link] : links_)
        if (link.state == CallLinkState::connected) connected.push_back(peer);
    endRoom();
    for (const auto& peer : connected) record(peer, departure.groupId, now_());
    publish();
    return departure;
}

void VoiceRoom::endRoom() {
    turn_->withdraw();
    turn_.reset();
    state_.joinedGroupId.reset();
    session_.reset();
    links_.clear();
    reached_.clear();
    said_.clear();
    ownSpeech_.reset();
    heard_.clear();
    hereNumber_ = 0;
    isGatheringHere_ = false;
    isSayingHere_ = false;
    isHereOwed_ = false;
    state_.isSpeaking = false;
    state_.isSharingScreen = false;
}

void VoiceRoom::record(const CallPeer& peer, const std::string& groupId, Timestamp sentAt) {
    Timestamp& newest = hints_[groupId][peer];
    newest = std::max(newest, sentAt);
    if (!std::exchange(isWatchingRecord_, true)) watchRecord();
}

void VoiceRoom::trimRecord() {
    const Timestamp now = now_();
    const auto holds = static_cast<Timestamp>(timing_.recordHolds.count());
    for (auto& [groupId, peers] : hints_)
        std::erase_if(peers, [&](const auto& entry) {
            return now > entry.second && now - entry.second > holds;
        });
    std::erase_if(hints_, [](const auto& entry) { return entry.second.empty(); });
}

void VoiceRoom::watchRecord() {
    tasks_->after(timing_.recordCheck, [this] {
        std::lock_guard lock(mutex_);
        publish();
        isWatchingRecord_ = !hints_.empty();
        if (isWatchingRecord_) watchRecord();
    });
}

// Members

VoiceRoom::Members VoiceRoom::memberList(const std::string& groupId) {
    Members list;
    for (auto& member : service_->members(groupId, account_)) {
        const std::string id = member.id;
        list.emplace(id, std::move(member));
    }
    return list;
}

bool VoiceRoom::isMember(const std::string& accountId, const std::string& groupId) {
    {
        std::lock_guard lock(mutex_);
        auto group = members_.find(groupId);
        if (group != members_.end() && group->second.contains(accountId)) return true;
    }
    Members list;
    try {
        list = memberList(groupId);
    } catch (...) {
        return false;
    }
    const bool found = list.contains(accountId);
    std::lock_guard lock(mutex_);
    members_[groupId] = std::move(list);
    return found;
}

std::shared_ptr<RoomTurn> VoiceRoom::dropNonMembers(const std::string& groupId) {
    const Members& current = members_[groupId];
    if (auto hinted = hints_.find(groupId); hinted != hints_.end())
        std::erase_if(hinted->second,
                      [&](const auto& entry) { return !current.contains(entry.first.accountId); });
    std::shared_ptr<RoomTurn> removed;
    if (state_.joinedGroupId == groupId) {
        if (!current.contains(account_.id)) {
            removed = turn_;
            endRoom();
        } else {
            std::vector<CallPeer> leaving;
            for (const auto& [peer, link] : links_)
                if (!current.contains(peer.accountId)) leaving.push_back(peer);
            for (const auto& peer : leaving) part(peer);
        }
    }
    publish();
    return removed;
}

// Helpers

void VoiceRoom::send(const CallSignal& signal, const std::string& session,
                     const std::string& groupId) {
    const std::string content = signal.content(session);
    try {
        service_->sendGroupEvent(signal.kind(), content, {}, groupId, account_);
        {
            std::lock_guard lock(mutex_);
            if (session_ == session) saidAt_ = pauses_->now();
        }
        note("sent " + std::to_string(signal.kind()) + " as " + session + ", " +
             std::to_string(content.size()) + " bytes");
    } catch (const std::exception& error) {
        note("sending " + std::to_string(signal.kind()) + " failed: " + error.what());
        throw;
    }
}

void VoiceRoom::publish() {
    trimRecord();
    const auto chosen = choices_->state();
    std::vector<Participant> participants;
    for (const auto& [peer, link] : links_) {
        participants.push_back(participant(peer, state_.joinedGroupId, link.state));
        participants.back().isSharingScreen = link.screenIsOn;
        participants.back().isSpeaking = link.sound && link.sound->isSpeaking();
        participants.back().isMuted = link.sound && link.sound->isMuted();
        const auto heard = heard_.find(peer);
        participants.back().isDeafened = heard != heard_.end() && heard->second.isDeafened;
        participants.back().volume = chosen.volume(peer.accountId);
        const auto reached = reached_.find(peer);
        participants.back().isConnectingAgain =
            reached != reached_.end() &&
            (link.state == CallLinkState::connecting ||
             (link.state == CallLinkState::failed && reached->second.due));
    }
    std::sort(participants.begin(), participants.end(), inOrder);
    const auto watched = std::find_if(participants.begin(), participants.end(),
                                      [&](const auto& each) { return each.id == watchedScreen_; });
    state_.isWatchedScreenOn = watched != participants.end() && watched->isSharingScreen;
    if (watched != participants.end() &&
        (watched->isSharingScreen || watched->isConnectingAgain || isWatchHeld_))
        watched->isWatched = true;
    else if (watchedScreen_)
        endWatch();
    state_.watchedScreen = watchedScreen_;
    std::map<std::string, std::vector<Participant>> seen;
    for (const auto& [groupId, peers] : hints_) {
        if (peers.empty()) continue;
        auto& list = seen[groupId];
        for (const auto& [peer, sentAt] : peers)
            list.push_back(participant(peer, groupId, std::nullopt));
        std::sort(list.begin(), list.end(), inOrder);
    }
    state_.participants = std::move(participants);
    state_.connection = roomConnection(state_.participants);
    state_.seen = std::move(seen);
    state_.isOpeningRoom = state_.isJoining || isOpeningGuestRoom_;
    state_.isMuted = chosen.isMuted;
    state_.isDeafened = chosen.isDeafened;
    state_.talking = chosen.talking();
    listeners_->deliver(state_);
}

VoiceRoom::Participant VoiceRoom::participant(const CallPeer& peer,
                                              const std::optional<std::string>& groupId,
                                              std::optional<CallLinkState> link) const {
    Participant made{peer, std::nullopt, peer.accountId == account_.id, link};
    if (groupId) {
        if (auto group = members_.find(*groupId); group != members_.end())
            if (auto member = group->second.find(peer.accountId); member != group->second.end())
                made.name = member->second.displayName;
    }
    return made;
}

void VoiceRoom::note(const std::string& line) {
    std::lock_guard lock(logMutex_);
    if (log_) log_(line);
}

}  // namespace kannu
