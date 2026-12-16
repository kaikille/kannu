#pragma once

#include <QImage>
#include <QVariantMap>

#include <functional>
#include <memory>
#include <mutex>
#include <optional>

#include "kannu/call_engine.h"
#include "kannu/chat_service.h"
#include "kannu/models/rows.h"
#include "kannu/models/view_model.h"
#include "kannu/voice_room.h"

namespace kannu::models {

class ParticipantRows final : public Rows<VoiceRoom::Participant> {
public:
    enum Role {
        AccountId = Qt::UserRole + 1,
        SessionId,
        // Empty when the group's member list has no name for the account.
        Name,
        IsOwnAccount,
        Link,
        IsSharingScreen,
    };

    using Rows::Rows;
    QVariant data(const QModelIndex& index, int role) const override;
    QHash<int, QByteArray> roleNames() const override;

private:
    std::string key(const VoiceRoom::Participant& participant) const override {
        return participant.id.accountId + "/" + participant.id.sessionId;
    }
};

// The pictures of the screen the joined room shows, for a view to draw. They are read from the
// engine only while a view watches.
class ScreenFeed final : public QObject {
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("The voice room model makes it")

public:
    using Reader = std::function<std::unique_ptr<Subscription>(
        std::function<void(const ScreenFrame&)> onFrame)>;

    explicit ScreenFeed(QObject* parent = nullptr);
    ~ScreenFeed() override;

    // The newest picture, null before the first of the shown screen.
    QImage picture() const { return picture_; }
    void watch();
    void unwatch();
    // Where the pictures of the shown screen come from; null while none is shown.
    void show(Reader reader);

signals:
    void pictureChanged();

private:
    struct Inbox;

    void read();
    void take();

    Reader reader_;
    std::unique_ptr<Subscription> reading_;
    std::shared_ptr<Inbox> inbox_;
    int watchers_ = 0;
    QImage picture_;
};

// The account's voice rooms on this device, for every view that shows one, as VoiceRoomModel on
// the Mac. The rules are kannu_core's VoiceRoom.
class VoiceRoomModel final : public ViewModel {
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("The session makes it")
    // Empty while this device is in no room.
    Q_PROPERTY(QString joinedGroupId READ joinedGroupId NOTIFY joinedGroupIdChanged)
    Q_PROPERTY(bool isJoining READ isJoining NOTIFY isJoiningChanged)
    Q_PROPERTY(bool isMuted READ isMuted NOTIFY isMutedChanged)
    // The other devices in the joined room.
    Q_PROPERTY(kannu::models::RowList* participants READ participants CONSTANT)
    // By group id, the devices seen in a room this device is not in: a list of {name,
    // isOwnAccount}, name empty when the member list has none.
    Q_PROPERTY(QVariantMap seen READ seen NOTIFY seenChanged)
    Q_PROPERTY(bool canShareScreen READ canShareScreen CONSTANT)
    Q_PROPERTY(bool isSharingScreen READ isSharingScreen NOTIFY isSharingScreenChanged)
    // Whether the joined room shows a screen: the first participant's that shares one.
    Q_PROPERTY(bool showsScreen READ showsScreen NOTIFY showsScreenChanged)
    Q_PROPERTY(kannu::models::ScreenFeed* screen READ screen CONSTANT)

public:
    VoiceRoomModel(Account account, std::shared_ptr<ChatService> service,
                   std::shared_ptr<CallEngine> engine, QObject* parent = nullptr);
    ~VoiceRoomModel() override;

    QString joinedGroupId() const { return joinedGroupId_; }
    bool isJoining() const { return isJoining_; }
    bool isMuted() const { return isMuted_; }
    RowList* participants() { return &participants_; }
    const ParticipantRows& participantRows() const { return participants_; }
    QVariantMap seen() const { return seen_; }
    bool canShareScreen() const { return canShareScreen_; }
    bool isSharingScreen() const { return isSharingScreen_; }
    bool showsScreen() const { return shownScreen_.has_value(); }
    ScreenFeed* screen() { return &screen_; }
    const std::shared_ptr<VoiceRoom>& room() const { return room_; }

    Q_INVOKABLE void join(const QString& groupId);
    Q_INVOKABLE void leave();
    Q_INVOKABLE void setMuted(bool muted);
    // Brings up the desktop's picker; an error says when the person picked nothing.
    Q_INVOKABLE void startScreenShare();
    Q_INVOKABLE void stopScreenShare();

signals:
    void joinedGroupIdChanged();
    void isJoiningChanged();
    void isMutedChanged();
    void seenChanged();
    void isSharingScreenChanged();
    void showsScreenChanged();

private:
    void install(const VoiceRoom::State& state);

    std::shared_ptr<VoiceRoom> room_;
    std::unique_ptr<Subscription> changes_;
    QString joinedGroupId_;
    bool isJoining_ = false;
    bool isMuted_ = false;
    ParticipantRows participants_;
    QVariantMap seen_;
    const bool canShareScreen_;
    bool isSharingScreen_ = false;
    std::optional<CallPeer> shownScreen_;
    ScreenFeed screen_{this};
};

}  // namespace kannu::models
