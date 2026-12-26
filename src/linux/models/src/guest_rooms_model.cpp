#include "kannu/models/guest_rooms_model.h"

#include <QThreadPool>

#include "background.h"

namespace kannu::models {

QVariant GuestParticipantRows::data(const QModelIndex& index, int role) const {
    if (!index.isValid() || index.row() >= rowCount()) return {};
    const auto& participant = rows_[std::size_t(index.row())];
    switch (role) {
    case DeviceKey:
        return QString::fromStdString(participant.id);
    case Name:
        return QString::fromStdString(participant.name.value_or(""));
    case IsHost:
        return participant.isHost;
    case Link:
        return QVariant::fromValue(linkState(participant.link));
    case IsSilenced:
        return participant.isSilenced;
    case Volume:
        return participant.volume;
    }
    return {};
}

QHash<int, QByteArray> GuestParticipantRows::roleNames() const {
    return {{DeviceKey, "deviceKey"},
            {Name, "name"},
            {IsHost, "isHost"},
            {Link, "link"},
            {IsSilenced, "isSilenced"},
            {Volume, "volume"}};
}

GuestRoomsModel::GuestRoomsModel(std::shared_ptr<GuestRooms> rooms,
                                 std::shared_ptr<RoomCalls> calls, QObject* parent)
    : ViewModel(parent), rooms_(std::move(rooms)), calls_(std::move(calls)) {
    QPointer<QObject> guard(this);
    roomsChanges_ = rooms_->changes([this, guard](const GuestRooms::State& state) {
        post(guard, [this, state] { install(state); });
    });
    roomChanges_ = rooms_->room()->changes([this, guard](const GuestRoomCall::State& state) {
        post(guard, [this, state] { install(state); });
    });
}

GuestRoomsModel::~GuestRoomsModel() {
    roomsChanges_.reset();
    roomChanges_.reset();
    // Taken here, so that a make or a join still on its way comes to nothing. The leave waits to be
    // sent.
    auto leaving = rooms_->leaving();
    QThreadPool::globalInstance()->start(
        [leaving = std::move(leaving), rooms = std::move(rooms_)] {
            try {
                leaving();
            } catch (...) {
            }
        });
}

// Two jobs of the thread pool may start in either order, so the rooms take each choice here.
void GuestRoomsModel::run(std::function<void()> work) {
    inBackground(
        this,
        [rooms = rooms_, call = calls_->begin(), work = std::move(work)]() mutable {
            const auto running = std::exchange(call, nullptr);
            work();
        },
        [] {},
        [this](const Error& error) { fail(error); });
}

void GuestRoomsModel::make(const QString& groupId) { run(rooms_->making(groupId.toStdString())); }

void GuestRoomsModel::join(const QString& groupId) { run(rooms_->joining(groupId.toStdString())); }

void GuestRoomsModel::leave() { run(rooms_->leaving()); }

void GuestRoomsModel::end() { run(rooms_->ending()); }

void GuestRoomsModel::setMuted(bool muted) { rooms_->room()->choices()->setMuted(muted); }

void GuestRoomsModel::setDeafened(bool deafened) {
    rooms_->room()->choices()->setDeafened(deafened);
}

void GuestRoomsModel::remove(const QString& deviceKey) {
    run([call = rooms_->room(), device = deviceKey.toStdString()] { call->remove(device); });
}

void GuestRoomsModel::setSilenced(const QString& deviceKey, bool isSilenced) {
    run(rooms_->room()->silencing(isSilenced, deviceKey.toStdString()));
}

void GuestRoomsModel::setVolume(const QString& deviceKey, int percent) {
    rooms_->room()->setVolume(deviceKey.toStdString(), percent);
}

void GuestRoomsModel::install(const GuestRooms::State& state) {
    QVariantMap links;
    for (const auto& [groupId, open] : state.open)
        links.insert(QString::fromStdString(groupId), QString::fromStdString(open.link()));
    if (links != links_) {
        links_ = links;
        emit linksChanged();
    }
    const QString joined = QString::fromStdString(state.joinedGroupId.value_or(""));
    if (joined != joinedGroupId_) {
        joinedGroupId_ = joined;
        emit joinedGroupIdChanged();
        emit leavingEndsRoomChanged();
    }
    if (state.isWorking != isWorking_) {
        isWorking_ = state.isWorking;
        emit isWorkingChanged();
    }
}

void GuestRoomsModel::install(const GuestRoomCall::State& state) {
    if (state.isMuted != isMuted_) {
        isMuted_ = state.isMuted;
        emit isMutedChanged();
    }
    if (state.isDeafened != isDeafened_) {
        isDeafened_ = state.isDeafened;
        emit isDeafenedChanged();
    }
    if (const auto connection = KannuEnums::RoomConnection(state.connection);
        connection != connection_) {
        connection_ = connection;
        emit connectionChanged();
    }
    if (const auto talking = KannuEnums::Talking(state.talking); talking != talking_) {
        talking_ = talking;
        emit talkingChanged();
    }
    if (state.leavingEndsRoom != roomEndsWithLeave_) {
        roomEndsWithLeave_ = state.leavingEndsRoom;
        emit leavingEndsRoomChanged();
    }
    participants_.replace(state.participants);
}

}  // namespace kannu::models
