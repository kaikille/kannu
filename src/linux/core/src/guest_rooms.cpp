#include "kannu/guest_rooms.h"

#include <algorithm>
#include <variant>

#include "kannu/guest_signal.h"
#include "kannu/listeners.h"
#include "kannu/voice_room.h"
#include "tasks.h"

namespace kannu {

namespace {

Timestamp systemNow() {
    return static_cast<Timestamp>(std::chrono::duration_cast<std::chrono::seconds>(
                                      std::chrono::system_clock::now().time_since_epoch())
                                      .count());
}

}  // namespace

GuestRooms::GuestRooms(Account account, std::shared_ptr<ChatService> service,
                       std::shared_ptr<GuestRoomCall> room, std::shared_ptr<VoiceRoom> voice,
                       std::chrono::seconds lifetime, Clock now)
    : account_(std::move(account)),
      service_(std::move(service)),
      room_(std::move(room)),
      voice_(std::move(voice)),
      lifetime_(lifetime),
      now_(now ? std::move(now) : Clock(systemNow)),
      listeners_(std::make_shared<Listeners<State>>()),
      tasks_(std::make_unique<Tasks>()) {
    // A device is in one room at a time, a group's or a guest room.
    if (voice_)
        voice_->setBeforeJoining([this] {
            try {
                leave();
            } catch (const std::exception& error) {
                note(std::string("telling the group the room closed failed: ") + error.what());
            }
        });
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

namespace {

// Marks the rooms busy while one call works, so a second call does not start beside it.
struct Work {
    std::mutex& mutex;
    bool& isWorking;
    std::function<void()> publish;
    bool began = false;

    Work(std::mutex& mutex, bool& isWorking, std::function<void()> publish)
        : mutex(mutex), isWorking(isWorking), publish(std::move(publish)) {
        std::lock_guard lock(mutex);
        if (isWorking) return;
        isWorking = began = true;
        this->publish();
    }
    ~Work() {
        if (!began) return;
        std::lock_guard lock(mutex);
        isWorking = false;
        publish();
    }
};

}  // namespace

void GuestRooms::make(const std::string& groupId) {
    Work work(mutex_, state_.isWorking, [this] { publish(); });
    if (!work.began) return;
    const GuestRoom made = GuestRoom::make();
    if (!made.key || !enter(made, groupId)) return;
    const OpenRoom opened{made.code, made.key->secretHex(), now_()};
    try {
        tell(GuestRoomNotice::open(opened.code, opened.secret), groupId);
    } catch (...) {
        {
            std::lock_guard lock(mutex_);
            state_.joinedGroupId.reset();
            joinedRoomId_.reset();
            publish();
        }
        room_->leave();
        throw;
    }
    std::lock_guard lock(mutex_);
    announce(opened, groupId);
}

void GuestRooms::join(const std::string& groupId) {
    OpenRoom opened;
    {
        std::lock_guard lock(mutex_);
        auto found = state_.open.find(groupId);
        if (state_.joinedGroupId == groupId || found == state_.open.end()) return;
        opened = found->second;
    }
    Work work(mutex_, state_.isWorking, [this] { publish(); });
    if (!work.began) return;
    auto room = GuestRoom::open(opened.code, opened.secret);
    if (room) enter(*room, groupId);
}

void GuestRooms::leave() {
    std::string groupId;
    {
        std::lock_guard lock(mutex_);
        if (!state_.joinedGroupId) return;
        groupId = *state_.joinedGroupId;
    }
    const auto room = room_->state().room;
    if (!room) return;
    {
        std::lock_guard lock(mutex_);
        state_.joinedGroupId.reset();
        joinedRoomId_.reset();
        publish();
    }
    if (room_->leave()) close(room->code, groupId);
}

void GuestRooms::end() {
    std::string groupId;
    {
        std::lock_guard lock(mutex_);
        if (!state_.joinedGroupId) return;
        groupId = *state_.joinedGroupId;
    }
    const auto room = room_->state().room;
    if (!room) return;
    {
        std::lock_guard lock(mutex_);
        state_.joinedGroupId.reset();
        joinedRoomId_.reset();
        publish();
    }
    room_->end();
    close(room->code, groupId);
}

bool GuestRooms::enter(const GuestRoom& entered, const std::string& groupId) {
    if (voice_) voice_->leave();
    leave();
    room_->join(entered, GuestRoomCall::Role::host, account_.displayName);
    const auto room = room_->state().room;
    if (!room || room->id != entered.id) return false;
    std::lock_guard lock(mutex_);
    state_.joinedGroupId = groupId;
    joinedRoomId_ = entered.id;
    publish();
    return true;
}

void GuestRooms::close(const GuestRoomCode& code, const std::string& groupId) {
    {
        std::lock_guard lock(mutex_);
        closed_[groupId].insert(code);
        publish();
    }
    tell(GuestRoomNotice::closed(code), groupId);
}

void GuestRooms::tell(const GuestRoomNotice& notice, const std::string& groupId) {
    service_->sendGroupEvent(notice.kind(), notice.content(), {}, groupId, account_);
}

// The room this device was in ended without its doing.
void GuestRooms::left(const GuestRoom& room, GuestRoomCall::Ending ending) {
    std::lock_guard lock(mutex_);
    if (!state_.joinedGroupId || joinedRoomId_ != room.id) return;
    if (ending == GuestRoomCall::Ending::ended) closed_[*state_.joinedGroupId].insert(room.code);
    state_.joinedGroupId.reset();
    joinedRoomId_.reset();
    publish();
}

// Events from the group

void GuestRooms::handle(const GroupEvent& event) {
    if (event.accountId != account_.id) return;
    const std::string& groupId = event.groupId;
    const auto* message = std::get_if<GroupMessage>(&event.payload);
    if (!message) {
        // A join or a change of the group: who is a member may have changed.
        std::lock_guard lock(mutex_);
        members_.erase(groupId);
        return;
    }
    const auto notice = GuestRoomNotice::parse(message->kind, message->content);
    if (!notice || !isMember(message->senderId, groupId)) return;
    std::lock_guard lock(mutex_);
    if (notice->type == GuestRoomNotice::Type::open) {
        announce({notice->code, notice->secret, message->sentAt}, groupId);
        return;
    }
    closed_[groupId].insert(notice->code);
    publish();
    // No device of the group answers under a closed room's code.
    if (state_.joinedGroupId != groupId) return;
    const auto room = room_->state().room;
    if (!room || room->code != notice->code) return;
    state_.joinedGroupId.reset();
    joinedRoomId_.reset();
    publish();
    // Leaving waits for a relay, which the service's thread does not.
    tasks_->spawn([this] { room_->leave(); });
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
    auto& rooms = announced_[groupId];
    if (std::any_of(rooms.begin(), rooms.end(),
                    [&](const OpenRoom& room) { return room.code == opened.code; }))
        return;
    rooms.push_back(opened);
    publish();
    const auto wait = remaining(opened);
    if (wait <= std::chrono::seconds::zero()) return;
    tasks_->after(wait, [this] {
        std::lock_guard lock(mutex_);
        publish();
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
        const OpenRoom* newest = nullptr;
        for (const auto& room : rooms) {
            if (closed != closed_.end() && closed->second.contains(room.code)) continue;
            if (remaining(room) <= std::chrono::seconds::zero()) continue;
            if (!newest || newest->openedAt < room.openedAt) newest = &room;
        }
        if (newest) open[groupId] = *newest;
    }
    state_.open = std::move(open);
    listeners_->deliver(state_);
}

void GuestRooms::note(const std::string& line) {
    std::lock_guard lock(logMutex_);
    if (log_) log_("guest rooms: " + line);
}

}  // namespace kannu
