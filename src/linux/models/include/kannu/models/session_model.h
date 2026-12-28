#pragma once

#include <QPointer>
#include <QTimer>

#include <chrono>
#include <functional>
#include <memory>
#include <optional>

#include "kannu/call_engine.h"
#include "kannu/call_log.h"
#include "kannu/chat_service.h"
#include "kannu/models/audio_devices_model.h"
#include "kannu/models/call_choices_model.h"
#include "kannu/models/chat_list_model.h"
#include "kannu/models/connection_model.h"
#include "kannu/models/conversation_model.h"
#include "kannu/models/group_models.h"
#include "kannu/models/guest_rooms_model.h"
#include "kannu/models/location_map_model.h"
#include "kannu/models/location_shares_model.h"
#include "kannu/models/sign_in_model.h"
#include "kannu/models/sign_out_models.h"
#include "kannu/models/view_model.h"
#include "kannu/models/voice_room_model.h"

namespace kannu::models {

// What the app shows first: nothing yet, the chats of the account on this device, the checks on an
// existing key, or the welcome screen. A device with no account gets a new key as the app starts.
// It makes the model of every other screen.
class SessionModel final : public ViewModel {
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("The app makes it")
    Q_PROPERTY(KannuEnums::Phase phase READ phase NOTIFY phaseChanged)
    // Why the storage could not be opened, while the phase is Unavailable.
    Q_PROPERTY(KannuEnums::ErrorCode unavailableError READ unavailableError NOTIFY phaseChanged)
    Q_PROPERTY(QString unavailableDetail READ unavailableDetail NOTIFY phaseChanged)
    Q_PROPERTY(kannu::models::SignInModel* signIn READ signIn NOTIFY phaseChanged)
    Q_PROPERTY(QString accountId READ accountId NOTIFY phaseChanged)
    Q_PROPERTY(QString npub READ npub NOTIFY phaseChanged)
    Q_PROPERTY(QString displayName READ displayName NOTIFY phaseChanged)
    // None once the account's relay lists and KeyPackage are published.
    Q_PROPERTY(KannuEnums::SetupState pendingSetup READ pendingSetup NOTIFY pendingSetupChanged)
    Q_PROPERTY(bool isWorking READ isWorking NOTIFY isWorkingChanged)
    // True when an earlier sign-out stopped before the account was gone, until signOutWasRead.
    Q_PROPERTY(bool isSignOutUnfinished READ isSignOutUnfinished NOTIFY signOutChanged)
    // Whether signOutNotice holds what signing out could not do, until signOutWasRead.
    Q_PROPERTY(bool hasSignOutNotice READ hasSignOutNotice NOTIFY signOutChanged)
    Q_PROPERTY(kannu::models::SignOutNotice signOutNotice READ signOutNotice NOTIFY signOutChanged)
    // Whose secret key the clipboard holds, which it may lose once Kannu closes.
    Q_PROPERTY(KannuEnums::CopiedKey copiedKey READ copiedKey NOTIFY copiedKeyChanged)
    // Whether the last sign-out left that copy as the only one Kannu has, until signOutWasRead.
    Q_PROPERTY(bool isKeyOnlyCopied READ isKeyOnlyCopied NOTIFY signOutChanged)
    // Where Kannu keeps its data, for a person who has to delete it by hand.
    Q_PROPERTY(QString storageFolder READ storageFolder CONSTANT)
    // The account's voice rooms, for as long as it is signed in. Null without an engine.
    Q_PROPERTY(kannu::models::VoiceRoomModel* voiceRoom READ voiceRoom NOTIFY phaseChanged)
    // The guest rooms of the account's groups, for as long as it is signed in. Null without the
    // factory, and without an engine for the voice room.
    Q_PROPERTY(kannu::models::GuestRoomsModel* guestRooms READ guestRooms NOTIFY phaseChanged)
    // Who shares their location with the account's groups, for as long as it is signed in. Null
    // without setMap.
    Q_PROPERTY(kannu::models::LocationSharesModel* locations READ locations NOTIFY phaseChanged)
    // For as long as an account is signed in, and null otherwise.
    Q_PROPERTY(kannu::models::ConnectionModel* connection READ connection NOTIFY phaseChanged)
    // The microphone and the speaker of both kinds of room. Null where the app gave none.
    Q_PROPERTY(kannu::models::AudioDevicesModel* audioDevices READ audioDevices CONSTANT)
    // The person's choices for the sound of both kinds of room. Null where the app gave none.
    Q_PROPERTY(kannu::models::CallChoicesModel* callChoices READ callChoices CONSTANT)

public:
    using ServiceFactory = std::function<std::shared_ptr<ChatService>()>;
    using EngineFactory = std::function<std::shared_ptr<CallEngine>()>;
    using GuestRoomsFactory = std::function<std::shared_ptr<GuestRooms>(
        const Account&, std::shared_ptr<ChatService>, std::shared_ptr<VoiceRoom>)>;
    using SharesFactory = std::function<std::unique_ptr<LocationShares>(
        const Account&, std::shared_ptr<ChatService>)>;

    // Without makeEngine the session has no voice room, and without makeGuestRooms no guest
    // rooms. audioDevices and callChoices outlive the session. Without callLog the voice room keeps
    // no log.
    explicit SessionModel(ServiceFactory makeService,
                          std::chrono::milliseconds setupPollInterval = std::chrono::seconds(1),
                          EngineFactory makeEngine = {}, GuestRoomsFactory makeGuestRooms = {},
                          AudioDevicesModel* audioDevices = nullptr,
                          CallChoicesModel* callChoices = nullptr,
                          std::shared_ptr<CallLog> callLog = {},
                          std::chrono::milliseconds connectionInterval = ConnectionWatch::interval,
                          std::chrono::milliseconds closingLimit = std::chrono::seconds(5),
                          QObject* parent = nullptr);
    ~SessionModel() override;

    // Gives the chats a map. Call before load. The pictures outlive the session.
    void setMap(SharesFactory makeShares, MapPictures* pictures);

    KannuEnums::Phase phase() const { return phase_; }
    KannuEnums::ErrorCode unavailableError() const { return unavailableError_; }
    QString unavailableDetail() const { return unavailableDetail_; }
    SignInModel* signIn() const { return signIn_; }
    QString accountId() const;
    QString npub() const;
    QString displayName() const;
    KannuEnums::SetupState pendingSetup() const { return pendingSetup_; }
    bool isWorking() const { return isWorking_; }
    bool isSignOutUnfinished() const { return isSignOutUnfinished_; }
    bool hasSignOutNotice() const { return signOutNotice_.has_value(); }
    SignOutNotice signOutNotice() const {
        return SignOutNotice(signOutNotice_.value_or(SignOutResult()));
    }
    KannuEnums::CopiedKey copiedKey() const;
    bool isKeyOnlyCopied() const { return signedOutId_ && copiedSecret_->accountId(); }
    QString storageFolder() const;
    VoiceRoomModel* voiceRoom() const { return voiceRoom_; }
    GuestRoomsModel* guestRooms() const { return guestRooms_; }
    LocationSharesModel* locations() const { return locations_; }
    ConnectionModel* connection() const { return connection_; }
    AudioDevicesModel* audioDevices() const { return audioDevices_; }
    CallChoicesModel* callChoices() const { return callChoices_; }
    const std::optional<Account>& account() const { return account_; }
    const std::shared_ptr<ChatService>& service() const { return service_; }

    Q_INVOKABLE void load();
    Q_INVOKABLE void createAccount();
    Q_INVOKABLE void signInWithKey(const QString& secretKey);
    // Leaves the account's chats and removes it from this device, then goes on with a new key. It
    // can take minutes.
    Q_INVOKABLE void signOut();
    // Call when the window is to close once signing out has ended: no new key is made then.
    Q_INVOKABLE void closeOnceSignedOut();
    // Signs out, then goes on to the sign-in with the key signOutQuestion accepted.
    Q_INVOKABLE void useOtherKey();
    Q_INVOKABLE void signOutWasRead();
    // Call as the window closes. Leaves the room this device is in, stores the drafts and waits for
    // the messages on their way. False when there is nothing to wait for; else finished comes, or
    // endWanted once that took too long.
    Q_INVOKABLE bool finish();
    // Call when the app comes back to the front or the network returns.
    Q_INVOKABLE void becameActive();

    // The models of the other screens, for the account that is signed in; null before that.
    // The session owns them and keeps one of each kind: a call deletes the one it made before,
    // so a screen that closes stops following its chat.
    Q_INVOKABLE kannu::models::ChatListModel* chatList();
    Q_INVOKABLE kannu::models::ConversationModel* conversation(const QString& groupId);
    // Null without setMap too. The map is open from here on.
    Q_INVOKABLE kannu::models::LocationMapModel* map(const QString& groupId);
    Q_INVOKABLE kannu::models::NewGroupModel* newGroup();
    Q_INVOKABLE kannu::models::InviteModel* invite(const QString& groupId);
    Q_INVOKABLE kannu::models::SignOutModel* signOutQuestion();
    Q_INVOKABLE kannu::models::SecretKeyModel* secretKey();

signals:
    void phaseChanged();
    void pendingSetupChanged();
    void isWorkingChanged();
    void signOutChanged();
    void copiedKeyChanged();
    void finished();
    // The app is to end at once: the person closes it though signing out is still under way, or
    // finish took too long. Nothing here ends it.
    void endWanted();

private:
    struct FirstAccount {
        std::optional<Account> account;
        std::optional<SignInProgress> pending;
    };
    struct Loaded {
        std::shared_ptr<ChatService> service;
        FirstAccount first;
        std::optional<SignOutResult> unreadSignOut;
    };

    // Tries again until the deadline while another Kannu, such as one that is closing, holds the
    // storage.
    void open(std::chrono::steady_clock::time_point deadline);
    std::chrono::milliseconds storageRetry() const;
    static FirstAccount firstAccount(ChatService& service);
    void endSignIn();
    void reopen();
    void show(const FirstAccount& first);
    void showSignIn(const SignInProgress& progress);
    void enter(const Account& account);
    void signOutFor(std::shared_ptr<const std::string> otherKey);
    // Signs in with the other key, or with a new one, once the person has read what a sign-out has
    // to tell.
    void signInUnasked();
    void leaveAccount(const SignOutResult& result);
    void showUnreadSignOut(const SignOutResult& unread, bool isGone);
    void forgetSignOut();
    void setSignOut(bool isUnfinished, const SignOutResult& result);
    void watchSetup();
    void followCall();
    void makeLocations();
    // The picked devices, the choices and the log, each of which names people.
    void forgetCalls();
    bool isInRoom() const;
    std::function<void()> leavingRooms() const;
    void setPhase(KannuEnums::Phase phase);
    void setWorking(bool working);
    template <typename Work, typename Done>
    void work(Work body, Done done, std::function<void()> failed = {});

    ServiceFactory makeService_;
    EngineFactory makeEngine_;
    const std::shared_ptr<RoomCalls> roomCalls_ = std::make_shared<RoomCalls>();
    VoiceRoomModel* voiceRoom_ = nullptr;
    GuestRoomsFactory makeGuestRooms_;
    GuestRoomsModel* guestRooms_ = nullptr;
    SharesFactory makeShares_;
    MapPictures* pictures_ = nullptr;
    LocationSharesModel* locations_ = nullptr;
    const std::chrono::milliseconds connectionInterval_;
    ConnectionModel* connection_ = nullptr;
    const std::chrono::milliseconds closingLimit_;
    // How much finish still waits for.
    int unfinished_ = 0;
    AudioDevicesModel* const audioDevices_;
    CallChoicesModel* const callChoices_;
    const std::shared_ptr<CallLog> callLog_;
    std::shared_ptr<ChatService> service_;
    bool isLoading_ = false;
    bool isStarting_ = true;
    // Whether a storage with no account gets a new key by itself: the one the app starts with, and
    // the one after a sign-out.
    bool makesKey_ = true;
    KannuEnums::Phase phase_ = KannuEnums::Phase::Loading;
    KannuEnums::ErrorCode unavailableError_ = KannuEnums::ErrorCode::None;
    QString unavailableDetail_;
    SignInModel* signIn_ = nullptr;
    std::optional<Account> account_;
    KannuEnums::SetupState pendingSetup_ = KannuEnums::SetupState::None;
    bool isWorking_ = false;
    bool isSignOutUnfinished_ = false;
    std::optional<SignOutResult> signOutNotice_;
    // The account that was signed out of, until that was read.
    std::optional<std::string> signedOutId_;
    CopiedSecret* copiedSecret_;
    // What to sign in with once the account is gone. It waits for what the sign-out has to tell.
    std::shared_ptr<const std::string> otherKey_;
    // What was read while the storage was closed.
    std::optional<SignOutResult> readSignOut_;
    QTimer setupWatch_;
    QPointer<ChatListModel> chatList_;
    QPointer<ConversationModel> conversation_;
    QPointer<LocationMapModel> map_;
    QPointer<NewGroupModel> newGroup_;
    QPointer<InviteModel> invite_;
    QPointer<SignOutModel> signOutQuestion_;
    QPointer<SecretKeyModel> secretKey_;
};

}  // namespace kannu::models
