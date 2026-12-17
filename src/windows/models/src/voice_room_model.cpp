#include "kannu/win/voice_room_model.h"

namespace kannu::win {

VoiceRoomModel::VoiceRoomModel(Dispatcher& dispatcher, Account account,
                               std::shared_ptr<ChatService> service,
                               std::shared_ptr<CallEngine> engine)
    : ViewModel(dispatcher),
      room_(std::make_shared<VoiceRoom>(std::move(account), std::move(service),
                                        std::move(engine))) {
    changes_ = room_->changes([post = poster(), this](const VoiceRoom::State& state) {
        post([this, state] { install(state); });
    });
}

VoiceRoomModel::~VoiceRoomModel() {
    changes_.reset();
    // The room leaves when it goes, which waits for the leave to be sent.
    dispatcher().background([room = std::move(room_)] {});
}

std::vector<VoiceRoom::Participant> VoiceRoomModel::seen(const std::string& groupId) const {
    const auto found = seen_.find(groupId);
    return found == seen_.end() ? std::vector<VoiceRoom::Participant>{} : found->second;
}

void VoiceRoomModel::join(const std::string& groupId) {
    inBackground([room = room_, groupId] { room->join(groupId); }, [] {},
                 [this](const Error& error) { fail(error); });
}

void VoiceRoomModel::leave() {
    inBackground([room = room_] { room->leave(); }, [] {},
                 [this](const Error& error) { fail(error); });
}

void VoiceRoomModel::setMuted(bool muted) {
    inBackground([room = room_, muted] { room->setMuted(muted); }, [] {},
                 [this](const Error& error) { fail(error); });
}

void VoiceRoomModel::install(const VoiceRoom::State& state) {
    const std::string joined = state.joinedGroupId.value_or("");
    const bool differs = joined != joinedGroupId_ || state.isJoining != isJoining_ ||
                         state.isMuted != isMuted_ || state.seen != seen_;
    joinedGroupId_ = joined;
    isJoining_ = state.isJoining;
    isMuted_ = state.isMuted;
    seen_ = state.seen;
    participants_.replace(state.participants);
    if (differs) changed();
}

}  // namespace kannu::win
