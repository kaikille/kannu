#include "kannu/win/voice_room_model.h"

namespace kannu::win {

VoiceRoomModel::VoiceRoomModel(Dispatcher& dispatcher, Account account,
                               std::shared_ptr<ChatService> service,
                               std::shared_ptr<CallEngine> engine,
                               std::shared_ptr<RoomCalls> calls)
    : ViewModel(dispatcher),
      room_(std::make_shared<VoiceRoom>(std::move(account), std::move(service),
                                        std::move(engine))),
      calls_(std::move(calls)),
      canShareScreen_(room_->canShareScreen()) {
    changes_ = room_->changes([post = poster(), this](const VoiceRoom::State& state) {
        post([this, state] { install(state); });
    });
}

VoiceRoomModel::~VoiceRoomModel() {
    changes_.reset();
    screen_.show(nullptr);
    // The choice is taken here, since a join on its way holds the room too.
    auto leave = room_->leaving();
    dispatcher().background([room = std::move(room_), leave = std::move(leave)] {
        try {
            leave();
        } catch (const std::exception&) {
        }
    });
}

std::vector<VoiceRoom::Participant> VoiceRoomModel::seen(const std::string& groupId) const {
    const auto found = seen_.find(groupId);
    return found == seen_.end() ? std::vector<VoiceRoom::Participant>{} : found->second;
}

// Runs what the group's room returned for a choice, as GuestRoomsModel::run does.
void VoiceRoomModel::run(const std::string& groupId, std::function<void()> work) {
    clearError();
    inBackground(
        [room = room_, call = calls_->begin(), work = std::move(work)]() mutable {
            const auto running = std::exchange(call, nullptr);
            work();
        },
        [] {},
        [this, groupId](const Error& error) {
            errorGroupId_ = groupId;
            fail(error);
        });
}

void VoiceRoomModel::join(const std::string& groupId) {
    run(groupId, room_->joining(groupId));
}

void VoiceRoomModel::leave() {
    run(joinedGroupId_, room_->leaving());
}

// A share waits for the person to pick, so it is not among the calls that a closing app waits for.
void VoiceRoomModel::share(std::function<void()> work) {
    clearError();
    inBackground(std::move(work), [] {}, [this, groupId = joinedGroupId_](const Error& error) {
        errorGroupId_ = groupId;
        fail(error);
    });
}

void VoiceRoomModel::startScreenShare() {
    share([room = room_] { room->startScreenShare(); });
}

void VoiceRoomModel::stopScreenShare() {
    share([room = room_] { room->stopScreenShare(); });
}

// From the room's own state, since shareSettings_ follows it only after a turn of the app's thread.
void VoiceRoomModel::setShareQuality(ShareSettings::Quality quality) {
    auto settings = room_->state().shareSettings;
    settings.quality = quality;
    room_->setShareSettings(settings);
}

void VoiceRoomModel::setSharePriority(ShareSettings::Priority priority) {
    auto settings = room_->state().shareSettings;
    settings.priority = priority;
    room_->setShareSettings(settings);
}

void VoiceRoomModel::move(void (ScreenPlace::*how)()) {
    if (!watchedScreen_) return;
    const auto before = place_.now();
    (place_.*how)();
    if (place_.now() != before) changed();
}

void VoiceRoomModel::install(const VoiceRoom::State& state) {
    const std::string joined = state.joinedGroupId.value_or("");
    std::optional<Watched> watched;
    for (const auto& each : state.participants)
        if (each.isWatched) watched = Watched{each.name, each.isOwnAccount};
    // A screen that comes back does so on another link, so its pictures are asked for anew.
    const bool isAnotherScreen = state.watchedScreen != watchedScreen_ ||
                                 state.isWatchedScreenOn != isWatchedScreenOn_;
    const bool differs = joined != joinedGroupId_ || state.isOpeningRoom != isOpeningRoom_ ||
                         state.isMuted != isMuted_ || state.isDeafened != isDeafened_ ||
                         state.connection != connection_ || state.seen != seen_ ||
                         state.isSharingScreen != isSharingScreen_ ||
                         state.shareSettings != shareSettings_ || watched != watched_ ||
                         isAnotherScreen;
    joinedGroupId_ = joined;
    isOpeningRoom_ = state.isOpeningRoom;
    isMuted_ = state.isMuted;
    isDeafened_ = state.isDeafened;
    connection_ = state.connection;
    seen_ = state.seen;
    isSharingScreen_ = state.isSharingScreen;
    shareSettings_ = state.shareSettings;
    watchedScreen_ = state.watchedScreen;
    watched_ = watched;
    isWatchedScreenOn_ = state.isWatchedScreenOn;
    if (!watchedScreen_) place_.bringBack();
    if (isAnotherScreen)
        screen_.show(isWatchedScreenOn_
                         ? ScreenFeed::Reader([room = room_, peer = *watchedScreen_](auto onFrame) {
                               return room->screenFrames(peer, std::move(onFrame));
                           })
                         : ScreenFeed::Reader());
    participants_.replace(state.participants);
    const bool speaks = std::exchange(isSpeaking_, state.isSpeaking) != state.isSpeaking;
    const bool talks = std::exchange(talking_, state.talking) != state.talking;
    if (differs) changed();
    if (speaks) speakingChanged();
    if (talks) talkingChanged();
}

}  // namespace kannu::win
