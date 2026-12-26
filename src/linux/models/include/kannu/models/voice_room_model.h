#pragma once

#include <QImage>
#include <QVariantMap>

#include <functional>
#include <memory>
#include <mutex>
#include <optional>

#include "kannu/call_engine.h"
#include "kannu/chat_service.h"
#include "kannu/models/room_calls.h"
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
        IsShown,
        // Whether the link was there before and may come back by itself.
        IsConnectingAgain,
        IsSpeaking,
        // Whether the device sends no sound. A muted Mac, phone or guest is not told.
        IsMuted,
        // Whether its person hears nobody and nobody hears them.
        IsDeafened,
        // How loud the account is heard here, in percent.
        Volume,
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
    // Empty before the first picture of the shown screen.
    Q_PROPERTY(QSizeF pictureSize READ pictureSize NOTIFY pictureSizeChanged)

public:
    using Reader = std::function<std::unique_ptr<Subscription>(
        std::function<void(const ScreenFrame&)> onFrame)>;

    explicit ScreenFeed(QObject* parent = nullptr);
    ~ScreenFeed() override;

    // The newest picture, null before the first of the shown screen.
    QImage picture() const { return picture_; }
    QSizeF pictureSize() const { return picture_.size(); }
    void watch();
    void unwatch();
    // Where the pictures of the shown screen come from; null while none is shown.
    void show(Reader reader);

signals:
    void pictureChanged();
    void pictureSizeChanged();

private:
    struct Inbox;

    void read();
    void take();
    void setPicture(QImage picture);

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
    // Whether this room or a guest room is being made or joined: every Join button is off then.
    Q_PROPERTY(bool isOpeningRoom READ isOpeningRoom NOTIFY isOpeningRoomChanged)
    // Both hold outside a room too, for the next one, and the second closes the microphone as well,
    // whatever the first says.
    Q_PROPERTY(bool isMuted READ isMuted NOTIFY isMutedChanged)
    Q_PROPERTY(bool isDeafened READ isDeafened NOTIFY isDeafenedChanged)
    Q_PROPERTY(KannuEnums::RoomConnection connection READ connection NOTIFY connectionChanged)
    // Whether the others hear this person speak.
    Q_PROPERTY(bool isSpeaking READ isSpeaking NOTIFY isSpeakingChanged)
    // Whether the microphone's sound goes out. Closed while muted or deafened, whatever the key does.
    Q_PROPERTY(KannuEnums::Talking talking READ talking NOTIFY talkingChanged)
    // The other devices in the joined room.
    Q_PROPERTY(kannu::models::RowList* participants READ participants CONSTANT)
    // The same devices as a list of {name, isOwnAccount}, name empty when the member list has none.
    Q_PROPERTY(QVariantList others READ others NOTIFY othersChanged)
    // By group id, such a list of the devices seen in a room this device is not in.
    Q_PROPERTY(QVariantMap seen READ seen NOTIFY seenChanged)
    Q_PROPERTY(bool canShareScreen READ canShareScreen CONSTANT)
    Q_PROPERTY(bool isSharingScreen READ isSharingScreen NOTIFY isSharingScreenChanged)
    // What goes out of this device's screen, now and in later shares.
    Q_PROPERTY(KannuEnums::ShareQuality shareQuality READ shareQuality NOTIFY shareSettingsChanged)
    Q_PROPERTY(
        KannuEnums::SharePriority sharePriority READ sharePriority NOTIFY shareSettingsChanged)
    // Whether the joined room shows a screen: the picked one, else the first participant's.
    Q_PROPERTY(bool showsScreen READ showsScreen NOTIFY showsScreenChanged)
    // Whether more than one participant shares a screen, so there is one to pick.
    Q_PROPERTY(bool canPickScreen READ canPickScreen NOTIFY canPickScreenChanged)
    // Whose screen that is, as {name, isOwnAccount}; empty while none is shown.
    Q_PROPERTY(QVariantMap shownParticipant READ shownParticipant NOTIFY shownParticipantChanged)
    Q_PROPERTY(kannu::models::ScreenFeed* screen READ screen CONSTANT)

public:
    VoiceRoomModel(Account account, std::shared_ptr<ChatService> service,
                   std::shared_ptr<CallEngine> engine,
                   std::shared_ptr<RoomCalls> calls = std::make_shared<RoomCalls>(),
                   QObject* parent = nullptr);
    ~VoiceRoomModel() override;

    QString joinedGroupId() const { return joinedGroupId_; }
    bool isJoining() const { return isJoining_; }
    bool isOpeningRoom() const { return isOpeningRoom_; }
    bool isMuted() const { return isMuted_; }
    bool isDeafened() const { return isDeafened_; }
    KannuEnums::RoomConnection connection() const { return connection_; }
    bool isSpeaking() const { return isSpeaking_; }
    KannuEnums::Talking talking() const { return talking_; }
    RowList* participants() { return &participants_; }
    const ParticipantRows& participantRows() const { return participants_; }
    QVariantList others() const { return others_; }
    QVariantMap seen() const { return seen_; }
    bool canShareScreen() const { return canShareScreen_; }
    bool isSharingScreen() const { return isSharingScreen_; }
    KannuEnums::ShareQuality shareQuality() const {
        return KannuEnums::ShareQuality(shareSettings_.quality);
    }
    KannuEnums::SharePriority sharePriority() const {
        return KannuEnums::SharePriority(shareSettings_.priority);
    }
    bool showsScreen() const { return shownScreen_.has_value(); }
    bool canPickScreen() const { return canPickScreen_; }
    QVariantMap shownParticipant() const { return shownParticipant_; }
    ScreenFeed* screen() { return &screen_; }
    const std::shared_ptr<VoiceRoom>& room() const { return room_; }

    Q_INVOKABLE void join(const QString& groupId);
    Q_INVOKABLE void leave();
    // Unmuting ends a deafening too.
    Q_INVOKABLE void setMuted(bool muted);
    Q_INVOKABLE void setDeafened(bool deafened);
    // What the keys do.
    Q_INVOKABLE void switchMute() { room_->choices()->switchMute(); }
    Q_INVOKABLE void switchDeafen() { room_->choices()->switchDeafen(); }
    // Brings up the desktop's picker; an error says when the person picked nothing.
    Q_INVOKABLE void startScreenShare();
    Q_INVOKABLE void stopScreenShare();
    Q_INVOKABLE void setShareQuality(KannuEnums::ShareQuality quality);
    Q_INVOKABLE void setSharePriority(KannuEnums::SharePriority priority);
    // Shows a participant's screen while it is shared.
    Q_INVOKABLE void showScreen(const QString& accountId, const QString& sessionId);

signals:
    void joinedGroupIdChanged();
    void isJoiningChanged();
    void isOpeningRoomChanged();
    void isMutedChanged();
    void isDeafenedChanged();
    void connectionChanged();
    void isSpeakingChanged();
    void talkingChanged();
    void othersChanged();
    void seenChanged();
    void isSharingScreenChanged();
    void shareSettingsChanged();
    void showsScreenChanged();
    void canPickScreenChanged();
    void shownParticipantChanged();

private:
    void install(const VoiceRoom::State& state);
    // Runs what the room returned for a choice it took at once.
    void run(std::function<void()> work);

    std::shared_ptr<VoiceRoom> room_;
    const std::shared_ptr<RoomCalls> calls_;
    std::unique_ptr<Subscription> changes_;
    QString joinedGroupId_;
    bool isJoining_ = false;
    bool isOpeningRoom_ = false;
    bool isMuted_ = false;
    bool isDeafened_ = false;
    KannuEnums::RoomConnection connection_ = KannuEnums::RoomConnection::Alone;
    bool isSpeaking_ = false;
    KannuEnums::Talking talking_ = KannuEnums::Talking::Open;
    ParticipantRows participants_;
    QVariantList others_;
    QVariantMap seen_;
    const bool canShareScreen_;
    bool isSharingScreen_ = false;
    ShareSettings shareSettings_;
    std::optional<CallPeer> shownScreen_;
    bool canPickScreen_ = false;
    QVariantMap shownParticipant_;
    ScreenFeed screen_{this};
};

}  // namespace kannu::models
