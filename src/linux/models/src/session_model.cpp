#include "kannu/models/session_model.h"

#include <QStandardPaths>

#include <functional>
#include <future>
#include <vector>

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
                           CallChoicesModel* callChoices, std::shared_ptr<CallLog> callLog,
                           std::chrono::milliseconds connectionInterval,
                           std::chrono::milliseconds closingLimit, QObject* parent)
    : ViewModel(parent),
      makeService_(std::move(makeService)),
      makeEngine_(std::move(makeEngine)),
      makeGuestRooms_(std::move(makeGuestRooms)),
      connectionInterval_(connectionInterval),
      closingLimit_(closingLimit),
      audioDevices_(audioDevices),
      callChoices_(callChoices),
      callLog_(std::move(callLog)),
      copiedSecret_(new CopiedSecret(this)) {
    connect(copiedSecret_, &CopiedSecret::accountIdChanged, this, &SessionModel::copiedKeyChanged);
    connect(copiedSecret_, &CopiedSecret::accountIdChanged, this, &SessionModel::signOutChanged);
    connect(copiedSecret_, &CopiedSecret::accountIdChanged, this, &SessionModel::signInUnasked);
    setupWatch_.setSingleShot(true);
    setupWatch_.setInterval(setupPollInterval);
    connect(&setupWatch_, &QTimer::timeout, this, &SessionModel::watchSetup);
}

SessionModel::~SessionModel() = default;

void SessionModel::setMap(SharesFactory makeShares, MapPictures* pictures) {
    makeShares_ = std::move(makeShares);
    pictures_ = pictures;
}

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
    open(std::chrono::steady_clock::now() + closingLimit_ + 2 * storageRetry());
}

std::chrono::milliseconds SessionModel::storageRetry() const { return closingLimit_ / 10; }

void SessionModel::open(std::chrono::steady_clock::time_point deadline) {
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
            // The mark a start finds does not say whether another key was to follow.
            if (std::exchange(isStarting_, false) && loaded.unreadSignOut) makesKey_ = false;
            show(loaded.first);
            // Marmot may have left more than the notice said, such as a file it could not delete.
            const bool wasRead = readSignOut_ && readSignOut_ == loaded.unreadSignOut;
            readSignOut_.reset();
            if (wasRead)
                forgetSignOut();
            else if (loaded.unreadSignOut)
                showUnreadSignOut(*loaded.unreadSignOut, !loaded.first.account);
            signInUnasked();
        },
        [this, deadline](const Error& error) {
            if (error.code() == Error::Code::storageBusy &&
                std::chrono::steady_clock::now() < deadline) {
                QTimer::singleShot(storageRetry(), this, [this, deadline] { open(deadline); });
                return;
            }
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
         [this](Account account) { enter(account); },
         [this] { setPhase(KannuEnums::Phase::Welcome); });
}

void SessionModel::signInWithKey(const QString& secretKey) {
    work([service = service_, key = secretKey.toStdString()] { return service->beginSignIn(key); },
         [this](SignInProgress progress) { showSignIn(progress); });
}

void SessionModel::signOut() { signOutFor(nullptr); }

void SessionModel::useOtherKey() {
    if (auto key = signOutQuestion_ ? signOutQuestion_->takeOtherKey() : nullptr)
        signOutFor(std::move(key));
}

void SessionModel::signOutFor(std::shared_ptr<const std::string> otherKey) {
    if (phase_ != KannuEnums::Phase::Ready || isWorking_) return;
    otherKey_ = std::move(otherKey);
    makesKey_ = !otherKey_;
    // The screens go before their models, since a group made meanwhile would be neither left nor
    // named.
    setPhase(KannuEnums::Phase::SigningOut);
    if (map_) map_->close();
    const auto drop = [](auto& slot) {
        if (slot) slot->deleteLater();
        slot.clear();
    };
    drop(chatList_);
    drop(conversation_);
    drop(map_);
    drop(newGroup_);
    drop(invite_);
    drop(signOutQuestion_);
    drop(secretKey_);
    setSignOut(false, {});

    work(
        [service = service_, account = *account_, leaveRooms = leavingRooms(),
         endShares = locations_ ? locations_->endingAll() : nullptr,
         call = roomCalls_->begin()] {
            return service->signOut(
                account,
                [&] {
                    leaveRooms();
                    call->waitForEarlier();
                },
                endShares);
        },
        [this](SignOutResult result) { leaveAccount(result); },
        [this] {
            otherKey_.reset();
            makesKey_ = false;
            // The shares may have ended for good on the way.
            makeLocations();
            setPhase(KannuEnums::Phase::Ready);
        });
}

void SessionModel::closeOnceSignedOut() { makesKey_ = false; }

void SessionModel::signInUnasked() {
    if (!service_ || isWorking_ || (!otherKey_ && !makesKey_)) return;
    if (signOutNotice_ || isKeyOnlyCopied()) {
        if (phase_ != KannuEnums::Phase::Welcome) setPhase(KannuEnums::Phase::Welcome);
        return;
    }
    if (std::exchange(makesKey_, false)) {
        // A window that closes from here on waits for no sign-out.
        if (phase_ != KannuEnums::Phase::Loading) setPhase(KannuEnums::Phase::Loading);
        return createAccount();
    }
    if (phase_ == KannuEnums::Phase::Welcome) setPhase(KannuEnums::Phase::Loading);
    work([service = service_,
          key = std::exchange(otherKey_, nullptr)] { return service->beginSignIn(*key); },
         [this](SignInProgress progress) { showSignIn(progress); },
         [this] { setPhase(KannuEnums::Phase::Welcome); });
}

std::function<void()> SessionModel::leavingRooms() const {
    return [voice = voiceRoom_ ? voiceRoom_->room() : nullptr,
            guests = guestRooms_ ? guestRooms_->rooms() : nullptr] {
        // Of both at once, so that a join still to be sent is not sent, and beside each other: a
        // leave waits for the room before it too, and the microphone is the other one's.
        std::vector<std::function<void()>> leaves;
        if (guests) leaves.push_back(guests->leaving());
        if (voice) leaves.push_back(voice->leaving());
        std::vector<std::future<void>> running;
        for (auto& leave : leaves)
            running.push_back(std::async(std::launch::async, std::move(leave)));
        for (auto& leave : running) {
            try {
                leave.get();
            } catch (const std::exception&) {
                // The account, or the app, goes also when the others could not be told.
            }
        }
    };
}

// By the rooms' own state, which their models learn of only later.
bool SessionModel::isInRoom() const {
    return roomCalls_->areRunning() ||
           (voiceRoom_ && voiceRoom_->room()->state().joinedGroupId) ||
           (guestRooms_ && guestRooms_->rooms()->state().joinedGroupId);
}

bool SessionModel::finish() {
    if (unfinished_ > 0) return true;
    const auto done = [this, guard = QPointer(this)] {
        if (guard && --unfinished_ == 0) emit finished();
    };
    if (service_ && service_->writings().finish(done)) ++unfinished_;
    if (isInRoom()) {
        ++unfinished_;
        inBackground(
            this,
            [leaveRooms = leavingRooms(), call = roomCalls_->begin()] {
                leaveRooms();
                call->waitForEarlier();
            },
            done, [](const Error&) {});
    }
    if (locations_) {
        if (map_) map_->close();
        ++unfinished_;
        inBackground(this, locations_->closing(), done, [](const Error&) {});
    }
    if (unfinished_ == 0) return false;
    QTimer::singleShot(closingLimit_, this, [this] {
        if (unfinished_ > 0) emit endWanted();
    });
    return true;
}

void SessionModel::leaveAccount(const SignOutResult& result) {
    signedOutId_ = account_->id;
    setSignOut(false, result);
    setupWatch_.stop();
    pendingSetup_ = KannuEnums::SetupState::None;
    emit pendingSetupChanged();
    if (voiceRoom_) voiceRoom_->deleteLater();
    voiceRoom_ = nullptr;
    if (guestRooms_) guestRooms_->deleteLater();
    guestRooms_ = nullptr;
    if (locations_) locations_->deleteLater();
    locations_ = nullptr;
    if (connection_) connection_->deleteLater();
    connection_ = nullptr;
    followCall();
    forgetCalls();
    if (pictures_) pictures_->forget();
    account_.reset();
    emit phaseChanged();
    reopen();
}

// Opening the storage erases what is left in it when it holds no account.
void SessionModel::reopen() {
    inBackground(
        this, [service = std::exchange(service_, nullptr)] { close(*service); },
        [this] { load(); }, [this](const Error&) { load(); });
}

// Says what an earlier sign-out left behind, also one that ended with the app.
void SessionModel::showUnreadSignOut(const SignOutResult& unread, bool isGone) {
    const bool isUnfinished = phase_ == KannuEnums::Phase::Ready && !unread.isRemoved;
    setSignOut(isUnfinished, isGone ? unread : SignOutResult());
    if (!isUnfinished && !signOutNotice_) forgetSignOut();
}

void SessionModel::setSignOut(bool isUnfinished, const SignOutResult& result) {
    isSignOutUnfinished_ = isUnfinished;
    signOutNotice_.reset();
    if (!result.isComplete()) signOutNotice_ = result;
    emit signOutChanged();
}

KannuEnums::CopiedKey SessionModel::copiedKey() const {
    if (!copiedSecret_->accountId()) return KannuEnums::CopiedKey::None;
    const auto id = account_ ? std::optional(account_->id) : signedOutId_;
    return copiedSecret_->accountId() == id ? KannuEnums::CopiedKey::ThisAccount
                                            : KannuEnums::CopiedKey::EarlierAccount;
}

QString SessionModel::storageFolder() const {
    return QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation) + "/kannu";
}

void SessionModel::signOutWasRead() {
    // Only a start that finds no account deletes what is left.
    if (signOutNotice_ && !signOutNotice_->isRemoved) makesKey_ = false;
    signedOutId_.reset();
    emit copiedKeyChanged();
    forgetSignOut();
    signInUnasked();
}

void SessionModel::forgetSignOut() {
    // With the storage closed the mark goes once it is open.
    if (!service_) readSignOut_ = signOutNotice_;
    setSignOut(false, {});
    // The mark goes as the sign-in with another key begins: a start before that would make a key.
    if (!service_ || otherKey_) return;
    inBackground(
        this, [service = service_] { service->signOutWasRead(); }, [] {}, [](const Error&) {});
}

void SessionModel::becameActive() {
    if (!service_) return;
    if (locations_) locations_->resume();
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
    auto* model = new ChatListModel(*account_, service_, std::chrono::seconds(1), this);
    if (locations_) model->setBeforeAccepting(locations_->endingBeforeAccepting());
    return replace(chatList_, model);
}

ConversationModel* SessionModel::conversation(const QString& groupId) {
    if (phase_ != KannuEnums::Phase::Ready || groupId.isEmpty()) return nullptr;
    return replace(conversation_, new ConversationModel(*account_, groupId.toStdString(), service_,
                                                        std::chrono::seconds(1), this));
}

LocationMapModel* SessionModel::map(const QString& groupId) {
    if (phase_ != KannuEnums::Phase::Ready || !locations_ || groupId.isEmpty()) return nullptr;
    // Before the next one opens, since there is one map at a time.
    if (map_) map_->close();
    return replace(map_, new LocationMapModel(*account_, groupId.toStdString(), service_,
                                              locations_, pictures_, this));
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
    return replace(secretKey_, new SecretKeyModel(*account_, service_, copiedSecret_, this));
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

// A sign-in that was cancelled leaves what its checks met in the storage.
void SessionModel::endSignIn() {
    const auto openAgain = [this] {
        signIn_->deleteLater();
        signIn_ = nullptr;
        setPhase(KannuEnums::Phase::Loading);
        // Once the sign-in's model is gone, and its subscription with it.
        QMetaObject::invokeMethod(this, [this] { reopen(); }, Qt::QueuedConnection);
    };
    inBackground(
        this, [service = service_] { return firstAccount(*service); },
        [this, openAgain](FirstAccount first) { first.account ? show(first) : openAgain(); },
        [openAgain](const Error&) { openAgain(); });
}

void SessionModel::show(const FirstAccount& first) {
    if (!first.account) {
        // A sign-out that ended with the app may have left them.
        forgetCalls();
        if (pictures_) pictures_->forget();
        if (!otherKey_ && !makesKey_) setPhase(KannuEnums::Phase::Welcome);
        return;
    }
    otherKey_.reset();
    makesKey_ = false;
    first.pending ? showSignIn(*first.pending) : enter(*first.account);
}

void SessionModel::showSignIn(const SignInProgress& progress) {
    if (signIn_) signIn_->deleteLater();
    signIn_ = new SignInModel(progress, service_, this);
    connect(signIn_, &SignInModel::finished, this, &SessionModel::endSignIn);
    setPhase(KannuEnums::Phase::SigningIn);
}

void SessionModel::enter(const Account& account) {
    account_ = account;
    signedOutId_.reset();
    emit copiedKeyChanged();
    if (signIn_) {
        signIn_->deleteLater();
        signIn_ = nullptr;
    }
    if (makeEngine_ && !voiceRoom_) {
        voiceRoom_ = new VoiceRoomModel(account, service_, makeEngine_(), roomCalls_, this);
        connect(voiceRoom_, &VoiceRoomModel::joinedGroupIdChanged, this, &SessionModel::followCall);
        if (callChoices_) voiceRoom_->room()->setChoices(callChoices_->choices());
        voiceRoom_->room()->setLog(CallLog::lines(callLog_));
    }
    if (voiceRoom_ && makeGuestRooms_ && !guestRooms_) {
        guestRooms_ = new GuestRoomsModel(makeGuestRooms_(account, service_, voiceRoom_->room()),
                                          roomCalls_, this);
        connect(guestRooms_, &GuestRoomsModel::joinedGroupIdChanged, this,
                &SessionModel::followCall);
        if (callChoices_) guestRooms_->rooms()->room()->setChoices(callChoices_->choices());
    }
    if (!locations_) makeLocations();
    if (!connection_) connection_ = new ConnectionModel(service_, connectionInterval_, this);
    setPhase(KannuEnums::Phase::Ready);
    watchSetup();
}

void SessionModel::makeLocations() {
    if (locations_) locations_->deleteLater();
    locations_ = nullptr;
    if (!makeShares_) return;
    locations_ = new LocationSharesModel(
        [make = makeShares_, account = *account_, service = service_] {
            return make(account, service);
        },
        std::chrono::seconds(10), this);
}

void SessionModel::followCall() {
    std::function<MicrophoneLevel()> microphone;
    if (voiceRoom_ && !voiceRoom_->joinedGroupId().isEmpty())
        microphone = [room = voiceRoom_->room()] { return room->microphone(); };
    else if (guestRooms_ && !guestRooms_->joinedGroupId().isEmpty())
        microphone = [room = guestRooms_->rooms()->room()] { return room->microphone(); };
    if (audioDevices_) audioDevices_->setInCall(bool(microphone));
    if (callChoices_) callChoices_->setRoom(std::move(microphone));
}

void SessionModel::forgetCalls() {
    if (audioDevices_) audioDevices_->forget();
    if (callChoices_) callChoices_->forget();
    if (callLog_) callLog_->forget();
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
