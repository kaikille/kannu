#include "kannu/models/session_model.h"

#include "background.h"
#include "kannu/models/chat_list_model.h"
#include "kannu/models/conversation_model.h"
#include "kannu/models/group_models.h"

namespace kannu::models {

namespace {

KannuEnums::SetupState setupState(AccountSetupState state) {
    using State = KannuEnums::SetupState;
    switch (state) {
    case AccountSetupState::initializing:
        return State::Initializing;
    case AccountSetupState::localReady:
        return State::LocalReady;
    case AccountSetupState::publishing:
        return State::Publishing;
    case AccountSetupState::networkReady:
        return State::NetworkReady;
    case AccountSetupState::recoveryRequired:
        break;
    }
    return State::RecoveryRequired;
}

void close(ChatService& service) {
    try {
        service.close();
    } catch (const std::exception&) {
        // Opening the storage again says what is wrong with it.
    }
}

}  // namespace

SessionModel::SessionModel(ServiceFactory makeService,
                           std::chrono::milliseconds setupPollInterval, EngineFactory makeEngine,
                           GuestRoomsFactory makeGuestRooms, AudioDevicesModel* audioDevices,
                           QObject* parent)
    : ViewModel(parent),
      makeService_(std::move(makeService)),
      makeEngine_(std::move(makeEngine)),
      makeGuestRooms_(std::move(makeGuestRooms)),
      audioDevices_(audioDevices) {
    setupWatch_.setSingleShot(true);
    setupWatch_.setInterval(setupPollInterval);
    connect(&setupWatch_, &QTimer::timeout, this, &SessionModel::watchSetup);
}

SessionModel::~SessionModel() = default;

QString SessionModel::accountId() const {
    return account_ ? QString::fromStdString(account_->id) : QString();
}

QString SessionModel::npub() const {
    return account_ ? QString::fromStdString(account_->npub) : QString();
}

QString SessionModel::displayName() const {
    return account_ ? QString::fromStdString(account_->displayName) : QString();
}

void SessionModel::load() {
    if (service_ || isLoading_) return;
    isLoading_ = true;
    inBackground(
        this,
        [make = makeService_] {
            Loaded loaded{.service = make(), .first = {}, .unreadSignOut = {}};
            try {
                loaded.service->start();
                loaded.first = firstAccount(*loaded.service);
                loaded.unreadSignOut = loaded.service->unreadSignOut();
            } catch (...) {
                // An open service holds the storage's lock, and the next try would find it busy.
                close(*loaded.service);
                throw;
            }
            return loaded;
        },
        [this](Loaded loaded) {
            isLoading_ = false;
            service_ = std::move(loaded.service);
            show(loaded.first);
            if (loaded.unreadSignOut) showUnreadSignOut(*loaded.unreadSignOut);
        },
        [this](const Error& error) {
            isLoading_ = false;
            unavailableError_ = errorCode(error.code());
            unavailableDetail_ = unavailableError_ == KannuEnums::ErrorCode::Other
                                     ? QString::fromUtf8(error.what())
                                     : QString();
            setPhase(KannuEnums::Phase::Unavailable);
        });
}

void SessionModel::createAccount() {
    work([service = service_] { return service->createAccount(); },
         [this](Account account) { enter(account); });
}

void SessionModel::signInWithKey(const QString& secretKey) {
    work([service = service_, key = secretKey.toStdString()] { return service->beginSignIn(key); },
         [this](SignInProgress progress) { showSignIn(progress); });
}

void SessionModel::signOut() {
    if (phase_ != KannuEnums::Phase::Ready || isWorking_) return;
    // The screens go before their models, since a group made meanwhile would be neither left nor
    // named.
    setPhase(KannuEnums::Phase::SigningOut);
    const auto drop = [](auto& slot) {
        if (slot) slot->deleteLater();
        slot.clear();
    };
    drop(chatList_);
    drop(conversation_);
    drop(newGroup_);
    drop(invite_);
    drop(signOutQuestion_);
    drop(secretKey_);
    setSignOut(false, {});

    const auto leaveRooms = [voice = voiceRoom_ ? voiceRoom_->room() : nullptr,
                             guests = guestRooms_ ? guestRooms_->rooms() : nullptr] {
        try {
            if (guests) guests->leave();
            if (voice) voice->leave();
        } catch (const Error&) {
            // The account goes also when the others could not be told.
        }
    };
    work(
        [service = service_, account = *account_, leaveRooms] {
            leaveRooms();
            const SignOutResult result = service->signOut(account);
            // Also a room whose join was on its way when the account went.
            leaveRooms();
            return result;
        },
        [this](SignOutResult result) { leaveAccount(result); },
        [this] { setPhase(KannuEnums::Phase::Ready); });
}

void SessionModel::leaveAccount(const SignOutResult& result) {
    setSignOut(false, result);
    setupWatch_.stop();
    pendingSetup_ = KannuEnums::SetupState::None;
    emit pendingSetupChanged();
    if (voiceRoom_) voiceRoom_->deleteLater();
    voiceRoom_ = nullptr;
    if (guestRooms_) guestRooms_->deleteLater();
    guestRooms_ = nullptr;
    followCall();
    if (audioDevices_) audioDevices_->forget();
    account_.reset();
    emit phaseChanged();
    // Opening the storage again erases what is left of the account in it.
    inBackground(
        this, [service = std::exchange(service_, nullptr)] { close(*service); },
        [this] { load(); }, [this](const Error&) { load(); });
}

// Says what an earlier sign-out left behind, also one that ended with the app.
void SessionModel::showUnreadSignOut(const SignOutResult& unread) {
    const bool isUnfinished = phase_ == KannuEnums::Phase::Ready && !unread.isRemoved;
    setSignOut(isUnfinished, phase_ == KannuEnums::Phase::Welcome ? unread : SignOutResult());
    if (!isUnfinished && !signOutNotice_) signOutWasRead();
}

void SessionModel::setSignOut(bool isUnfinished, const SignOutResult& result) {
    isSignOutUnfinished_ = isUnfinished;
    signOutNotice_.reset();
    if (!result.isComplete()) signOutNotice_ = SignOutNotice(result);
    emit signOutChanged();
}

void SessionModel::signOutWasRead() {
    setSignOut(false, {});
    if (!service_) return;
    inBackground(
        this, [service = service_] { service->signOutWasRead(); }, [] {}, [](const Error&) {});
}

void SessionModel::becameActive() {
    if (!service_) return;
    inBackground(
        this, [service = service_] { service->connectivityRestored(); }, [] {},
        [](const Error&) {});
}

namespace {

template <typename Model>
Model* replace(QPointer<Model>& slot, Model* next) {
    if (slot) slot->deleteLater();
    slot = next;
    return next;
}

}  // namespace

ChatListModel* SessionModel::chatList() {
    if (phase_ != KannuEnums::Phase::Ready) return nullptr;
    return replace(chatList_, new ChatListModel(*account_, service_, std::chrono::seconds(1), this));
}

ConversationModel* SessionModel::conversation(const QString& groupId) {
    if (phase_ != KannuEnums::Phase::Ready || groupId.isEmpty()) return nullptr;
    return replace(conversation_, new ConversationModel(*account_, groupId.toStdString(), service_,
                                                        std::chrono::seconds(1), this));
}

NewGroupModel* SessionModel::newGroup() {
    if (phase_ != KannuEnums::Phase::Ready) return nullptr;
    return replace(newGroup_, new NewGroupModel(*account_, service_, this));
}

InviteModel* SessionModel::invite(const QString& groupId) {
    if (phase_ != KannuEnums::Phase::Ready || groupId.isEmpty()) return nullptr;
    return replace(invite_, new InviteModel(*account_, groupId.toStdString(), service_, this));
}

SignOutModel* SessionModel::signOutQuestion() {
    if (phase_ != KannuEnums::Phase::Ready) return nullptr;
    return replace(signOutQuestion_, new SignOutModel(*account_, service_, this));
}

SecretKeyModel* SessionModel::secretKey() {
    if (phase_ != KannuEnums::Phase::Ready) return nullptr;
    return replace(secretKey_, new SecretKeyModel(*account_, service_, this));
}

SessionModel::FirstAccount SessionModel::firstAccount(ChatService& service) {
    FirstAccount first;
    const auto accounts = service.accounts();
    if (!accounts.empty()) {
        first.account = accounts.front();
        first.pending = service.pendingSignIn(accounts.front().id);
    }
    return first;
}

void SessionModel::showFirstAccount(bool onFailureWelcome) {
    inBackground(
        this, [service = service_] { return firstAccount(*service); },
        [this](FirstAccount first) { show(first); },
        [this, onFailureWelcome](const Error& error) {
            fail(error);
            if (onFailureWelcome) setPhase(KannuEnums::Phase::Welcome);
        });
}

void SessionModel::show(const FirstAccount& first) {
    if (!first.account) {
        setPhase(KannuEnums::Phase::Welcome);
    } else if (first.pending) {
        showSignIn(*first.pending);
    } else {
        enter(*first.account);
    }
}

void SessionModel::showSignIn(const SignInProgress& progress) {
    if (signIn_) signIn_->deleteLater();
    signIn_ = new SignInModel(progress, service_, this);
    connect(signIn_, &SignInModel::finished, this, [this] { showFirstAccount(true); });
    setPhase(KannuEnums::Phase::SigningIn);
}

void SessionModel::enter(const Account& account) {
    account_ = account;
    if (signIn_) {
        signIn_->deleteLater();
        signIn_ = nullptr;
    }
    if (makeEngine_ && !voiceRoom_) {
        voiceRoom_ = new VoiceRoomModel(account, service_, makeEngine_(), this);
        connect(voiceRoom_, &VoiceRoomModel::joinedGroupIdChanged, this, &SessionModel::followCall);
    }
    if (voiceRoom_ && makeGuestRooms_ && !guestRooms_) {
        guestRooms_ =
            new GuestRoomsModel(makeGuestRooms_(account, service_, voiceRoom_->room()), this);
        connect(guestRooms_, &GuestRoomsModel::joinedGroupIdChanged, this,
                &SessionModel::followCall);
    }
    setPhase(KannuEnums::Phase::Ready);
    watchSetup();
}

void SessionModel::followCall() {
    if (!audioDevices_) return;
    audioDevices_->setInCall((voiceRoom_ && !voiceRoom_->joinedGroupId().isEmpty()) ||
                             (guestRooms_ && !guestRooms_->joinedGroupId().isEmpty()));
}

void SessionModel::watchSetup() {
    setupWatch_.stop();
    if (!service_ || !account_) return;
    inBackground(
        this, [service = service_, account = *account_] { return service->setupState(account); },
        [this, id = account_->id](AccountSetupState state) {
            if (!account_ || account_->id != id) return;
            const auto pending = state == AccountSetupState::networkReady
                                     ? KannuEnums::SetupState::None
                                     : setupState(state);
            if (pending != pendingSetup_) {
                pendingSetup_ = pending;
                emit pendingSetupChanged();
            }
            if (state != AccountSetupState::networkReady &&
                state != AccountSetupState::recoveryRequired)
                setupWatch_.start();
        },
        [](const Error&) {});
}

void SessionModel::setPhase(KannuEnums::Phase phase) {
    phase_ = phase;
    emit phaseChanged();
}

void SessionModel::setWorking(bool working) {
    if (isWorking_ == working) return;
    isWorking_ = working;
    emit isWorkingChanged();
}

template <typename Work, typename Done>
void SessionModel::work(Work body, Done done, std::function<void()> failed) {
    if (!service_ || isWorking_) return;
    setWorking(true);
    inBackground(
        this, std::move(body),
        [this, done = std::move(done)](auto result) mutable {
            setWorking(false);
            done(std::move(result));
        },
        [this, failed = std::move(failed)](const Error& error) {
            setWorking(false);
            fail(error);
            if (failed) failed();
        });
}

}  // namespace kannu::models
