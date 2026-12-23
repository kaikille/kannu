#include "kannu/win/sign_in_model.h"

namespace kannu::win {

SignInModel::SignInModel(Dispatcher& dispatcher, SignInProgress progress,
                         std::shared_ptr<ChatService> service)
    : ViewModel(dispatcher), progress_(std::move(progress)), service_(std::move(service)) {}

bool needsAnswer(const SignInProgress::Step& step) {
    return step.status == SignInProgress::Status::needsInput ||
           step.status == SignInProgress::Status::failed;
}

bool SignInModel::showsDeviceNotice() const {
    for (const auto& step : progress_.steps)
        if (step.kind == SignInProgress::StepKind::deviceNotice &&
            step.status == SignInProgress::Status::needsInput)
            return true;
    return false;
}

void SignInModel::run() {
    if (!updates_) {
        auto onUpdate = [this, post = poster()](SignInProgress update) {
            post([this, update = std::move(update)] { install(update); });
        };
        inBackground(
            [service = service_, id = progress_.accountId, onUpdate] {
                return service->signInUpdates(id, onUpdate, {});
            },
            [this](std::unique_ptr<Subscription> subscription) {
                updates_ = std::move(subscription);
            },
            [](const Error&) {});
    }
    resume();
}

void SignInModel::performAction(SignInProgress::Action action, SignInProgress::StepKind step) {
    perform(SignInCommand::forAction(action, step));
}

void SignInModel::perform(const SignInCommand& command) {
    if (isWorking_) return;
    clearError();
    setWorking(true);
    inBackground(
        [service = service_, command, progress = progress_] {
            return service->performSignIn(command, progress);
        },
        [this](SignInProgress update) {
            install(update);
            setWorking(false);
            if (!progress_.needsUser()) resume();
        },
        [this](const Error& error) {
            setWorking(false);
            fail(error);
        });
}

void SignInModel::cancel() {
    if (isWorking_) return;
    clearError();
    setWorking(true);
    inBackground([service = service_, id = progress_.accountId] { service->cancelSignIn(id); },
                 [this] {
                     setWorking(false);
                     finish();
                 },
                 [this](const Error& error) {
                     setWorking(false);
                     fail(error);
                 });
}

void SignInModel::resume() {
    if (isWorking_ || progress_.isReady) return;
    clearError();
    setWorking(true);
    inBackground(
        [service = service_, id = progress_.accountId] { return service->continueSignIn(id); },
        [this](SignInProgress update) {
            setWorking(false);
            install(update);
        },
        [this](const Error& error) {
            setWorking(false);
            fail(error);
        });
}

void SignInModel::install(const SignInProgress& update) {
    if (update.revision < progress_.revision) return;
    progress_ = update;
    changed();
    if (update.isReady) finish();
}

void SignInModel::finish() {
    if (hasFinished_) return;
    hasFinished_ = true;
    finished();
}

void SignInModel::setWorking(bool working) {
    if (isWorking_ == working) return;
    isWorking_ = working;
    changed();
}

}  // namespace kannu::win
