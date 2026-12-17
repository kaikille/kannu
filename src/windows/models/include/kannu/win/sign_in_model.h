#pragma once

#include <memory>
#include <optional>
#include <vector>

#include "kannu/chat_service.h"
#include "kannu/win/view_model.h"

namespace kannu::win {

// Shows Marmot's checks on an existing key and passes on the user's answers. Marmot publishes
// nothing for the key before the user approves it.
class SignInModel final : public ViewModel {
public:
    SignInModel(Dispatcher& dispatcher, SignInProgress progress,
                std::shared_ptr<ChatService> service);

    const SignInProgress& progress() const { return progress_; }
    bool isReady() const { return progress_.isReady; }
    bool needsUser() const { return progress_.needsUser(); }
    // True while the device notice waits for the user.
    bool showsDeviceNotice() const;
    bool isWorking() const { return isWorking_; }

    // Follows the checks until the model goes away.
    void run();
    void perform(const SignInCommand& command);
    // What a button for an action offered at a step does.
    void performAction(SignInProgress::Action action, SignInProgress::StepKind step);
    void cancel();

    // The key signed in, or the sign-in was cancelled.
    Signal<> finished;

private:
    void resume();
    void install(const SignInProgress& update);
    void finish();
    void setWorking(bool working);

    SignInProgress progress_;
    std::shared_ptr<ChatService> service_;
    std::unique_ptr<Subscription> updates_;
    bool isWorking_ = false;
    bool hasFinished_ = false;
};

// Whether a step waits for the user to answer it.
bool needsAnswer(const SignInProgress::Step& step);

}  // namespace kannu::win
