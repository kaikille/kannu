#pragma once

#include <QPointer>
#include <QTimer>

#include <chrono>
#include <functional>
#include <memory>
#include <optional>

#include "kannu/call_engine.h"
#include "kannu/chat_service.h"
#include "kannu/models/audio_devices_model.h"
#include "kannu/models/chat_list_model.h"
#include "kannu/models/conversation_model.h"
#include "kannu/models/group_models.h"
#include "kannu/models/guest_rooms_model.h"
#include "kannu/models/sign_in_model.h"
#include "kannu/models/sign_out_models.h"
#include "kannu/models/view_model.h"
#include "kannu/models/voice_room_model.h"

namespace kannu::models {

// What the app shows first: nothing yet, the welcome screen, the checks on an existing key, or
// the chats of the account on this device. It makes the model of every other screen.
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
    // The microphone and the speaker of both kinds of room. Null where the app gave none.
    Q_PROPERTY(kannu::models::AudioDevicesModel* audioDevices READ audioDevices CONSTANT)

public:
    using ServiceFactory = std::function<std::shared_ptr<ChatService>()>;
    using EngineFactory = std::function<std::shared_ptr<CallEngine>()>;
    using GuestRoomsFactory = std::function<std::shared_ptr<GuestRooms>(
        const Account&, std::shared_ptr<ChatService>, std::shared_ptr<VoiceRoom>)>;

    // Without makeEngine the session has no voice room, and without makeGuestRooms no guest
    // rooms. audioDevices outlives the session.
    explicit SessionModel(ServiceFactory makeService,
                          std::chrono::milliseconds setupPollInterval = std::chrono::seconds(1),
                          EngineFactory makeEngine = {}, GuestRoomsFactory makeGuestRooms = {},
                          AudioDevicesModel* audioDevices = nullptr, QObject* parent = nullptr);
    ~SessionModel() override;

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
    AudioDevicesModel* audioDevices() const { return audioDevices_; }
    const std::optional<Account>& account() const { return account_; }
    const std::shared_ptr<ChatService>& service() const { return service_; }

    Q_INVOKABLE void load();
    Q_INVOKABLE void createAccount();
    Q_INVOKABLE void signInWithKey(const QString& secretKey);
    // Leaves the account's chats and removes it from this device. It can take minutes.
    Q_INVOKABLE void signOut();
    Q_INVOKABLE void signOutWasRead();
    // Call when the app comes back to the front or the network returns.
    Q_INVOKABLE void becameActive();

    // The models of the other screens, for the account that is signed in; null before that.
    // The session owns them and keeps one of each kind: a call deletes the one it made before,
    // so a screen that closes stops following its chat.
    Q_INVOKABLE kannu::models::ChatListModel* chatList();
    Q_INVOKABLE kannu::models::ConversationModel* conversation(const QString& groupId);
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
    // The person closes the app though signing out is still under way. Nothing here ends it.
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

    static FirstAccount firstAccount(ChatService& service);
    void endSignIn();
    void reopen();
    void show(const FirstAccount& first);
    void showSignIn(const SignInProgress& progress);
    void enter(const Account& account);
    void leaveAccount(const SignOutResult& result);
    void showUnreadSignOut(const SignOutResult& unread);
    void forgetSignOut();
    void setSignOut(bool isUnfinished, const SignOutResult& result);
    void watchSetup();
    void followCall();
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
    AudioDevicesModel* audioDevices_ = nullptr;
    std::shared_ptr<ChatService> service_;
    bool isLoading_ = false;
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
    // What was read while the storage was closed.
    std::optional<SignOutResult> readSignOut_;
    QTimer setupWatch_;
    QPointer<ChatListModel> chatList_;
    QPointer<ConversationModel> conversation_;
    QPointer<NewGroupModel> newGroup_;
    QPointer<InviteModel> invite_;
    QPointer<SignOutModel> signOutQuestion_;
    QPointer<SecretKeyModel> secretKey_;
};

}  // namespace kannu::models
