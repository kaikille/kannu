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
class Tasks;
class VoiceRoom;

// The guest rooms of one account's groups on this device: which group has one open, making one,
// joining it as a host and ending it. The room itself, with its rules, is the GuestRoomCall.
// src/docs/design.md has the two events a group is told with; GuestRoomsModel.swift on the Mac.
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
        // By group, its newest open guest room. Only a hint, as who is in a voice room is: a
        // room nobody closed stays listed until it is as old as the lifetime.
        std::map<std::string, OpenRoom> open;
        // The group whose guest room this device is in.
        std::optional<std::string> joinedGroupId;
        bool isWorking = false;

        bool operator==(const State&) const = default;
    };

    // Seconds since 1970, as a message's sentAt.
    using Clock = std::function<Timestamp()>;

    static constexpr std::chrono::seconds defaultLifetime{12 * 3600};

    // Follows the groups' events and the room from here on. With a voice room, a device is in
    // one of the two at a time. An empty clock reads the system's.
    GuestRooms(Account account, std::shared_ptr<ChatService> service,
               std::shared_ptr<GuestRoomCall> room, std::shared_ptr<VoiceRoom> voice = nullptr,
               std::chrono::seconds lifetime = defaultLifetime, Clock now = {});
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

    // Each blocks until the room and the service have answered, and throws Error.
    // Makes a guest room for the group, enters it as a host and tells the group.
    void make(const std::string& groupId);
    // Enters the group's open guest room as a host.
    void join(const std::string& groupId);
    // Leaves the room. When no other host is left in it, that ends the room, and the group is
    // told.
    void leave();
    // Ends the room for everyone in it and tells the group.
    void end();

private:
    void handle(const GroupEvent& event);
    bool isMember(const std::string& accountId, const std::string& groupId);
    bool enter(const GuestRoom& entered, const std::string& groupId);
    void close(const GuestRoomCode& code, const std::string& groupId);
    void tell(const GuestRoomNotice& notice, const std::string& groupId);
    void left(const GuestRoom& room, GuestRoomCall::Ending ending);
    void note(const std::string& line);

    // Called with the lock held.
    void announce(const OpenRoom& opened, const std::string& groupId);
    std::chrono::seconds remaining(const OpenRoom& room) const;
    void publish();

    const Account account_;
    const std::shared_ptr<ChatService> service_;
    const std::shared_ptr<GuestRoomCall> room_;
    const std::shared_ptr<VoiceRoom> voice_;
    const std::chrono::seconds lifetime_;
    const Clock now_;
    const std::shared_ptr<Listeners<State>> listeners_;

    std::mutex logMutex_;
    std::function<void(const std::string&)> log_;

    std::mutex mutex_;
    State state_;
    // The id of the room joinedGroupId names, so an ending of an earlier room leaves it be.
    std::optional<std::string> joinedRoomId_;
    std::map<std::string, std::vector<OpenRoom>> announced_;
    std::map<std::string, std::set<GuestRoomCode>> closed_;
    std::map<std::string, std::set<std::string>> members_;

    std::unique_ptr<Tasks> tasks_;
    std::unique_ptr<Subscription> events_;
};

}  // namespace kannu
