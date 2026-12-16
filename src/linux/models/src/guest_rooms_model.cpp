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
    }
    return {};
}

QHash<int, QByteArray> GuestParticipantRows::roleNames() const {
    return {{DeviceKey, "deviceKey"},
            {Name, "name"},
            {IsHost, "isHost"},
            {Link, "link"},
            {IsSilenced, "isSilenced"}};
}

GuestRoomsModel::GuestRoomsModel(std::shared_ptr<GuestRooms> rooms, QObject* parent)
    : ViewModel(parent), rooms_(std::move(rooms)) {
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
    // The rooms leave when they go, which waits for the leave to be sent.
    QThreadPool::globalInstance()->start([rooms = std::move(rooms_)] {});
}

template <typename Work>
void GuestRoomsModel::run(Work work) {
    inBackground(
        this, [rooms = rooms_, work = std::move(work)] { work(*rooms); }, [] {},
        [this](const Error& error) { fail(error); });
}

void GuestRoomsModel::make(const QString& groupId) {
    run([groupId = groupId.toStdString()](GuestRooms& rooms) { rooms.make(groupId); });
}

void GuestRoomsModel::join(const QString& groupId) {
    run([groupId = groupId.toStdString()](GuestRooms& rooms) { rooms.join(groupId); });
}

void GuestRoomsModel::leave() {
    run([](GuestRooms& rooms) { rooms.leave(); });
}

void GuestRoomsModel::end() {
    run([](GuestRooms& rooms) { rooms.end(); });
}

void GuestRoomsModel::setMuted(bool muted) {
    run([muted](GuestRooms& rooms) { rooms.room()->setMuted(muted); });
}

void GuestRoomsModel::remove(const QString& deviceKey) {
    run([device = deviceKey.toStdString()](GuestRooms& rooms) { rooms.room()->remove(device); });
}

void GuestRoomsModel::setSilenced(const QString& deviceKey, bool isSilenced) {
    run([device = deviceKey.toStdString(), isSilenced](GuestRooms& rooms) {
        rooms.room()->setSilenced(isSilenced, device);
    });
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
    participants_.replace(state.participants);
}

}  // namespace kannu::models
