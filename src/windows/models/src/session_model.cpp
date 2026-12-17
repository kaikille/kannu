#include "kannu/win/session_model.h"

namespace kannu::win {

SessionModel::SessionModel(Dispatcher& dispatcher, ServiceFactory makeService,
                           std::chrono::milliseconds setupPollInterval, EngineFactory makeEngine)
    : ViewModel(dispatcher),
      makeService_(std::move(makeService)),
      setupPollInterval_(setupPollInterval),
      makeEngine_(std::move(makeEngine)) {}

SessionModel::~SessionModel() = default;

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
    inBackground(
        [make = makeService_] {
            std::shared_ptr<ChatService> service = make();
            service->start();
            return std::make_pair(service, firstAccount(*service));
        },
        [this](std::pair<std::shared_ptr<ChatService>, FirstAccount> loaded) {
            isLoading_ = false;
            service_ = std::move(loaded.first);
            show(loaded.second);
        },
        [this](const Error& error) {
            isLoading_ = false;
            unavailableError_ = error.code();
            unavailableDetail_ = error.code() == Error::Code::other ? error.what() : "";
            setPhase(Phase::unavailable);
        });
}

void SessionModel::createAccount() {
    work([service = service_] { return service->createAccount(); },
         [this](Account account) { enter(account); });
}

void SessionModel::signInWithKey(const std::string& secretKey) {
    work([service = service_, secretKey] { return service->beginSignIn(secretKey); },
         [this](SignInProgress progress) { showSignIn(progress); });
}

void SessionModel::becameActive() {
    if (!service_) return;
    inBackground([service = service_] { service->connectivityRestored(); }, [] {},
                 [](const Error&) {});
}

std::shared_ptr<ChatListModel> SessionModel::chatList() {
    if (!service_ || !account_) return nullptr;
    return std::make_shared<ChatListModel>(dispatcher(), *account_, service_);
}

std::shared_ptr<ConversationModel> SessionModel::conversation(const std::string& groupId) {
    if (!service_ || !account_ || groupId.empty()) return nullptr;
    return std::make_shared<ConversationModel>(dispatcher(), *account_, groupId, service_);
}

std::shared_ptr<NewGroupModel> SessionModel::newGroup() {
    if (!service_ || !account_) return nullptr;
    return std::make_shared<NewGroupModel>(dispatcher(), *account_, service_);
}

std::shared_ptr<InviteModel> SessionModel::invite(const std::string& groupId) {
    if (!service_ || !account_ || groupId.empty()) return nullptr;
    return std::make_shared<InviteModel>(dispatcher(), *account_, groupId, service_);
}

void SessionModel::showFirstAccount(bool onFailureWelcome) {
    inBackground([service = service_] { return firstAccount(*service); },
                 [this](FirstAccount first) { show(first); },
                 [this, onFailureWelcome](const Error& error) {
                     fail(error);
                     if (onFailureWelcome) setPhase(Phase::welcome);
                 });
}

void SessionModel::show(const FirstAccount& first) {
    if (!first.account)
        setPhase(Phase::welcome);
    else if (first.pending)
        showSignIn(*first.pending);
    else
        enter(*first.account);
}

void SessionModel::showSignIn(const SignInProgress& progress) {
    signIn_ = std::make_shared<SignInModel>(dispatcher(), progress, service_);
    // The sign-in model belongs to this one, so it signals only while this one is there.
    signIn_->finished.connect([this] { showFirstAccount(true); });
    setPhase(Phase::signingIn);
}

void SessionModel::enter(const Account& account) {
    account_ = account;
    signIn_.reset();
    if (makeEngine_ && !voiceRoom_)
        voiceRoom_ =
            std::make_shared<VoiceRoomModel>(dispatcher(), account, service_, makeEngine_());
    setPhase(Phase::ready);
    watchSetup();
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
                after(setupPollInterval_, [this, watch] {
                    if (watch == setupWatch_) watchSetup();
                });
        },
        [](const Error&) {});
}

void SessionModel::setPhase(Phase phase) {
    phase_ = phase;
    changed();
}

void SessionModel::setWorking(bool working) {
    if (isWorking_ == working) return;
    isWorking_ = working;
    changed();
}

template <typename Work, typename Done>
void SessionModel::work(Work body, Done done) {
    if (!service_ || isWorking_) return;
    setWorking(true);
    inBackground(
        std::move(body),
        [this, done = std::move(done)](auto result) mutable {
            setWorking(false);
            done(std::move(result));
        },
        [this](const Error& error) {
            setWorking(false);
            fail(error);
        });
}

}  // namespace kannu::win
