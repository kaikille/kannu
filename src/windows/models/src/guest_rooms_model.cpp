#include "kannu/win/guest_rooms_model.h"

#include <algorithm>

namespace kannu::win {

GuestRoomsModel::GuestRoomsModel(Dispatcher& dispatcher, std::shared_ptr<GuestRooms> rooms,
                                 std::shared_ptr<RoomCalls> calls)
    : ViewModel(dispatcher), rooms_(std::move(rooms)), calls_(std::move(calls)) {
    roomsChanges_ = rooms_->changes([post = poster(), this](const GuestRooms::State& state) {
        post([this, state] { install(state); });
    });
    roomChanges_ =
        rooms_->room()->changes([post = poster(), this](const GuestRoomCall::State& state) {
            post([this, state] { install(state); });
        });
}

GuestRoomsModel::~GuestRoomsModel() {
    roomsChanges_.reset();
    roomChanges_.reset();
    // The choice is taken here, since a join on its way holds the rooms too.
    auto leave = rooms_->leaving();
    dispatcher().background([rooms = std::move(rooms_), leave = std::move(leave)] {
        try {
            leave();
        } catch (const std::exception&) {
        }
    });
}

std::string GuestRoomsModel::link(const std::string& groupId) const {
    const auto found = links_.find(groupId);
    return found == links_.end() ? std::string() : found->second;
}

// Runs what the group's room returned for a choice it took at once, on the app's thread, since
// two jobs in the background may start in either order. What the last one failed with goes: it no
// longer says how things are.
void GuestRoomsModel::run(const std::string& groupId, std::function<void()> work) {
    clearError();
    inBackground(
        [rooms = rooms_, call = calls_->begin(), work = std::move(work)]() mutable {
            const auto running = std::exchange(call, nullptr);
            work();
        },
        [] {},
        [this, groupId](const Error& error) {
            errorGroupId_ = groupId;
            fail(error);
        });
}

void GuestRoomsModel::make(const std::string& groupId) {
    run(groupId, rooms_->making(groupId));
}

void GuestRoomsModel::join(const std::string& groupId) {
    run(groupId, rooms_->joining(groupId));
}

void GuestRoomsModel::leave() {
    run(joinedGroupId_, rooms_->leaving());
}

void GuestRoomsModel::end() {
    run(joinedGroupId_, rooms_->ending());
}

void GuestRoomsModel::remove(const std::string& deviceKey) {
    run(joinedGroupId_, [room = rooms_->room(), deviceKey] { room->remove(deviceKey); });
}

void GuestRoomsModel::setSilenced(const std::string& deviceKey, bool isSilenced) {
    run(joinedGroupId_, rooms_->room()->silencing(isSilenced, deviceKey));
}

int GuestRoomsModel::volume(const std::string& deviceKey) const {
    const auto present = rooms_->room()->state().participants;
    const auto found = std::ranges::find(present, deviceKey, &GuestRoomCall::Participant::id);
    return found == present.end() ? CallChoices::normalVolume : found->volume;
}

void GuestRoomsModel::setVolume(const std::string& deviceKey, int percent) {
    rooms_->room()->setVolume(deviceKey, percent);
}

void GuestRoomsModel::install(const GuestRooms::State& state) {
    std::map<std::string, std::string> links;
    for (const auto& [groupId, open] : state.open) links.emplace(groupId, open.link());
    const std::string joined = state.joinedGroupId.value_or("");
    if (links == links_ && joined == joinedGroupId_) return;
    links_ = std::move(links);
    joinedGroupId_ = joined;
    changed();
}

void GuestRoomsModel::install(const GuestRoomCall::State& state) {
    const bool differs =
        state.isMuted != isMuted_ || state.isDeafened != isDeafened_ ||
        state.connection != connection_ || state.leavingEndsRoom != roomEndsWithLeave_;
    isMuted_ = state.isMuted;
    isDeafened_ = state.isDeafened;
    connection_ = state.connection;
    roomEndsWithLeave_ = state.leavingEndsRoom;
    participants_.replace(state.participants);
    const bool talks = std::exchange(talking_, state.talking) != state.talking;
    if (differs) changed();
    if (talks) talkingChanged();
}

}  // namespace kannu::win
