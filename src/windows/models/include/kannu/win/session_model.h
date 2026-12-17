#pragma once

#include <chrono>
#include <functional>
#include <memory>
#include <optional>
#include <string>

#include "kannu/chat_service.h"
#include "kannu/win/chat_models.h"
#include "kannu/win/group_models.h"
#include "kannu/win/sign_in_model.h"
#include "kannu/win/view_model.h"
#include "kannu/win/voice_room_model.h"

namespace kannu::win {

enum class Phase { loading, unavailable, welcome, signingIn, ready };

// The app's way in: opens Marmot, picks the screen to show, and makes each screen's model.
class SessionModel final : public ViewModel {
public:
    using ServiceFactory = std::function<std::shared_ptr<ChatService>()>;
    using EngineFactory = std::function<std::shared_ptr<CallEngine>()>;

    SessionModel(Dispatcher& dispatcher, ServiceFactory makeService,
                 std::chrono::milliseconds setupPollInterval = std::chrono::seconds(1),
                 EngineFactory makeEngine = {});
    ~SessionModel() override;

    Phase phase() const { return phase_; }
    // Why Marmot could not be opened, in the unavailable phase.
    const std::optional<Error::Code>& unavailableError() const { return unavailableError_; }
    const std::string& unavailableDetail() const { return unavailableDetail_; }
    // The sign-in under way, in the signingIn phase.
    const std::shared_ptr<SignInModel>& signIn() const { return signIn_; }
    const std::optional<Account>& account() const { return account_; }
    // What is still being published for the account, empty once the network has all of it.
    const std::optional<AccountSetupState>& pendingSetup() const { return pendingSetup_; }
    bool isWorking() const { return isWorking_; }

    void load();
    void createAccount();
    void signInWithKey(const std::string& secretKey);
    // Call when the app comes back to the front: the network may have come back meanwhile.
    void becameActive();

    // Each screen's model, empty before an account is open. The view owns it; it stops
    // following Marmot when the view lets it go.
    std::shared_ptr<ChatListModel> chatList();
    std::shared_ptr<ConversationModel> conversation(const std::string& groupId);
    std::shared_ptr<NewGroupModel> newGroup();
    std::shared_ptr<InviteModel> invite(const std::string& groupId);
    // The account's voice rooms, for as long as it is signed in. Empty without an engine.
    const std::shared_ptr<VoiceRoomModel>& voiceRoom() const { return voiceRoom_; }

private:
    struct FirstAccount {
        std::optional<Account> account;
        std::optional<SignInProgress> pending;
    };
    static FirstAccount firstAccount(ChatService& service);

    void showFirstAccount(bool onFailureWelcome);
    void show(const FirstAccount& first);
    void showSignIn(const SignInProgress& progress);
    void enter(const Account& account);
    void watchSetup();
    void setPhase(Phase phase);
    void setWorking(bool working);
    template <typename Work, typename Done>
    void work(Work body, Done done);

    ServiceFactory makeService_;
    std::chrono::milliseconds setupPollInterval_;
    EngineFactory makeEngine_;
    std::shared_ptr<ChatService> service_;
    bool isLoading_ = false;
    Phase phase_ = Phase::loading;
    std::optional<Error::Code> unavailableError_;
    std::string unavailableDetail_;
    std::shared_ptr<SignInModel> signIn_;
    std::optional<Account> account_;
    std::optional<AccountSetupState> pendingSetup_;
    std::shared_ptr<VoiceRoomModel> voiceRoom_;
    // Counts the setup watches started, so a watch that a newer one replaced does nothing.
    int setupWatch_ = 0;
    bool isWorking_ = false;
};

}  // namespace kannu::win
