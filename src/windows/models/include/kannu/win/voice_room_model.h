#pragma once

#include <map>
#include <memory>
#include <string>
#include <vector>

#include "kannu/call_engine.h"
#include "kannu/chat_service.h"
#include "kannu/voice_room.h"
#include "kannu/win/rows.h"
#include "kannu/win/view_model.h"

namespace kannu::win {

using ParticipantRows = Rows<VoiceRoom::Participant, &VoiceRoom::Participant::id>;

// The account's voice rooms on this device, for every view that shows one, as VoiceRoomModel on
// Linux. The rules are kannu_core's VoiceRoom. Sharing a screen is not built here yet.
class VoiceRoomModel final : public ViewModel {
public:
    VoiceRoomModel(Dispatcher& dispatcher, Account account, std::shared_ptr<ChatService> service,
                   std::shared_ptr<CallEngine> engine);
    ~VoiceRoomModel() override;

    // Empty while this device is in no room.
    const std::string& joinedGroupId() const { return joinedGroupId_; }
    bool isJoining() const { return isJoining_; }
    bool isMuted() const { return isMuted_; }
    // The other devices in the joined room.
    const ParticipantRows& participants() const { return participants_; }
    ParticipantRows& participants() { return participants_; }
    // The devices seen in a room of the group this device is not in.
    std::vector<VoiceRoom::Participant> seen(const std::string& groupId) const;

    void join(const std::string& groupId);
    void leave();
    void setMuted(bool muted);

private:
    void install(const VoiceRoom::State& state);

    std::shared_ptr<VoiceRoom> room_;
    std::unique_ptr<Subscription> changes_;
    std::string joinedGroupId_;
    bool isJoining_ = false;
    bool isMuted_ = false;
    ParticipantRows participants_;
    std::map<std::string, std::vector<VoiceRoom::Participant>> seen_;
};

}  // namespace kannu::win
