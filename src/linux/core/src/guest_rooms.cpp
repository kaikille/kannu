#include "kannu/guest_rooms.h"

#include <algorithm>
#include <future>
#include <utility>
#include <variant>

#include "kannu/guest_signal.h"
#include "kannu/listeners.h"
#include "kannu/voice_room.h"
#include "one_room.h"
#include "tasks.h"

namespace kannu {

namespace {

Timestamp systemNow() {
    return static_cast<Timestamp>(std::chrono::duration_cast<std::chrono::seconds>(
                                      std::chrono::system_clock::now().time_since_epoch())
                                      .count());
}

bool lists(const std::vector<GuestRooms::OpenRoom>& rooms, const GuestRoomCode& code) {
    return std::ranges::find(rooms, code, &GuestRooms::OpenRoom::code) != rooms.end();
}

}  // namespace

GuestRooms::GuestRooms(Account account, std::shared_ptr<ChatService> service,
                       std::shared_ptr<GuestRoomCall> room, std::shared_ptr<VoiceRoom> voice,
                       std::chrono::seconds lifetime, Clock now,
                       std::chrono::milliseconds ageCheck)
    : account_(std::move(account)),
      service_(std::move(service)),
      room_(std::move(room)),
      voice_(std::move(voice)),
      lifetime_(lifetime),
      now_(now ? std::move(now) : Clock(systemNow)),
      ageCheck_(ageCheck),
      listeners_(std::make_shared<Listeners<State>>()),
      oneRoom_(voice_ ? voice_->oneRoom() : std::make_shared<OneRoom>()),
      tasks_(std::make_unique<Tasks>()) {
    // A device is in one room at a time, a group's or a guest room.
    if (voice_) voice_->setBeforeJoining([this](const RoomTurn& turn) { giveWay(turn); });
    room_->setOnEnding([this](const GuestRoom& left, GuestRoomCall::Ending ending) {
        this->left(left, ending);
    });
    events_ = service_->groupEvents([this](const GroupEvent& event) { handle(event); });
}

GuestRooms::~GuestRooms() {
    events_.reset();
    if (voice_) voice_->setBeforeJoining({});
    room_->setOnEnding({});
    try {
        leave();
    } catch (...) {
    }
    tasks_->stop();
}

void GuestRooms::setLog(std::function<void(const std::string&)> log) {
    std::lock_guard lock(logMutex_);
    log_ = std::move(log);
}

GuestRooms::State GuestRooms::state() {
    std::lock_guard lock(mutex_);
    return state_;
}

std::unique_ptr<Subscription> GuestRooms::changes(std::function<void(const State&)> onChange) {
    return listeners_->add(std::move(onChange));
}

// Shows the rooms busy while the newest make or join works, and withdraws a turn that ends without
// a room.
struct GuestRooms::Working {
    GuestRooms& rooms;
    const std::shared_ptr<RoomTurn>& turn;

    ~Working() {
        std::lock_guard lock(rooms.mutex_);
        if (!rooms.stay_ || rooms.stay_->turn != turn) turn->withdraw();
        if (rooms.asked_ != turn) return;
        rooms.state_.isWorking = false;
        rooms.publish();
    }
};

std::shared_ptr<RoomTurn> GuestRooms::ask(const std::string& groupId,
                                          std::optional<GuestRoomCode> code) {
    asked_ = oneRoom_->ask();
    askedGroupId_ = groupId;
    askedCode_ = std::move(code);
    state_.isWorking = true;
    publish();
    return asked_;
}

// Whether the group's guest room is what was asked for last. It then stays so while this device is
// in it.
bool GuestRooms::isAsked(const std::string& groupId) const {
    return asked_ && asked_->stands() && askedGroupId_ == groupId;
}

std::function<void()> GuestRooms::making(const std::string& groupId) {
    std::lock_guard lock(mutex_);
    if (isAsked(groupId) && state_.isWorking) return [] {};
    return [this, groupId, turn = ask(groupId, std::nullopt)] { make(groupId, turn); };
}

void GuestRooms::make(const std::string& groupId, const std::shared_ptr<RoomTurn>& turn) {
    const Working working{*this, turn};
    const GuestRoom made = GuestRoom::make();
    if (!made.key || !enter(made, groupId, turn, true)) return;
    const OpenRoom opened{made.code, made.key->secretHex(), now_()};
    try {
        tell(GuestRoomNotice::open(opened.code, opened.secret), groupId);
    } catch (...) {
        bool isWanted = false;
        {
            std::lock_guard lock(mutex_);
            isWanted = turn->stands();
            if (stay_ && stay_->turn == turn) takeStay();
            publish();
        }
        room_->leave(*turn);
        if (isWanted) throw;
        return;
    }
    std::lock_guard lock(mutex_);
    announce(opened, groupId);
}

std::function<void()> GuestRooms::joining(const std::string& groupId) {
    std::lock_guard lock(mutex_);
    if (isAsked(groupId)) return [] {};
    // The list may still hold a room whose time ended while the computer slept.
    publish();
    const auto found = state_.open.find(groupId);
    if (found == state_.open.end()) return [] {};
    const OpenRoom opened = found->second;
    return [this, groupId, opened, turn = ask(groupId, opened.code)] {
        const Working working{*this, turn};
        const auto room = GuestRoom::open(opened.code, opened.secret);
        if (room) enter(*room, groupId, turn, false);
    };
}

bool GuestRooms::enter(const GuestRoom& entered, const std::string& groupId,
                       const std::shared_ptr<RoomTurn>& turn, bool isMaker) {
    if (voice_) voice_->giveWay(*turn);
    giveWay(*turn);
    {
        std::lock_guard lock(mutex_);
        // The room may have been closed since it was asked for.
        if (!turn->stands() || closed_[groupId].contains(entered.code)) return false;
        stay_ = Stay{turn, groupId, entered};
        askedCode_ = entered.code;
    }
    try {
        room_->join(entered, GuestRoomCall::Role::host, account_.displayName, turn,
                    isMaker);
    } catch (...) {
        std::lock_guard lock(mutex_);
        if (stay_ && stay_->turn == turn) takeStay();
        throw;
    }
    std::optional<Stay> unwanted;
    std::shared_ptr<void> parting;
    {
        std::lock_guard lock(mutex_);
        // Whoever took the stay leaves the room too.
        if (!stay_ || stay_->turn != turn) return false;
        if (turn->stands()) {
            state_.joinedGroupId = groupId;
            publish();
            return true;
        }
        unwanted = takeStay();
        parting = oneRoom_->parting();
    }
    partQuietly(*unwanted);
    return false;
}

std::optional<GuestRooms::Stay> GuestRooms::takeStay() {
    state_.joinedGroupId.reset();
    return std::exchange(stay_, std::nullopt);
}

std::function<void()> GuestRooms::parting(bool endsRoom) {
    std::lock_guard lock(mutex_);
    if (asked_) asked_->withdraw();
    state_.isWorking = false;
    auto stay = takeStay();
    publish();
    return [this, stay = std::move(stay), endsRoom] {
        if (stay) part(*stay, endsRoom);
        oneRoom_->waitForPartings();
    };
}

void GuestRooms::giveWay(const RoomTurn& turn) {
    std::lock_guard lock(mutex_);
    if (asked_ && asked_->isBefore(turn)) state_.isWorking = false;
    if (stay_ && stay_->turn->isBefore(turn))
        tasks_->spawn(
            [this, stay = *takeStay(), parting = oneRoom_->parting()] { partQuietly(stay); });
    publish();
}

void GuestRooms::part(const Stay& stay, bool endsRoom) {
    std::future<void> told;
    // Beside the room's last signal, which may wait 10 seconds for the guests' relays.
    const auto tellGroup = [&] {
        told = std::async(std::launch::async, [&] { close(stay.room.code, stay.groupId); });
    };
    if (endsRoom)
        room_->end(*stay.turn, tellGroup);
    else
        room_->leave(*stay.turn, tellGroup);
    if (told.valid()) told.get();
}

void GuestRooms::partQuietly(const Stay& stay) {
    try {
        part(stay, false);
    } catch (const std::exception& error) {
        note(std::string("telling the group the room closed failed: ") + error.what());
    }
}

void GuestRooms::close(const GuestRoomCode& code, const std::string& groupId) {
    {
        std::lock_guard lock(mutex_);
        shut(code, groupId);
    }
    tell(GuestRoomNotice::closed(code), groupId);
}

void GuestRooms::tell(const GuestRoomNotice& notice, const std::string& groupId) {
    service_->sendGroupEvent(notice.kind(), notice.content(), {}, groupId, account_);
}

// The room this device was in ended without its doing.
void GuestRooms::left(const GuestRoom& room, GuestRoomCall::Ending ending) {
    std::lock_guard lock(mutex_);
    const bool isHere = stay_ && stay_->room.id == room.id;
    if (ending == GuestRoomCall::Ending::ended) {
        std::set<std::string> groups;
        if (isHere) groups.insert(stay_->groupId);
        for (const auto& [groupId, rooms] : announced_)
            if (lists(rooms, room.code)) groups.insert(groupId);
        for (const auto& groupId : groups) shut(room.code, groupId);
    } else if (isHere) {
        takeStay();
        publish();
    }
}

// No device of the group answers under a closed room's code. This one may have come in again after
// the end that it hears of only now.
void GuestRooms::shut(const GuestRoomCode& code, const std::string& groupId) {
    closed_[groupId].insert(code);
    if (stay_ && stay_->groupId == groupId && stay_->room.code == code) {
        stay_->turn->withdraw();
        // Leaving waits for a relay, which neither the service's thread nor the lock does.
        tasks_->spawn([this, turn = takeStay()->turn, parting = oneRoom_->parting()] {
            room_->leave(*turn);
        });
    }
    publish();
}

// Events from the group

void GuestRooms::handle(const GroupEvent& event) {
    if (event.accountId != account_.id) return;
    const std::string& groupId = event.groupId;
    if (std::holds_alternative<GroupLeft>(event.payload)) return leaveWith(groupId);
    const auto* message = std::get_if<GroupMessage>(&event.payload);
    if (!message) {
        // A join or a change of the group: who is a member may have changed.
        std::lock_guard lock(mutex_);
        members_.erase(groupId);
        gone_.erase(groupId);
        return;
    }
    const auto notice = GuestRoomNotice::parse(message->kind, message->content);
    if (!notice || !isMember(message->senderId, groupId)) return;
    std::lock_guard lock(mutex_);
    if (notice->type == GuestRoomNotice::Type::open) {
        announce({notice->code, notice->secret, message->sentAt}, groupId);
        return;
    }
    shut(notice->code, groupId);
}

void GuestRooms::leaveWith(const std::string& groupId) {
    std::lock_guard lock(mutex_);
    gone_.insert(groupId);
    members_.erase(groupId);
    announced_.erase(groupId);
    closed_.erase(groupId);
    if (isAsked(groupId)) {
        asked_->withdraw();
        state_.isWorking = false;
    }
    // The room goes on for those still in it: the group can no longer be told of its end.
    if (stay_ && stay_->groupId == groupId)
        tasks_->spawn([this, turn = takeStay()->turn, parting = oneRoom_->parting()] {
            room_->leaveOnly(*turn);
        });
    publish();
}

bool GuestRooms::isMember(const std::string& accountId, const std::string& groupId) {
    {
        std::lock_guard lock(mutex_);
        auto found = members_.find(groupId);
        if (found != members_.end() && found->second.contains(accountId)) return true;
    }
    std::vector<GroupMember> list;
    try {
        list = service_->members(groupId, account_);
    } catch (...) {
        return false;
    }
    std::set<std::string> ids;
    for (const auto& member : list) ids.insert(member.id);
    const bool isMember = ids.contains(accountId);
    std::lock_guard lock(mutex_);
    members_[groupId] = std::move(ids);
    return isMember;
}

void GuestRooms::announce(const OpenRoom& opened, const std::string& groupId) {
    if (gone_.contains(groupId)) return;
    auto& rooms = announced_[groupId];
    if (lists(rooms, opened.code)) return;
    rooms.push_back(opened);
    publish();
    publishOnceOver(opened);
}

// Publishes when the room's time is over. Looks again and again until then: the wait's own clock
// stands still while the computer sleeps, and the one the time is counted on may be set.
void GuestRooms::publishOnceOver(const OpenRoom& room) {
    const auto left = remaining(room);
    if (left <= std::chrono::seconds::zero()) return publish();
    tasks_->after(std::min<std::chrono::milliseconds>(left, ageCheck_), [this, room] {
        std::lock_guard lock(mutex_);
        publishOnceOver(room);
    });
}

// How much longer the room is shown. Its time is the event's own: one further off than 68 years
// counts as that far, which overflows neither the sum nor a timer's clock.
std::chrono::seconds GuestRooms::remaining(const OpenRoom& room) const {
    constexpr Timestamp furthest = 0x7fffffff;
    const Timestamp now = now_();
    const bool isAhead = room.openedAt > now;
    const Timestamp apart = isAhead ? room.openedAt - now : now - room.openedAt;
    const std::chrono::seconds age(static_cast<std::int64_t>(std::min(apart, furthest)));
    return isAhead ? lifetime_ + age : lifetime_ - age;
}

void GuestRooms::publish() {
    std::map<std::string, OpenRoom> open;
    for (const auto& [groupId, rooms] : announced_) {
        const auto closed = closed_.find(groupId);
        const bool isHere = isAsked(groupId);
        const OpenRoom* shown = nullptr;
        for (const auto& room : rooms) {
            if (closed != closed_.end() && closed->second.contains(room.code)) continue;
            if (isHere ? room.code != askedCode_
                       : remaining(room) <= std::chrono::seconds::zero())
                continue;
            if (!shown || shown->openedAt < room.openedAt) shown = &room;
        }
        if (shown) open[groupId] = *shown;
    }
    state_.open = std::move(open);
    listeners_->deliver(state_);
    if (voice_) voice_->setIsOpeningGuestRoom(state_.isWorking);
}

void GuestRooms::note(const std::string& line) {
    std::lock_guard lock(logMutex_);
    if (log_) log_("guest rooms: " + line);
}

}  // namespace kannu
