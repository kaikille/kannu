#include "kannu/win/voice_room_model.h"

namespace kannu::win {

VoiceRoomModel::VoiceRoomModel(Dispatcher& dispatcher, Account account,
                               std::shared_ptr<ChatService> service,
                               std::shared_ptr<CallEngine> engine,
                               std::shared_ptr<RoomCalls> calls)
    : ViewModel(dispatcher),
      room_(std::make_shared<VoiceRoom>(std::move(account), std::move(service),
                                        std::move(engine))),
      calls_(std::move(calls)) {
    changes_ = room_->changes([post = poster(), this](const VoiceRoom::State& state) {
        post([this, state] { install(state); });
    });
}

VoiceRoomModel::~VoiceRoomModel() {
    changes_.reset();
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

void VoiceRoomModel::install(const VoiceRoom::State& state) {
    const std::string joined = state.joinedGroupId.value_or("");
    const bool differs = joined != joinedGroupId_ || state.isOpeningRoom != isOpeningRoom_ ||
                         state.isMuted != isMuted_ || state.isDeafened != isDeafened_ ||
                         state.connection != connection_ || state.seen != seen_;
    joinedGroupId_ = joined;
    isOpeningRoom_ = state.isOpeningRoom;
    isMuted_ = state.isMuted;
    isDeafened_ = state.isDeafened;
    connection_ = state.connection;
    seen_ = state.seen;
    participants_.replace(state.participants);
    const bool speaks = std::exchange(isSpeaking_, state.isSpeaking) != state.isSpeaking;
    const bool talks = std::exchange(talking_, state.talking) != state.talking;
    if (differs) changed();
    if (speaks) speakingChanged();
    if (talks) talkingChanged();
}

}  // namespace kannu::win
