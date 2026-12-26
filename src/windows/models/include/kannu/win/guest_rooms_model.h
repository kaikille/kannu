#pragma once

#include <functional>
#include <map>
#include <memory>
#include <string>

#include "kannu/guest_room_call.h"
#include "kannu/guest_rooms.h"
#include "kannu/win/room_calls.h"
#include "kannu/win/rows.h"
#include "kannu/win/view_model.h"

namespace kannu::win {

using GuestParticipantRows = Rows<GuestRoomCall::Participant, &GuestRoomCall::Participant::id>;

// The account's guest rooms on this device, for every view that shows one, as GuestRoomsModel
// on Linux. The rules are kannu_core's GuestRooms and GuestRoomCall.
class GuestRoomsModel final : public ViewModel {
public:
    // The session's calls to both kinds of room are counted in calls.
    GuestRoomsModel(Dispatcher& dispatcher, std::shared_ptr<GuestRooms> rooms,
                    std::shared_ptr<RoomCalls> calls = std::make_shared<RoomCalls>());
    ~GuestRoomsModel() override;

    // The link to the group's open guest room, empty without one.
    std::string link(const std::string& groupId) const;
    // Empty while this device is in no guest room.
    const std::string& joinedGroupId() const { return joinedGroupId_; }
    // The group whose room error() is about.
    const std::string& errorGroupId() const { return errorGroupId_; }
    // Both hold outside a room too, for the next one, and the second closes the microphone as well,
    // whatever the first says.
    bool isMuted() const { return isMuted_; }
    bool isDeafened() const { return isDeafened_; }
    // How the call is, over all the devices in the joined room.
    RoomConnection connection() const { return connection_; }
    // Whether the others hear the person at this device, by isMuted, isDeafened and the push-to-talk
    // key.
    Talking talking() const { return talking_; }
    // Whether leaving the joined room ends it for everyone in it, which the person is asked about
    // first.
    bool leavingEndsRoom() const { return roomEndsWithLeave_ && !joinedGroupId_.empty(); }
    // The other devices in the joined room.
    const GuestParticipantRows& participants() const { return participants_; }
    GuestParticipantRows& participants() { return participants_; }
    // How loud a device is played, in percent, as it was set last, which its row learns of only
    // later.
    int volume(const std::string& deviceKey) const;

    void make(const std::string& groupId);
    void join(const std::string& groupId);
    void leave();
    void end();
    // What the buttons do, by how it stands at that moment.
    void switchMute() { rooms_->room()->choices()->switchMute(); }
    void switchDeafen() { rooms_->room()->choices()->switchDeafen(); }
    // Puts a guest out of the room.
    void remove(const std::string& deviceKey);
    // Stops every device playing a guest's sound, or lets it be heard again.
    void setSilenced(const std::string& deviceKey, bool isSilenced);
    // For this device alone and for the stay.
    void setVolume(const std::string& deviceKey, int percent);

    // Apart from changed, since it comes all through a call.
    Signal<> talkingChanged;

    const std::shared_ptr<GuestRooms>& rooms() const { return rooms_; }

private:
    void install(const GuestRooms::State& state);
    void install(const GuestRoomCall::State& state);
    void run(const std::string& groupId, std::function<void()> work);

    std::shared_ptr<GuestRooms> rooms_;
    const std::shared_ptr<RoomCalls> calls_;
    std::unique_ptr<Subscription> roomsChanges_;
    std::unique_ptr<Subscription> roomChanges_;
    std::map<std::string, std::string> links_;
    std::string joinedGroupId_;
    std::string errorGroupId_;
    bool isMuted_ = false;
    bool isDeafened_ = false;
    RoomConnection connection_ = RoomConnection::alone;
    Talking talking_ = Talking::open;
    bool roomEndsWithLeave_ = false;
    GuestParticipantRows participants_;
};

}  // namespace kannu::win
