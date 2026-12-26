#pragma once

#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "kannu/call_engine.h"
#include "kannu/chat_service.h"
#include "kannu/screen_place.h"
#include "kannu/voice_room.h"
#include "kannu/win/room_calls.h"
#include "kannu/win/rows.h"
#include "kannu/win/screen_feed.h"
#include "kannu/win/view_model.h"

namespace kannu::win {

using ParticipantRows = Rows<VoiceRoom::Participant, &VoiceRoom::Participant::id>;

// The account's voice rooms on this device, for every view that shows one, as VoiceRoomModel on
// Linux. The rules are kannu_core's VoiceRoom.
class VoiceRoomModel final : public ViewModel {
public:
    // Whose screen the person watches.
    struct Watched {
        std::optional<std::string> name;
        bool isOwnAccount = false;

        bool operator==(const Watched&) const = default;
    };

    // The session's calls to both kinds of room are counted in calls.
    VoiceRoomModel(Dispatcher& dispatcher, Account account, std::shared_ptr<ChatService> service,
                   std::shared_ptr<CallEngine> engine,
                   std::shared_ptr<RoomCalls> calls = std::make_shared<RoomCalls>());
    ~VoiceRoomModel() override;

    // Empty while this device is in no room.
    const std::string& joinedGroupId() const { return joinedGroupId_; }
    // While this room or a guest room is being made or joined, when no other can be.
    bool isOpeningRoom() const { return isOpeningRoom_; }
    // Both hold outside a room too, for the next one, and the second closes the microphone as well,
    // whatever the first says.
    bool isMuted() const { return isMuted_; }
    bool isDeafened() const { return isDeafened_; }
    // How the call is, over all the devices in the joined room.
    RoomConnection connection() const { return connection_; }
    // Whether the others hear the person at this device speak.
    bool isSpeaking() const { return isSpeaking_; }
    // Whether they hear that person at all, by isMuted, isDeafened and the push-to-talk
    // key.
    Talking talking() const { return talking_; }
    // Whether this computer has a way to share a screen at all.
    bool canShareScreen() const { return canShareScreen_; }
    bool isSharingScreen() const { return isSharingScreen_; }
    // What goes out of this device's screen, now and in later shares.
    const ShareSettings& shareSettings() const { return shareSettings_; }
    // The participant whose screen the person chose to watch, empty while they watch none.
    const std::optional<Watched>& watched() const { return watched_; }
    // Whether its pictures come. They stop while its device connects again, and for a moment once
    // its share is over.
    bool isWatchedScreenOn() const { return isWatchedScreenOn_; }
    ScreenFeed& screen() { return screen_; }
    // Where it is shown, whichever screen is watched.
    ScreenPlace::Place screenPlace() const { return place_.now(); }
    // The group whose room error() is about.
    const std::string& errorGroupId() const { return errorGroupId_; }
    // The other devices in the joined room.
    const ParticipantRows& participants() const { return participants_; }
    ParticipantRows& participants() { return participants_; }
    // The devices seen in a room of the group this device is not in.
    std::vector<VoiceRoom::Participant> seen(const std::string& groupId) const;

    void join(const std::string& groupId);
    void leave();
    // What the buttons and the shortcuts do, by how it stands at that moment, in a room or not.
    void switchMute() { room_->choices()->switchMute(); }
    void switchDeafen() { room_->choices()->switchDeafen(); }

    // Brings up Windows' picker; an error says when the person picked nothing.
    void startScreenShare();
    void stopScreenShare();
    void setShareQuality(ShareSettings::Quality quality);
    void setSharePriority(ShareSettings::Priority priority);
    // Watches a participant's screen, in place of another's, while it is shared.
    void watchScreen(const CallPeer& peer) { room_->watchScreen(peer); }
    void stopWatching() { room_->stopWatching(); }
    // Each moves the watched screen; nothing while none is watched.
    void showScreenInRoom() { move(&ScreenPlace::bringBack); }
    void showScreenInOwnWindow() { move(&ScreenPlace::moveOut); }
    // To the full screen, and from it back to where it was.
    void switchFullScreen() { move(&ScreenPlace::switchFullScreen); }

    // Apart from changed, since they come all through a call.
    Signal<> speakingChanged;
    Signal<> talkingChanged;

    // The room itself, which the guest rooms leave when a device joins one of them.
    const std::shared_ptr<VoiceRoom>& room() const { return room_; }

private:
    void install(const VoiceRoom::State& state);
    void run(const std::string& groupId, std::function<void()> work);
    void share(std::function<void()> work);
    void move(void (ScreenPlace::*how)());

    std::shared_ptr<VoiceRoom> room_;
    const std::shared_ptr<RoomCalls> calls_;
    std::unique_ptr<Subscription> changes_;
    std::string joinedGroupId_;
    std::string errorGroupId_;
    bool isOpeningRoom_ = false;
    bool isMuted_ = false;
    bool isDeafened_ = false;
    RoomConnection connection_ = RoomConnection::alone;
    bool isSpeaking_ = false;
    Talking talking_ = Talking::open;
    ParticipantRows participants_;
    std::map<std::string, std::vector<VoiceRoom::Participant>> seen_;
    const bool canShareScreen_;
    bool isSharingScreen_ = false;
    ShareSettings shareSettings_;
    std::optional<CallPeer> watchedScreen_;
    std::optional<Watched> watched_;
    bool isWatchedScreenOn_ = false;
    ScreenFeed screen_{poster()};
    ScreenPlace place_;
};

}  // namespace kannu::win
