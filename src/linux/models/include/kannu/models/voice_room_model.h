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
#include "kannu/screen_place.h"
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
        // Whether this device watches the screen it shares.
        IsWatched,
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

// The pictures of the screen the person watches, for a view to draw. They are read from the
// engine only while a view watches.
class ScreenFeed final : public QObject {
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("The voice room model makes it")
    // Empty while no picture of the watched screen has come.
    Q_PROPERTY(QSizeF pictureSize READ pictureSize NOTIFY pictureSizeChanged)

public:
    using Reader = std::function<std::unique_ptr<Subscription>(
        std::function<void(const ScreenFrame&)> onFrame)>;

    explicit ScreenFeed(QObject* parent = nullptr);
    ~ScreenFeed() override;

    // The newest picture, null while none of the watched screen has come.
    QImage picture() const { return picture_; }
    QSizeF pictureSize() const { return picture_.size(); }
    void watch();
    void unwatch();
    // Where the pictures of the watched screen come from; null while none come.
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
    // Whether the person watches a participant's screen, which they chose to.
    Q_PROPERTY(bool isWatching READ isWatching NOTIFY isWatchingChanged)
    // Whether its pictures come. They stop while its device connects again, and for a moment once
    // its share is over.
    Q_PROPERTY(bool isWatchedScreenOn READ isWatchedScreenOn NOTIFY isWatchedScreenOnChanged)
    // Whose screen that is, as {name, isOwnAccount}; empty while none is watched.
    Q_PROPERTY(
        QVariantMap watchedParticipant READ watchedParticipant NOTIFY watchedParticipantChanged)
    Q_PROPERTY(kannu::models::ScreenFeed* screen READ screen CONSTANT)
    // Where it is shown, whichever screen is watched.
    Q_PROPERTY(KannuEnums::ScreenPlace screenPlace READ screenPlace NOTIFY screenPlaceChanged)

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
    bool isWatching() const { return watchedScreen_.has_value(); }
    bool isWatchedScreenOn() const { return isWatchedScreenOn_; }
    QVariantMap watchedParticipant() const { return watchedParticipant_; }
    ScreenFeed* screen() { return &screen_; }
    KannuEnums::ScreenPlace screenPlace() const { return KannuEnums::ScreenPlace(place_.now()); }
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
    // Watches a participant's screen, in place of another's, while it is shared.
    Q_INVOKABLE void watchScreen(const QString& accountId, const QString& sessionId);
    Q_INVOKABLE void stopWatching() { room_->stopWatching(); }
    // Each moves the watched screen; nothing while none is watched.
    Q_INVOKABLE void showScreenInRoom();
    Q_INVOKABLE void showScreenInOwnWindow();
    // To the full screen, and from it back to where it was.
    Q_INVOKABLE void switchFullScreen();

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
    void isWatchingChanged();
    void isWatchedScreenOnChanged();
    void watchedParticipantChanged();
    void screenPlaceChanged();

private:
    void install(const VoiceRoom::State& state);
    void move(void (ScreenPlace::*how)());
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
    std::optional<CallPeer> watchedScreen_;
    bool isWatchedScreenOn_ = false;
    QVariantMap watchedParticipant_;
    ScreenFeed screen_{this};
    ScreenPlace place_;
};

}  // namespace kannu::models
