#pragma once

#include <QVariantMap>

#include <functional>
#include <memory>

#include "kannu/chat_service.h"
#include "kannu/guest_rooms.h"
#include "kannu/models/room_calls.h"
#include "kannu/models/rows.h"
#include "kannu/models/view_model.h"

namespace kannu::models {

class GuestParticipantRows final : public Rows<GuestRoomCall::Participant> {
public:
    enum Role {
        DeviceKey = Qt::UserRole + 1,
        // Empty while the device's join has not arrived.
        Name,
        // Whether the device showed that it holds the room's key, as only members do.
        IsHost,
        Link,
        IsSilenced,
        // How loud the device is heard here, in percent.
        Volume,
    };

    using Rows::Rows;
    QVariant data(const QModelIndex& index, int role) const override;
    QHash<int, QByteArray> roleNames() const override;

private:
    std::string key(const GuestRoomCall::Participant& participant) const override {
        return participant.id;
    }
};

// The guest rooms of the account's groups on this device and the one it is in, as
// GuestRoomsModel and GuestRoomModel on the Mac. The rules are kannu_core's GuestRooms and
// GuestRoomCall.
class GuestRoomsModel final : public ViewModel {
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("The session makes it")
    // By group id, the link to the group's open guest room.
    Q_PROPERTY(QVariantMap links READ links NOTIFY linksChanged)
    // Empty while this device is in no guest room.
    Q_PROPERTY(QString joinedGroupId READ joinedGroupId NOTIFY joinedGroupIdChanged)
    // While a room is being made, joined, left or ended.
    Q_PROPERTY(bool isWorking READ isWorking NOTIFY isWorkingChanged)
    // Both as in the voice room, which follows the same choices of the person.
    Q_PROPERTY(bool isMuted READ isMuted NOTIFY isMutedChanged)
    Q_PROPERTY(bool isDeafened READ isDeafened NOTIFY isDeafenedChanged)
    Q_PROPERTY(KannuEnums::RoomConnection connection READ connection NOTIFY connectionChanged)
    // Whether the microphone's sound goes out. Closed while muted or deafened, whatever the key does.
    Q_PROPERTY(KannuEnums::Talking talking READ talking NOTIFY talkingChanged)
    // Whether leaving the joined room ends it for everyone in it, which the person is asked about
    // first.
    Q_PROPERTY(bool leavingEndsRoom READ leavingEndsRoom NOTIFY leavingEndsRoomChanged)
    // The other devices in the joined room.
    Q_PROPERTY(kannu::models::RowList* participants READ participants CONSTANT)

public:
    explicit GuestRoomsModel(std::shared_ptr<GuestRooms> rooms,
                             std::shared_ptr<RoomCalls> calls = std::make_shared<RoomCalls>(),
                             QObject* parent = nullptr);
    ~GuestRoomsModel() override;

    QVariantMap links() const { return links_; }
    QString joinedGroupId() const { return joinedGroupId_; }
    bool isWorking() const { return isWorking_; }
    bool isMuted() const { return isMuted_; }
    bool isDeafened() const { return isDeafened_; }
    KannuEnums::RoomConnection connection() const { return connection_; }
    KannuEnums::Talking talking() const { return talking_; }
    bool leavingEndsRoom() const { return roomEndsWithLeave_ && !joinedGroupId_.isEmpty(); }
    RowList* participants() { return &participants_; }
    const GuestParticipantRows& participantRows() const { return participants_; }
    const std::shared_ptr<GuestRooms>& rooms() const { return rooms_; }

    Q_INVOKABLE void make(const QString& groupId);
    Q_INVOKABLE void join(const QString& groupId);
    Q_INVOKABLE void leave();
    Q_INVOKABLE void end();
    // Unmuting ends a deafening too.
    Q_INVOKABLE void setMuted(bool muted);
    Q_INVOKABLE void setDeafened(bool deafened);
    // Puts a guest out of the room.
    Q_INVOKABLE void remove(const QString& deviceKey);
    // Stops every device playing a guest's sound, or lets it be heard again.
    Q_INVOKABLE void setSilenced(const QString& deviceKey, bool isSilenced);
    // How loud this person hears a device, in percent, for as long as it stays.
    Q_INVOKABLE void setVolume(const QString& deviceKey, int percent);

signals:
    void linksChanged();
    void joinedGroupIdChanged();
    void isWorkingChanged();
    void isMutedChanged();
    void isDeafenedChanged();
    void connectionChanged();
    void talkingChanged();
    void leavingEndsRoomChanged();

private:
    void install(const GuestRooms::State& state);
    void install(const GuestRoomCall::State& state);
    // Runs what the rooms returned for a choice they took at once.
    void run(std::function<void()> work);

    std::shared_ptr<GuestRooms> rooms_;
    const std::shared_ptr<RoomCalls> calls_;
    std::unique_ptr<Subscription> roomsChanges_;
    std::unique_ptr<Subscription> roomChanges_;
    QVariantMap links_;
    QString joinedGroupId_;
    bool isWorking_ = false;
    bool isMuted_ = false;
    bool isDeafened_ = false;
    KannuEnums::RoomConnection connection_ = KannuEnums::RoomConnection::Alone;
    KannuEnums::Talking talking_ = KannuEnums::Talking::Open;
    bool roomEndsWithLeave_ = false;
    GuestParticipantRows participants_;
};

}  // namespace kannu::models
