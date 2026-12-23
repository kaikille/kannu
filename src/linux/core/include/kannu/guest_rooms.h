#pragma once

#include <chrono>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <set>
#include <string>
#include <vector>

#include "kannu/chat_service.h"
#include "kannu/guest_room.h"
#include "kannu/guest_room_call.h"
#include "kannu/models.h"

namespace kannu {

template <typename Value>
class Listeners;
class OneRoom;
class RoomTurn;
class Tasks;
class VoiceRoom;

// The guest rooms of one account's groups on this device: which group has one open, making one,
// joining it as a host and ending it. The room itself, with its rules, is the GuestRoomCall.
// src/docs/guest-rooms.md has the two events a group is told with; on the Mac it is
// GuestRoomsModel.swift.
class GuestRooms {
public:
    struct OpenRoom {
        GuestRoomCode code;
        std::string secret;
        Timestamp openedAt = 0;

        // What is handed to guests.
        std::string link() const { return GuestRoom::linkTo(code); }

        bool operator==(const OpenRoom&) const = default;
    };

    struct State {
        // By group, the guest room this device is in or on its way into, once the group was told
        // of it, or else its newest open one. Only a hint, as who is in a voice room is: a room
        // nobody closed stays listed until it is as old as the lifetime.
        std::map<std::string, OpenRoom> open;
        // The group whose guest room this device is in.
        std::optional<std::string> joinedGroupId;
        bool isWorking = false;

        bool operator==(const State&) const = default;
    };

    // Seconds since 1970, as a message's sentAt.
    using Clock = std::function<Timestamp()>;

    static constexpr std::chrono::seconds defaultLifetime{12 * 3600};
    // How often a room is looked at for whether its time is over.
    static constexpr std::chrono::minutes defaultAgeCheck{1};

    // Follows the groups' events and the room from here on. With a voice room, a device is in
    // one of the two at a time. An empty clock reads the system's.
    GuestRooms(Account account, std::shared_ptr<ChatService> service,
               std::shared_ptr<GuestRoomCall> room, std::shared_ptr<VoiceRoom> voice = nullptr,
               std::chrono::seconds lifetime = defaultLifetime, Clock now = {},
               std::chrono::milliseconds ageCheck = defaultAgeCheck);
    // Leaves the room it is in.
    ~GuestRooms();

    GuestRooms(const GuestRooms&) = delete;
    GuestRooms& operator=(const GuestRooms&) = delete;

    const Account& account() const { return account_; }
    const std::shared_ptr<GuestRoomCall>& room() const { return room_; }
    void setLog(std::function<void(const std::string&)> log);

    State state();
    // Every change of the state. The handler runs under the lock: it must not call this object.
    std::unique_ptr<Subscription> changes(std::function<void(const State&)> onChange);

    // Each blocks until the room and the service have answered, and throws Error. The last room
    // the person asked for, a voice room among them, is the one the device ends up in: make and
    // join return without the room once another was asked for, or this one was left.
    // Makes a guest room for the group, enters it as a host and tells the group.
    void make(const std::string& groupId) { making(groupId)(); }
    // Enters the group's open guest room as a host.
    void join(const std::string& groupId) { joining(groupId)(); }
    // Leaves the room. When this device can know that no other host is left in it, that ends the
    // room, and the group is told.
    void leave() { leaving()(); }
    // Ends the room for everyone in it and tells the group.
    void end() { ending()(); }

    // The same in two parts, for a caller that may not block and whose calls must count in their
    // order: the choice is taken at once, and what is returned, which must be run, blocks.
    [[nodiscard]] std::function<void()> making(const std::string& groupId);
    [[nodiscard]] std::function<void()> joining(const std::string& groupId);
    [[nodiscard]] std::function<void()> leaving() { return parting(false); }
    [[nodiscard]] std::function<void()> ending() { return parting(true); }

private:
    // The room this device is in or on its way into.
    struct Stay {
        std::shared_ptr<RoomTurn> turn;
        std::string groupId;
        GuestRoom room;
    };
    struct Working;

    void handle(const GroupEvent& event);
    // This device is in the group no more.
    void leaveWith(const std::string& groupId);
    bool isMember(const std::string& accountId, const std::string& groupId);
    void make(const std::string& groupId, const std::shared_ptr<RoomTurn>& turn);
    bool enter(const GuestRoom& entered, const std::string& groupId,
               const std::shared_ptr<RoomTurn>& turn, bool isMaker);
    std::function<void()> parting(bool endsRoom);
    // Leaves what was made or joined, or was being, before that turn. Does not wait for it.
    void giveWay(const RoomTurn& turn);
    void part(const Stay& stay, bool endsRoom);
    // For a room that gave way, whose person asked for another and waits for no error of this one.
    void partQuietly(const Stay& stay);
    void close(const GuestRoomCode& code, const std::string& groupId);
    void tell(const GuestRoomNotice& notice, const std::string& groupId);
    void left(const GuestRoom& room, GuestRoomCall::Ending ending);
    void note(const std::string& line);

    // Called with the lock held.
    std::shared_ptr<RoomTurn> ask(const std::string& groupId, std::optional<GuestRoomCode> code);
    bool isAsked(const std::string& groupId) const;
    // Clears the stay, whose room is then left without the lock.
    std::optional<Stay> takeStay();
    // Every room that is closed comes through here, and is left when this device is in it.
    void shut(const GuestRoomCode& code, const std::string& groupId);
    void announce(const OpenRoom& opened, const std::string& groupId);
    void publishOnceOver(const OpenRoom& room);
    std::chrono::seconds remaining(const OpenRoom& room) const;
    void publish();

    const Account account_;
    const std::shared_ptr<ChatService> service_;
    const std::shared_ptr<GuestRoomCall> room_;
    const std::shared_ptr<VoiceRoom> voice_;
    const std::chrono::seconds lifetime_;
    const Clock now_;
    const std::chrono::milliseconds ageCheck_;
    const std::shared_ptr<Listeners<State>> listeners_;
    const std::shared_ptr<OneRoom> oneRoom_;

    std::mutex logMutex_;
    std::function<void(const std::string&)> log_;

    std::mutex mutex_;
    State state_;
    // The newest make or join, its group and its room, which has no code until it is made.
    std::shared_ptr<RoomTurn> asked_;
    std::string askedGroupId_;
    std::optional<GuestRoomCode> askedCode_;
    std::optional<Stay> stay_;
    std::map<std::string, std::vector<OpenRoom>> announced_;
    std::map<std::string, std::set<GuestRoomCode>> closed_;
    std::map<std::string, std::set<std::string>> members_;
    // The groups this device is in no more.
    std::set<std::string> gone_;

    std::unique_ptr<Tasks> tasks_;
    std::unique_ptr<Subscription> events_;
};

}  // namespace kannu
