#include "kannu/win/session_model.h"

#include <future>

namespace kannu::win {

namespace {

void close(ChatService& service) {
    try {
        service.close();
    } catch (const std::exception&) {
        // Opening the storage again says what is wrong with it.
    }
}

}  // namespace

SessionModel::SessionModel(Dispatcher& dispatcher, ServiceFactory makeService,
                           SessionTiming timing, EngineFactory makeEngine,
                           GuestRoomsFactory makeGuestRooms,
                           std::shared_ptr<AudioDevicesModel> audioDevices,
                           std::shared_ptr<CallChoicesModel> callChoices,
                           std::shared_ptr<CallLog> callLog)
    : ViewModel(dispatcher),
      makeService_(std::move(makeService)),
      timing_(timing),
      makeEngine_(std::move(makeEngine)),
      makeGuestRooms_(std::move(makeGuestRooms)),
      audioDevices_(std::move(audioDevices)),
      callChoices_(std::move(callChoices)),
      callLog_(std::move(callLog)),
      copiedChanged_(copiedSecret_->changed.connect([this] {
          signInUnasked();
          changed();
      })) {}

SessionModel::~SessionModel() { copiedSecret_->changed.disconnect(copiedChanged_); }

void SessionModel::setMap(SharesFactory makeShares, std::shared_ptr<MapPictures> pictures) {
    makeShares_ = std::move(makeShares);
    pictures_ = std::move(pictures);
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

void SessionModel::load() {
    if (service_ || isLoading_) return;
    isLoading_ = true;
    if (phase_ == Phase::unavailable) setPhase(Phase::loading);
    open(std::chrono::steady_clock::now() + timing_.storageWait);
}

SessionModel::Loaded SessionModel::openStorage(const ServiceFactory& makeService) {
    Loaded loaded{.service = makeService(), .first = {}, .unreadSignOut = {}};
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
}

std::variant<SessionModel::Loaded, Error> SessionModel::tryOpenStorage(
    const ServiceFactory& makeService) {
    try {
        return openStorage(makeService);
    } catch (const Error& error) {
        return error;
    } catch (const std::exception& error) {
        return Error(Error::Code::other, error.what());
    }
}

void SessionModel::open(std::chrono::steady_clock::time_point deadline) {
    inBackground([make = makeService_] { return openStorage(make); },
                 [this](Loaded loaded) { install(std::move(loaded)); },
                 [this, deadline](const Error& error) { openingFailed(error, deadline); });
}

void SessionModel::openingFailed(const Error& error,
                                 std::chrono::steady_clock::time_point deadline) {
    isWaitingForStorage_ = error.code() == Error::Code::storageBusy &&
                           std::chrono::steady_clock::now() < deadline;
    if (isWaitingForStorage_) {
        after(timing_.storageRetry, [this, deadline] { open(deadline); });
        changed();
        return;
    }
    isLoading_ = false;
    unavailableError_ = error.code();
    unavailableDetail_ = error.code() == Error::Code::other ? error.what() : "";
    setPhase(Phase::unavailable);
}

void SessionModel::install(Loaded loaded) {
    isLoading_ = isWaitingForStorage_ = false;
    service_ = std::move(loaded.service);
    const auto& first = loaded.first;
    // The mark a start finds does not say whether another key was to follow.
    if (std::exchange(isStarting_, false) && loaded.unreadSignOut) makesKey_ = false;
    if (first.account) {
        otherKey_.reset();
        makesKey_ = false;
    }
    if (const auto& unread = loaded.unreadSignOut) {
        // Marmot may have left more than the notice said, such as a file it could not delete.
        const bool wasRead = readSignOut_ == unread;
        isSignOutUnfinished_ = first.account && !first.pending && !unread->isRemoved;
        signOutNotice_.reset();
        if (!first.account && !wasRead && !unread->isComplete()) signOutNotice_ = unread;
        if (!isSignOutUnfinished_ && !signOutNotice_) forgetSignOut();
    }
    readSignOut_.reset();
    show(first);
    signInUnasked();
}

// Opening the storage erases what is left in it when it holds no account.
void SessionModel::reopen() {
    inBackground([service = std::exchange(service_, nullptr)] { close(*service); },
                 [this] { load(); }, [](const Error&) {});
}

void SessionModel::createAccount() {
    work([service = service_] { return service->createAccount(); },
         [this](Account account) { enter(account); }, [this] { setPhase(Phase::welcome); });
}

void SessionModel::signInWithKey(const std::string& secretKey) {
    work([service = service_, secretKey] { return service->beginSignIn(secretKey); },
         [this](SignInProgress progress) { showSignIn(progress); });
}

void SessionModel::signOut() { signOutFor(nullptr); }

void SessionModel::useOtherKey(std::shared_ptr<const std::string> key) {
    if (key) signOutFor(std::move(key));
}

void SessionModel::signOutFor(std::shared_ptr<const std::string> otherKey) {
    if (phase_ != Phase::ready || isWorking_) return;
    otherKey_ = std::move(otherKey);
    makesKey_ = !otherKey_;
    isSignOutUnfinished_ = false;
    isSignOutSlow_ = false;
    // The screens and their models go first, since a group made meanwhile would be neither left
    // nor named.
    setPhase(Phase::signingOut);
    closeMap();
    after(timing_.signOutPatience, [this, started = ++signOuts_] {
        if (started != signOuts_ || phase_ != Phase::signingOut) return;
        isSignOutSlow_ = true;
        changed();
    });
    // One job to the end, the storage erased and opened again, since the app's thread may be
    // waiting for it while Windows shuts down.
    work(
        [make = makeService_, service = service_, account = *account_, call = roomCalls_->begin(),
         rooms = rooms(),
         endShares = locations_ ? locations_->endingAll() : nullptr]() mutable {
            // The rooms are left once the next start would know of the sign-out. When one cannot
            // begin, the person stays in the room.
            const SignOutResult result = service->signOut(
                account,
                [&] {
                    std::exchange(rooms, {}).leaving()();
                    call->waitForEarlier();
                },
                endShares);
            close(*service);
            return SignedOut{result, tryOpenStorage(make)};
        },
        [this](SignedOut signedOut) { leaveAccount(std::move(signedOut)); },
        [this] {
            otherKey_.reset();
            makesKey_ = false;
            // The shares may have ended for good on the way.
            makeLocations();
            setPhase(Phase::ready);
        });
}

void SessionModel::signInUnasked() {
    if (!service_ || isWorking_ || (!otherKey_ && !makesKey_)) return;
    if (signOutNotice_ || isKeyOnlyCopied()) {
        if (phase_ != Phase::welcome) setPhase(Phase::welcome);
        return;
    }
    if (std::exchange(makesKey_, false)) {
        // A window that closes from here on waits for no sign-out.
        if (phase_ != Phase::loading) setPhase(Phase::loading);
        return createAccount();
    }
    if (phase_ == Phase::welcome) setPhase(Phase::loading);
    work([service = service_,
          key = std::exchange(otherKey_, nullptr)] { return service->beginSignIn(*key); },
         [this](SignInProgress progress) { showSignIn(progress); },
         [this] { setPhase(Phase::welcome); });
}

void SessionModel::leaveAccount(SignedOut signedOut) {
    signedOutId_ = account_->id;
    signOutNotice_.reset();
    if (!signedOut.result.isComplete()) signOutNotice_ = signedOut.result;
    ++setupWatch_;
    pendingSetup_.reset();
    guestRooms_.reset();
    voiceRoom_.reset();
    locations_.reset();
    connection_.reset();
    account_.reset();
    service_.reset();
    forgetCalls();
    if (pictures_) pictures_->forget();
    if (auto* loaded = std::get_if<Loaded>(&signedOut.opened)) return install(std::move(*loaded));
    isLoading_ = true;
    openingFailed(std::get<Error>(signedOut.opened),
                  std::chrono::steady_clock::now() + timing_.storageWait);
}

bool SessionModel::closeOnceSignedOut() {
    if (phase_ != Phase::signingOut) return false;
    makesKey_ = false;
    if (!std::exchange(isClosing_, true)) changed();
    return true;
}

CopiedKey SessionModel::copiedKey() const {
    const auto& copied = copiedSecret_->accountId();
    if (!copied) return CopiedKey::none;
    return copied == (account_ ? std::optional(account_->id) : signedOutId_)
               ? CopiedKey::thisAccount
               : CopiedKey::earlierAccount;
}

void SessionModel::signOutWasRead() {
    // Only a start that finds no account deletes what is left.
    if (signOutNotice_ && !signOutNotice_->isRemoved) makesKey_ = false;
    signedOutId_.reset();
    forgetSignOut();
    signInUnasked();
}

void SessionModel::forgetSignOut() {
    // With the storage closed the mark goes once it is open.
    if (!service_) readSignOut_ = signOutNotice_;
    isSignOutUnfinished_ = false;
    signOutNotice_.reset();
    changed();
    // The mark goes as the sign-in with another key begins: a start before that would make a key.
    if (service_ && !otherKey_)
        inBackground([service = service_] { service->signOutWasRead(); }, [] {},
                     [](const Error&) {});
}

void SessionModel::becameActive() {
    if (!service_) return;
    if (locations_) locations_->resume();
    inBackground([service = service_] { service->connectivityRestored(); }, [] {},
                 [](const Error&) {});
}

std::shared_ptr<ChatListModel> SessionModel::chatList() {
    if (phase_ != Phase::ready) return nullptr;
    auto model = std::make_shared<ChatListModel>(dispatcher(), *account_, service_);
    if (locations_) model->setBeforeAccepting(locations_->endingBeforeAccepting());
    return model;
}

std::shared_ptr<ConversationModel> SessionModel::conversation(const std::string& groupId) {
    if (phase_ != Phase::ready || groupId.empty()) return nullptr;
    return std::make_shared<ConversationModel>(dispatcher(), *account_, groupId, service_);
}

std::shared_ptr<LocationMapModel> SessionModel::map(const std::string& groupId) {
    if (phase_ != Phase::ready || !locations_ || groupId.empty()) return nullptr;
    // Before the next one opens, since there is one map at a time.
    closeMap();
    auto model = std::make_shared<LocationMapModel>(dispatcher(), *account_, groupId, service_,
                                                    locations_, pictures_);
    map_ = model;
    return model;
}

void SessionModel::closeMap() {
    if (const auto map = map_.lock()) map->close();
}

std::shared_ptr<NewGroupModel> SessionModel::newGroup() {
    if (phase_ != Phase::ready) return nullptr;
    return std::make_shared<NewGroupModel>(dispatcher(), *account_, service_);
}

std::shared_ptr<InviteModel> SessionModel::invite(const std::string& groupId) {
    if (phase_ != Phase::ready || groupId.empty()) return nullptr;
    return std::make_shared<InviteModel>(dispatcher(), *account_, groupId, service_);
}

std::shared_ptr<SignOutModel> SessionModel::signOutQuestion() {
    if (phase_ != Phase::ready) return nullptr;
    return std::make_shared<SignOutModel>(dispatcher(), *account_, service_);
}

std::shared_ptr<SecretKeyModel> SessionModel::secretKey() {
    if (phase_ != Phase::ready) return nullptr;
    return std::make_shared<SecretKeyModel>(dispatcher(), *account_, service_, copiedSecret_);
}

bool SessionModel::leaveRoom(std::function<void()> left) {
    // The rooms' own state, which their models learn of only later.
    if (phase_ != Phase::signingOut && !roomCalls_->areRunning() &&
        !(voiceRoom_ && voiceRoom_->room()->state().joinedGroupId) &&
        !(guestRooms_ && guestRooms_->rooms()->state().joinedGroupId))
        return false;
    dispatcher().background(
        [call = roomCalls_->begin(), leave = rooms().leaving(), left = std::move(left)] {
            leave();
            // A room that was being joined is given up by that call itself.
            call->waitForEarlier();
            left();
        });
    return true;
}

bool SessionModel::finish(std::function<void()> done) {
    const auto left = std::make_shared<int>(0);
    const auto end = [left, done = std::move(done)] {
        if (--*left == 0) done();
    };
    if (leaveRoom([post = poster(), end] { post(end); })) ++*left;
    if (service_ && service_->writings().finish(end)) ++*left;
    if (locations_) {
        closeMap();
        ++*left;
        dispatcher().background([close = locations_->closing(), post = poster(), end]() mutable {
            std::exchange(close, nullptr)();
            post(end);
        });
    }
    return *left > 0;
}

SessionModel::Rooms SessionModel::rooms() const {
    return {guestRooms_ ? guestRooms_->rooms() : nullptr, voiceRoom_ ? voiceRoom_->room() : nullptr};
}

// Takes the leave of both kinds of room at once and returns what sends it. The device is out of
// each also when nobody could be told.
std::function<void()> SessionModel::Rooms::leaving() const {
    const auto leaving = [](const auto& room) -> std::function<void()> {
        if (!room) return [] {};
        return [room, leave = room->leaving()] {
            try {
                leave();
            } catch (const std::exception&) {
            }
        };
    };
    // Beside each other, since the last signal of either may wait 10 seconds for its relays while
    // the other one's microphone is on.
    return [leaveGuests = leaving(guests), leaveVoice = leaving(voice)] {
        const auto guestsLeft = std::async(std::launch::async, leaveGuests);
        leaveVoice();
    };
}

// A sign-in that was cancelled leaves what its checks met in the storage.
void SessionModel::endSignIn() {
    const auto openAgain = [this] {
        signIn_.reset();
        setPhase(Phase::loading);
        reopen();
    };
    inBackground(
        [service = service_] { return firstAccount(*service); },
        [this, openAgain](const FirstAccount& first) { first.account ? show(first) : openAgain(); },
        [openAgain](const Error&) { openAgain(); });
}

void SessionModel::show(const FirstAccount& first) {
    // A sign-out that ended with the app may have left them.
    if (!first.account) {
        forgetCalls();
        if (pictures_) pictures_->forget();
    }
    if (first.pending)
        showSignIn(*first.pending);
    else if (first.account)
        enter(*first.account);
    else if (!otherKey_ && !makesKey_)
        setPhase(Phase::welcome);
}

void SessionModel::showSignIn(const SignInProgress& progress) {
    signIn_ = std::make_shared<SignInModel>(dispatcher(), progress, service_);
    // The sign-in model belongs to this one, so it signals only while this one is there.
    signIn_->finished.connect([this] { endSignIn(); });
    setPhase(Phase::signingIn);
}

void SessionModel::enter(const Account& account) {
    account_ = account;
    signedOutId_.reset();
    signIn_.reset();
    // A view may hold a room for longer than this model lives.
    const auto follow = [this, post = poster()] { post([this] { followCall(); }); };
    if (makeEngine_ && !voiceRoom_) {
        voiceRoom_ =
            std::make_shared<VoiceRoomModel>(dispatcher(), account, service_, makeEngine_(),
                                             roomCalls_);
        if (callChoices_) voiceRoom_->room()->setChoices(callChoices_->choices());
        voiceRoom_->room()->setLog(CallLog::lines(callLog_));
        voiceRoom_->changed.connect(follow);
    }
    if (voiceRoom_ && makeGuestRooms_ && !guestRooms_) {
        guestRooms_ = std::make_shared<GuestRoomsModel>(
            dispatcher(), makeGuestRooms_(account, service_, voiceRoom_->room()), roomCalls_);
        if (callChoices_) guestRooms_->rooms()->room()->setChoices(callChoices_->choices());
        guestRooms_->changed.connect(follow);
    }
    if (!locations_) makeLocations();
    if (!connection_)
        connection_ =
            std::make_shared<ConnectionModel>(dispatcher(), service_, timing_.connectionLook);
    setPhase(Phase::ready);
    watchSetup();
}

void SessionModel::makeLocations() {
    locations_.reset();
    if (!makeShares_) return;
    locations_ = std::make_shared<LocationSharesModel>(
        dispatcher(), [make = makeShares_, account = *account_, service = service_] {
            return make(account, service);
        });
}

void SessionModel::followCall() {
    std::function<MicrophoneLevel()> microphone;
    if (voiceRoom_ && !voiceRoom_->joinedGroupId().empty())
        microphone = [room = voiceRoom_->room()] { return room->microphone(); };
    else if (guestRooms_ && !guestRooms_->joinedGroupId().empty())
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
    const int watch = ++setupWatch_;
    if (!service_ || !account_) return;
    inBackground(
        [service = service_, account = *account_] { return service->setupState(account); },
        [this, watch](AccountSetupState state) {
            if (watch != setupWatch_) return;
            std::optional<AccountSetupState> pending;
            if (state != AccountSetupState::networkReady) pending = state;
            if (pending != pendingSetup_) {
                pendingSetup_ = pending;
                changed();
            }
            if (state != AccountSetupState::networkReady &&
                state != AccountSetupState::recoveryRequired)
                after(timing_.setupPoll, [this, watch] {
                    if (watch == setupWatch_) watchSetup();
                });
        },
        [](const Error&) {});
}

void SessionModel::setPhase(Phase phase) {
    phase_ = phase;
    const bool isGone =
        phase == Phase::signingIn ||
        (phase == Phase::welcome && !error() && (!signOutNotice_ || signOutNotice_->isRemoved) &&
         !isKeyOnlyCopied());
    isClosing_ = isClosing_ && (phase == Phase::signingOut || isGone);
    changed();
}

void SessionModel::setWorking(bool working) {
    if (isWorking_ == working) return;
    isWorking_ = working;
    changed();
}

template <typename Work, typename Done>
void SessionModel::work(Work body, Done done, std::function<void()> failed) {
    if (!service_ || isWorking_) return;
    clearError();
    setWorking(true);
    inBackground(
        std::move(body),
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

}  // namespace kannu::win
