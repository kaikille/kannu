#pragma once

#include <ctime>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <set>
#include <string>
#include <utility>
#include <vector>

#include "kannu/chat_service.h"
#include "kannu/listeners.h"

namespace kannu::test {

class FakeChatService;

// A group in memory: what one account's service sends reaches every account's event stream, the
// sender's own too, as a relay would deliver it.
class FakeGroupHub {
public:
    void add(const std::shared_ptr<FakeChatService>& service, const std::string& accountId);
    void carry(std::uint64_t kind, const std::string& content, const std::string& groupId,
               const std::string& senderId);

private:
    std::mutex mutex_;
    std::vector<std::pair<std::string, std::weak_ptr<FakeChatService>>> services_;
    int nextId_ = 0;
};

// A chat backend that answers from memory and records what it was asked. The view models call
// it from the thread pool, so every member takes the lock. Made with std::make_shared only: a
// subscription may outlive it, as one of KannuClient's may.
class FakeChatService final : public ChatService,
                              public std::enable_shared_from_this<FakeChatService> {
public:
    struct CreatedGroup {
        std::string name;
        std::vector<Member> members;
    };

    struct SentEvent {
        std::uint64_t kind = 0;
        std::string content;
        std::string groupId;
    };

    void setAccounts(std::vector<Account> accounts);
    void setSetupStates(std::vector<AccountSetupState> states);
    void setPending(std::optional<SignInProgress> pending);
    void setSignInResults(std::vector<SignInProgress> results);
    void setMemberOutcomes(std::vector<MemberOutcome::Status> outcomes);
    void setFailure(std::optional<Error> failure);
    // Fails accounts alone, as a storage whose accounts cannot be read does.
    void setAccountsFailure(std::optional<Error> failure);
    // Fails createAccount alone.
    void setCreationFailure(std::optional<Error> failure);
    // How often createAccount was asked for an account, also when it failed.
    int creations();
    // Fails beginSignIn alone.
    void setSignInFailure(std::optional<Error> failure);
    // Runs inside beginSignIn on the calling thread, before it answers.
    void onSignIn(std::function<void()> during);
    // How many sign-ins with a key began.
    int signIns();
    void setSecretKey(std::string secretKey);
    void setOnlyAdminChats(OnlyAdminChats chats);
    // What signOut answers, with the account gone, and what unreadSignOut says after it.
    void setSignOutResult(SignOutResult result);
    void setUnreadSignOut(std::optional<SignOutResult> result);
    // Fails signOut alone, with the account still there: after the rooms were left, or before
    // anything was begun.
    void setSignOutFailure(std::optional<Error> failure, bool isBeforeLeaving = false);
    // Runs inside sendGroupEvent on the calling thread, before the event is sent.
    void onSending(std::function<void()> during);
    // Runs inside signOut on the calling thread, after the rooms were left.
    void onSignOut(std::function<void()> during);
    std::vector<std::string> signedOut();
    int closeCount();
    // Thrown by the first calls that open a chat list or a conversation.
    void setNotReadyCount(int count);
    // What a chat list or conversation shows the moment it opens, as Marmot's first snapshot.
    void setChats(std::vector<Chat> chats);
    void setConversation(const std::string& groupId, Conversation conversation);
    // What each loadOlder finds before the messages of the last conversation shown, the newest
    // page first.
    void setOlderPages(std::vector<std::vector<ChatMessage>> pages);
    // Fails loadOlder alone.
    void setOlderFailure(std::optional<Error> failure);
    int olderReads();
    // Runs inside loadOlder on the calling thread, before it answers.
    void onLoadOlder(std::function<void()> during);

    void pushChats(const std::vector<Chat>& chats);
    void pushConversation(const Conversation& conversation);
    void pushSignIn(const SignInProgress& progress);
    // Names in lower case; each member's display name is its name capitalised.
    void setMembers(const std::vector<std::string>& names, const std::string& groupId);
    // Runs inside members on the calling thread, before it answers.
    void onMembers(std::function<void()> during);
    void setHub(std::shared_ptr<FakeGroupHub> hub);
    void setDeviceCount(int count, const std::string& memberId, const std::string& groupId);
    void setEpoch(std::uint64_t epoch, const std::string& groupId);
    // This device is in every group until told otherwise.
    void setIsInGroup(bool isInGroup, const std::string& groupId);
    // Without an event, as Marmot may leave it. Nothing can be sent to the group from then on.
    void disband(const std::string& groupId);
    // Fails roster alone, for one group.
    void setRosterFailure(std::optional<Error> failure, const std::string& groupId);
    // Runs inside roster on the calling thread, once it has the answer.
    void onRoster(std::function<void()> during);
    // What is stored of the chat's draft, which setFailure leaves alone, as no relay is asked.
    void setDraft(const std::string& text, const std::string& groupId);
    void setDraftFailure(std::optional<Error> failure);
    // What discardFailedSend answers or throws.
    void setDiscardAnswer(bool isDiscarded);
    void setDiscardFailure(std::optional<Error> failure);
    // The texts sent, the messages discarded and the drafts stored, in the order that happened,
    // such as "sent moi", "discarded m1" and "stored moi".
    std::vector<std::string> writes();
    // Runs before each text is sent, off the app's thread.
    void onSendText(std::function<void()> work);
    // Fails sendGroupEvent alone.
    void setSendFailure(std::optional<Error> failure);
    // Runs inside sendGroupEvent on the calling thread, before the group has the event.
    void onSendEvent(std::function<void(const SentEvent&)> before);
    // Keeps what sendGroupEvent is given from the group until publishHeld, dropHeld or refuseHeld,
    // which leaves it among the stored events for good, as Marmot does with one it refused.
    void setHoldsBack(bool holdsBack);
    void publishHeld();
    void dropHeld();
    void refuseHeld();
    // Dates what is held back. The system's clock without it.
    void setClock(std::function<Timestamp()> now);
    // Takes a stored message away, as Marmot does once the group went on without it.
    void invalidate(const std::string& content);
    // Fails catchUp alone.
    void setCatchUpFailure(std::optional<Error> failure);
    // The relays of a silent group never answer in catchUp.
    void setIsSilent(bool isSilent, const std::string& groupId);
    // Runs inside catchUp on the calling thread, for what the relays held back.
    void onCatchUp(std::function<void()> during);
    // The groups each catchUp was asked for.
    std::vector<std::vector<std::string>> catchUps();
    // Hands the event to every group event handler, on the calling thread. A message is stored
    // too.
    void pushEvent(const GroupEvent& event);
    int openEventFeeds();
    std::vector<SentEvent> sentEvents();

    int openChatFeeds();
    int openConversationFeeds();
    int openSignInFeeds();
    std::vector<SignInCommand> commands();
    std::vector<std::string> cancelledSignIns();
    std::vector<std::string> sentTexts();
    std::vector<std::string> readMarks();
    std::vector<std::string> accepted();
    std::vector<std::string> declined();
    std::vector<CreatedGroup> createdGroups();
    std::vector<std::vector<Member>> invited();
    int restoredConnectivity();
    // What isConnected answers from now on, or throws.
    void setIsConnected(bool isConnected);
    void setConnectionFailure(std::optional<Error> failure);
    int connectionLooks();

    void start() override;
    void close() override;
    void connectivityRestored() override;
    bool isConnected() override;
    std::set<std::string> catchUp(const std::vector<std::string>& groupIds,
                                  const Account& account) override;

    std::vector<Account> accounts() override;
    Account createAccount() override;
    AccountSetupState setupState(const Account& account) override;
    std::string secretKey(const Account& account) override;
    OnlyAdminChats onlyAdminChats(const Account& account) override;
    SignOutResult signOut(const Account& account,
                          const std::function<void()>& leaveRooms = {},
                          const std::function<bool()>& endShares = {}) override;
    std::optional<SignOutResult> unreadSignOut() override;
    void signOutWasRead() override;

    void checkOtherKey(const std::string& key, const Account& account) override;
    SignInProgress beginSignIn(const std::string& secretKey) override;
    std::optional<SignInProgress> pendingSignIn(const std::string& accountId) override;
    std::unique_ptr<Subscription> signInUpdates(const std::string& accountId,
                                                std::function<void(SignInProgress)> onUpdate,
                                                ErrorHandler onError) override;
    SignInProgress continueSignIn(const std::string& accountId) override;
    SignInProgress performSignIn(const SignInCommand& command,
                                 const SignInProgress& progress) override;
    void cancelSignIn(const std::string& accountId) override;

    Member resolveMember(const std::string& reference) override;
    GroupCreation createGroup(const std::string& name, const std::vector<Member>& members,
                              const Account& account) override;
    std::vector<MemberOutcome> invite(const std::vector<Member>& members,
                                      const std::string& groupId,
                                      const Account& account) override;
    void acceptInvitation(const std::string& groupId, const Account& account) override;
    void declineInvitation(const std::string& groupId, const Account& account) override;
    std::vector<GroupMember> members(const std::string& groupId, const Account& account) override;
    GroupRoster roster(const std::string& groupId, const Account& account) override;

    std::unique_ptr<Subscription> chats(const Account& account,
                                        std::function<void(std::vector<Chat>)> onUpdate,
                                        ErrorHandler onError) override;
    std::unique_ptr<Subscription> conversation(const std::string& groupId, const Account& account,
                                               std::function<void(Conversation)> onUpdate,
                                               ErrorHandler onError) override;
    std::optional<int> loadOlder(const std::string& groupId, const Account& account) override;
    void sendText(const std::string& text, const std::string& groupId,
                  const Account& account) override;
    bool discardFailedSend(const std::string& messageId, const std::string& groupId,
                           const Account& account) override;
    std::string draft(const std::string& groupId, const Account& account) override;
    void saveDraft(const std::string& text, const std::string& groupId,
                   const Account& account) override;
    void markRead(const std::string& messageId, const std::string& groupId,
                  const Account& account) override;

    bool sendGroupEvent(std::uint64_t kind, const std::string& content,
                        const std::vector<std::vector<std::string>>& tags,
                        const std::string& groupId, const Account& account) override;
    std::unique_ptr<Subscription> groupEvents(
        std::function<void(const GroupEvent&)> onEvent) override;
    std::vector<StoredGroupEvent> storedGroupEvents(const std::string& groupId,
                                                    const std::vector<std::uint64_t>& kinds,
                                                    const Account& account) override;

private:
    template <typename Value>
    using Feeds = std::map<int, std::function<void(Value)>>;

    void failIfAsked();
    std::vector<MemberOutcome> outcomes(const std::vector<Member>& members);
    GroupRoster& rosterOf(const std::string& groupId);
    SignInProgress nextSignIn(const SignInProgress& fallback);
    template <typename Value>
    std::unique_ptr<Subscription> feed(Feeds<Value>& feeds, std::function<void(Value)> handler);

    std::recursive_mutex mutex_;
    std::vector<Account> accounts_;
    std::vector<AccountSetupState> setupStates_{AccountSetupState::networkReady};
    std::string secretKey_ = "nsec1test";
    OnlyAdminChats onlyAdminChats_;
    SignOutResult signOutResult_;
    std::optional<SignOutResult> unreadSignOut_;
    std::optional<Error> accountsFailure_;
    std::optional<Error> creationFailure_;
    int creations_ = 0;
    std::optional<Error> signInFailure_;
    std::function<void()> duringSignIn_;
    int signIns_ = 0;
    std::optional<Error> signOutFailure_;
    bool failsBeforeLeaving_ = false;
    std::function<void()> duringSending_;
    std::function<void()> duringSignOut_;
    std::vector<std::string> signedOut_;
    int closeCount_ = 0;
    std::optional<SignInProgress> pending_;
    std::vector<SignInProgress> signInResults_;
    std::vector<MemberOutcome::Status> memberOutcomes_;
    std::optional<Error> failure_;
    int notReadyCount_ = 0;
    std::optional<std::vector<Chat>> chats_;
    std::map<std::string, Conversation> conversations_;
    Conversation shown_;
    std::vector<std::vector<ChatMessage>> olderPages_;
    std::optional<Error> olderFailure_;
    int olderReads_ = 0;
    std::function<void()> duringLoadOlder_;

    int nextFeed_ = 0;
    Feeds<std::vector<Chat>> chatFeeds_;
    Feeds<Conversation> conversationFeeds_;
    Feeds<SignInProgress> signInFeeds_;

    std::vector<SignInCommand> commands_;
    std::vector<std::string> cancelledSignIns_;
    std::vector<std::string> sentTexts_;
    std::function<void()> onSendText_;
    std::map<std::string, std::string> drafts_;
    std::optional<Error> draftFailure_;
    bool isDiscarded_ = true;
    std::optional<Error> discardFailure_;
    std::vector<std::string> writes_;
    std::vector<std::string> readMarks_;
    std::vector<std::string> accepted_;
    std::vector<std::string> declined_;
    std::vector<CreatedGroup> createdGroups_;
    std::vector<std::vector<Member>> invited_;
    int restoredConnectivity_ = 0;
    bool isConnected_ = true;
    std::optional<Error> connectionFailure_;
    int connectionLooks_ = 0;
    std::map<std::string, std::vector<GroupMember>> groupMembers_;
    std::function<void()> duringMembers_;
    std::vector<SentEvent> sentEvents_;
    std::shared_ptr<FakeGroupHub> hub_;
    std::optional<Error> sendFailure_;
    std::optional<Error> catchUpFailure_;
    std::function<void()> duringCatchUp_;
    std::function<void()> duringRoster_;
    std::map<std::string, Error> rosterFailures_;
    std::vector<std::vector<std::string>> catchUps_;
    std::set<std::string> silent_;
    std::map<std::string, GroupRoster> rosters_;
    bool holdsBack_ = false;
    std::vector<GroupEvent> heldEvents_;
    std::vector<GroupEvent> refusedEvents_;
    std::function<void(const SentEvent&)> beforeSendEvent_;
    std::function<Timestamp()> now_ = [] { return static_cast<Timestamp>(std::time(nullptr)); };
    std::vector<GroupEvent> storedEvents_;
    std::shared_ptr<Listeners<GroupEvent>> eventFeeds_ = std::make_shared<Listeners<GroupEvent>>();
};

Account testAccount(const std::string& name);
Chat testChat(const std::string& id, bool invitation = false);
ChatMessage testMessage(const std::string& id, MessageContent content = std::string("hello"));
Conversation testConversation(std::vector<ChatMessage> messages = {}, bool canSend = true);
SignInProgress testSignIn(std::uint64_t revision = 1, bool ready = false,
                          std::vector<SignInProgress::Step> steps = {});

}  // namespace kannu::test
