#include "fake_chat_service.h"

#include <algorithm>
#include <cctype>
#include <ctime>
#include <iterator>
#include <utility>

namespace kannu::test {

namespace {

class FeedSubscription final : public Subscription {
public:
    explicit FeedSubscription(std::function<void()> end) : end_(std::move(end)) {}
    ~FeedSubscription() override { end_(); }

private:
    std::function<void()> end_;
};

// Without a copy, since a test looks for keys in the memory that is given back.
std::string_view trimmed(std::string_view text) {
    auto isSpace = [](unsigned char c) { return std::isspace(c) != 0; };
    auto begin = std::find_if_not(text.begin(), text.end(), isSpace);
    auto end = std::find_if_not(text.rbegin(), text.rend(), isSpace).base();
    return begin < end ? std::string_view(begin, end) : std::string_view();
}

}  // namespace

void FakeChatService::setAccounts(std::vector<Account> accounts) {
    std::lock_guard lock(mutex_);
    accounts_ = std::move(accounts);
}

void FakeChatService::setSetupStates(std::vector<AccountSetupState> states) {
    std::lock_guard lock(mutex_);
    setupStates_ = std::move(states);
}

void FakeChatService::setPending(std::optional<SignInProgress> pending) {
    std::lock_guard lock(mutex_);
    pending_ = std::move(pending);
}

void FakeChatService::setSignInResults(std::vector<SignInProgress> results) {
    std::lock_guard lock(mutex_);
    signInResults_ = std::move(results);
}

void FakeChatService::setMemberOutcomes(std::vector<MemberOutcome::Status> outcomes) {
    std::lock_guard lock(mutex_);
    memberOutcomes_ = std::move(outcomes);
}

void FakeChatService::setFailure(std::optional<Error> failure) {
    std::lock_guard lock(mutex_);
    failure_ = std::move(failure);
}

void FakeChatService::setSecretKey(std::string secretKey) {
    std::lock_guard lock(mutex_);
    secretKey_ = std::move(secretKey);
}

void FakeChatService::setOnlyAdminChats(OnlyAdminChats chats) {
    std::lock_guard lock(mutex_);
    onlyAdminChats_ = std::move(chats);
}

void FakeChatService::setSignOutResult(SignOutResult result) {
    std::lock_guard lock(mutex_);
    signOutResult_ = result;
}

void FakeChatService::setUnreadSignOut(std::optional<SignOutResult> result) {
    std::lock_guard lock(mutex_);
    unreadSignOut_ = result;
}

void FakeChatService::setAccountsFailure(std::optional<Error> failure) {
    std::lock_guard lock(mutex_);
    accountsFailure_ = std::move(failure);
}

void FakeChatService::setCreationFailure(std::optional<Error> failure) {
    std::lock_guard lock(mutex_);
    creationFailure_ = std::move(failure);
}

int FakeChatService::creations() {
    std::lock_guard lock(mutex_);
    return creations_;
}

void FakeChatService::setSignInFailure(std::optional<Error> failure) {
    std::lock_guard lock(mutex_);
    signInFailure_ = std::move(failure);
}

void FakeChatService::onSignIn(std::function<void()> during) {
    std::lock_guard lock(mutex_);
    duringSignIn_ = std::move(during);
}

int FakeChatService::signIns() {
    std::lock_guard lock(mutex_);
    return signIns_;
}

void FakeChatService::setSignOutFailure(std::optional<Error> failure, bool isBeforeLeaving) {
    std::lock_guard lock(mutex_);
    signOutFailure_ = std::move(failure);
    failsBeforeLeaving_ = isBeforeLeaving;
}

void FakeChatService::onSending(std::function<void()> during) {
    std::lock_guard lock(mutex_);
    duringSending_ = std::move(during);
}

void FakeChatService::onSignOut(std::function<void()> during) {
    std::lock_guard lock(mutex_);
    duringSignOut_ = std::move(during);
}

std::vector<std::string> FakeChatService::signedOut() {
    std::lock_guard lock(mutex_);
    return signedOut_;
}

int FakeChatService::closeCount() {
    std::lock_guard lock(mutex_);
    return closeCount_;
}

void FakeChatService::close() {
    std::lock_guard lock(mutex_);
    ++closeCount_;
}

std::string FakeChatService::secretKey(const Account&) {
    std::lock_guard lock(mutex_);
    failIfAsked();
    return secretKey_;
}

OnlyAdminChats FakeChatService::onlyAdminChats(const Account&) {
    std::lock_guard lock(mutex_);
    failIfAsked();
    return onlyAdminChats_;
}

SignOutResult FakeChatService::signOut(const Account& account,
                                       const std::function<void()>& leaveRooms,
                                       const std::function<bool()>& endShares) {
    std::function<void()> during;
    {
        std::lock_guard lock(mutex_);
        if (signOutFailure_ && failsBeforeLeaving_) throw *signOutFailure_;
        unreadSignOut_ = SignOutResult::interrupted();
        during = duringSignOut_;
    }
    try {
        if (leaveRooms) leaveRooms();
    } catch (const std::exception&) {
    }
    bool isSharingUntold = false;
    try {
        isSharingUntold = endShares && !endShares();
    } catch (const std::exception&) {
        isSharingUntold = true;
    }
    if (during) during();
    std::lock_guard lock(mutex_);
    if (signOutFailure_) {
        unreadSignOut_.reset();
        throw *signOutFailure_;
    }
    std::erase_if(accounts_, [&](const Account& each) { return each.id == account.id; });
    signedOut_.push_back(account.id);
    SignOutResult result = signOutResult_;
    result.isSharingUntold = result.isSharingUntold || isSharingUntold;
    unreadSignOut_ = result;
    return result;
}

std::optional<SignOutResult> FakeChatService::unreadSignOut() {
    std::lock_guard lock(mutex_);
    return unreadSignOut_;
}

void FakeChatService::signOutWasRead() {
    std::lock_guard lock(mutex_);
    unreadSignOut_.reset();
}

void FakeChatService::setNotReadyCount(int count) {
    std::lock_guard lock(mutex_);
    notReadyCount_ = count;
}

void FakeChatService::setChats(std::vector<Chat> chats) {
    std::lock_guard lock(mutex_);
    chats_ = std::move(chats);
}

void FakeChatService::setConversation(const std::string& groupId, Conversation conversation) {
    std::lock_guard lock(mutex_);
    conversations_[groupId] = std::move(conversation);
}

void FakeChatService::setOlderPages(std::vector<std::vector<ChatMessage>> pages) {
    std::lock_guard lock(mutex_);
    olderPages_ = std::move(pages);
}

void FakeChatService::setOlderFailure(std::optional<Error> failure) {
    std::lock_guard lock(mutex_);
    olderFailure_ = std::move(failure);
}

int FakeChatService::olderReads() {
    std::lock_guard lock(mutex_);
    return olderReads_;
}

void FakeChatService::onLoadOlder(std::function<void()> during) {
    std::lock_guard lock(mutex_);
    duringLoadOlder_ = std::move(during);
}

void FakeChatService::pushChats(const std::vector<Chat>& chats) {
    std::lock_guard lock(mutex_);
    for (auto& [id, handler] : chatFeeds_) handler(chats);
}

void FakeChatService::pushConversation(const Conversation& conversation) {
    std::lock_guard lock(mutex_);
    shown_ = conversation;
    for (auto& [id, handler] : conversationFeeds_) handler(conversation);
}

void FakeChatService::pushSignIn(const SignInProgress& progress) {
    std::lock_guard lock(mutex_);
    for (auto& [id, handler] : signInFeeds_) handler(progress);
}

int FakeChatService::openChatFeeds() {
    std::lock_guard lock(mutex_);
    return int(chatFeeds_.size());
}

int FakeChatService::openConversationFeeds() {
    std::lock_guard lock(mutex_);
    return int(conversationFeeds_.size());
}

int FakeChatService::openSignInFeeds() {
    std::lock_guard lock(mutex_);
    return int(signInFeeds_.size());
}

std::vector<SignInCommand> FakeChatService::commands() {
    std::lock_guard lock(mutex_);
    return commands_;
}

std::vector<std::string> FakeChatService::cancelledSignIns() {
    std::lock_guard lock(mutex_);
    return cancelledSignIns_;
}

std::vector<std::string> FakeChatService::sentTexts() {
    std::lock_guard lock(mutex_);
    return sentTexts_;
}

void FakeChatService::onSendText(std::function<void()> work) {
    std::lock_guard lock(mutex_);
    onSendText_ = std::move(work);
}

void FakeChatService::setDraft(const std::string& text, const std::string& groupId) {
    std::lock_guard lock(mutex_);
    drafts_[groupId] = text;
}

void FakeChatService::setDraftFailure(std::optional<Error> failure) {
    std::lock_guard lock(mutex_);
    draftFailure_ = std::move(failure);
}

void FakeChatService::setDiscardAnswer(bool isDiscarded) {
    std::lock_guard lock(mutex_);
    isDiscarded_ = isDiscarded;
}

void FakeChatService::setDiscardFailure(std::optional<Error> failure) {
    std::lock_guard lock(mutex_);
    discardFailure_ = std::move(failure);
}

std::vector<std::string> FakeChatService::writes() {
    std::lock_guard lock(mutex_);
    return writes_;
}

std::vector<std::string> FakeChatService::readMarks() {
    std::lock_guard lock(mutex_);
    return readMarks_;
}

std::vector<std::string> FakeChatService::accepted() {
    std::lock_guard lock(mutex_);
    return accepted_;
}

std::vector<std::string> FakeChatService::declined() {
    std::lock_guard lock(mutex_);
    return declined_;
}

std::vector<FakeChatService::CreatedGroup> FakeChatService::createdGroups() {
    std::lock_guard lock(mutex_);
    return createdGroups_;
}

std::vector<std::vector<Member>> FakeChatService::invited() {
    std::lock_guard lock(mutex_);
    return invited_;
}

int FakeChatService::restoredConnectivity() {
    std::lock_guard lock(mutex_);
    return restoredConnectivity_;
}

void FakeChatService::setIsConnected(bool isConnected) {
    std::lock_guard lock(mutex_);
    isConnected_ = isConnected;
}

void FakeChatService::setConnectionFailure(std::optional<Error> failure) {
    std::lock_guard lock(mutex_);
    connectionFailure_ = std::move(failure);
}

int FakeChatService::connectionLooks() {
    std::lock_guard lock(mutex_);
    return connectionLooks_;
}

void FakeChatService::failIfAsked() {
    if (failure_) throw *failure_;
}

void FakeChatService::start() {
    std::lock_guard lock(mutex_);
    failIfAsked();
}

void FakeChatService::connectivityRestored() {
    std::lock_guard lock(mutex_);
    ++restoredConnectivity_;
}

bool FakeChatService::isConnected() {
    std::lock_guard lock(mutex_);
    ++connectionLooks_;
    if (connectionFailure_) throw *connectionFailure_;
    return isConnected_;
}

std::set<std::string> FakeChatService::catchUp(const std::vector<std::string>& groupIds,
                                               const Account&) {
    std::function<void()> during;
    {
        std::lock_guard lock(mutex_);
        catchUps_.push_back(groupIds);
        failIfAsked();
        if (catchUpFailure_) throw *catchUpFailure_;
        during = duringCatchUp_;
    }
    if (during) during();
    std::set<std::string> answered(groupIds.begin(), groupIds.end());
    std::lock_guard lock(mutex_);
    std::erase_if(answered, [this](const std::string& groupId) {
        return silent_.contains(groupId) || rosterOf(groupId).isDisbanded;
    });
    return answered;
}

std::vector<Account> FakeChatService::accounts() {
    std::lock_guard lock(mutex_);
    if (accountsFailure_) throw *accountsFailure_;
    return accounts_;
}

Account FakeChatService::createAccount() {
    std::lock_guard lock(mutex_);
    ++creations_;
    failIfAsked();
    if (creationFailure_) throw *creationFailure_;
    Account account = testAccount("created");
    accounts_.push_back(account);
    return account;
}

AccountSetupState FakeChatService::setupState(const Account&) {
    std::lock_guard lock(mutex_);
    if (setupStates_.size() > 1) {
        const AccountSetupState state = setupStates_.front();
        setupStates_.erase(setupStates_.begin());
        return state;
    }
    return setupStates_.front();
}

SignInProgress FakeChatService::nextSignIn(const SignInProgress& fallback) {
    if (signInResults_.empty()) return fallback;
    SignInProgress next = signInResults_.front();
    signInResults_.erase(signInResults_.begin());
    return next;
}

void FakeChatService::checkOtherKey(const std::string& key, const Account&) {
    std::lock_guard lock(mutex_);
    failIfAsked();
    const std::string_view other = trimmed(key);
    if (!other.starts_with("nsec1")) throw Error(Error::Code::invalidSecretKey, "not an nsec");
    if (other == secretKey_) throw Error(Error::Code::accountAlreadyOnDevice, "its own");
}

SignInProgress FakeChatService::beginSignIn(const std::string& secretKey) {
    std::function<void()> during;
    {
        std::lock_guard lock(mutex_);
        during = duringSignIn_;
    }
    if (during) during();
    std::lock_guard lock(mutex_);
    failIfAsked();
    if (signInFailure_) throw *signInFailure_;
    if (!trimmed(secretKey).starts_with("nsec1"))
        throw Error(Error::Code::invalidSecretKey, "not an nsec");
    ++signIns_;
    unreadSignOut_.reset();
    return nextSignIn(testSignIn());
}

std::optional<SignInProgress> FakeChatService::pendingSignIn(const std::string&) {
    std::lock_guard lock(mutex_);
    return pending_;
}

template <typename Value>
std::unique_ptr<Subscription> FakeChatService::feed(Feeds<Value>& feeds,
                                                    std::function<void(Value)> handler) {
    const int id = nextFeed_++;
    feeds.emplace(id, std::move(handler));
    return std::make_unique<FeedSubscription>([self = weak_from_this(), &feeds, id] {
        if (auto alive = self.lock()) {
            std::lock_guard lock(alive->mutex_);
            feeds.erase(id);
        }
    });
}

std::unique_ptr<Subscription> FakeChatService::signInUpdates(
    const std::string&, std::function<void(SignInProgress)> onUpdate, ErrorHandler) {
    std::lock_guard lock(mutex_);
    return feed(signInFeeds_, std::move(onUpdate));
}

SignInProgress FakeChatService::continueSignIn(const std::string&) {
    std::lock_guard lock(mutex_);
    failIfAsked();
    return nextSignIn(pending_ ? *pending_ : testSignIn());
}

SignInProgress FakeChatService::performSignIn(const SignInCommand& command,
                                              const SignInProgress& progress) {
    std::lock_guard lock(mutex_);
    failIfAsked();
    commands_.push_back(command);
    return nextSignIn(progress);
}

void FakeChatService::cancelSignIn(const std::string& accountId) {
    std::lock_guard lock(mutex_);
    cancelledSignIns_.push_back(accountId);
    pending_.reset();
    std::erase_if(accounts_, [&](const Account& account) { return account.id == accountId; });
}

// An npub1 followed by any name: the name is the account's id.
Member FakeChatService::resolveMember(const std::string& reference) {
    const std::string text(trimmed(reference));
    if (!text.starts_with("npub1")) throw Error(Error::Code::invalidMemberReference, "no npub");
    return {text.substr(5), text};
}

std::vector<MemberOutcome> FakeChatService::outcomes(const std::vector<Member>& members) {
    std::vector<MemberOutcome> result;
    for (std::size_t i = 0; i < members.size(); ++i)
        result.push_back({members[i].id, i < memberOutcomes_.size()
                                             ? memberOutcomes_[i]
                                             : MemberOutcome::Status::added});
    return result;
}

GroupCreation FakeChatService::createGroup(const std::string& name,
                                           const std::vector<Member>& members, const Account&) {
    std::lock_guard lock(mutex_);
    failIfAsked();
    createdGroups_.push_back({name, members});
    auto result = outcomes(members);
    const bool created =
        members.empty() || std::any_of(result.begin(), result.end(), [](const MemberOutcome& o) {
            return o.status == MemberOutcome::Status::added;
        });
    GroupCreation creation;
    if (created) creation.groupId = "group-" + std::to_string(createdGroups_.size());
    creation.outcomes = std::move(result);
    return creation;
}

std::vector<MemberOutcome> FakeChatService::invite(const std::vector<Member>& members,
                                                   const std::string&, const Account&) {
    std::lock_guard lock(mutex_);
    failIfAsked();
    invited_.push_back(members);
    return outcomes(members);
}

void FakeChatService::acceptInvitation(const std::string& groupId, const Account&) {
    std::lock_guard lock(mutex_);
    failIfAsked();
    accepted_.push_back(groupId);
}

void FakeChatService::declineInvitation(const std::string& groupId, const Account&) {
    std::lock_guard lock(mutex_);
    failIfAsked();
    declined_.push_back(groupId);
}

std::vector<GroupMember> FakeChatService::members(const std::string& groupId, const Account&) {
    std::function<void()> during;
    {
        std::lock_guard lock(mutex_);
        during = duringMembers_;
    }
    if (during) during();
    std::lock_guard lock(mutex_);
    failIfAsked();
    auto found = groupMembers_.find(groupId);
    return found == groupMembers_.end() ? std::vector<GroupMember>() : found->second;
}

GroupRoster FakeChatService::roster(const std::string& groupId, const Account&) {
    std::function<void()> during;
    GroupRoster result;
    {
        std::lock_guard lock(mutex_);
        failIfAsked();
        const auto failure = rosterFailures_.find(groupId);
        if (failure != rosterFailures_.end()) throw failure->second;
        result = rosterOf(groupId);
        during = duringRoster_;
    }
    if (during) during();
    return result;
}

void FakeChatService::setRosterFailure(std::optional<Error> failure, const std::string& groupId) {
    std::lock_guard lock(mutex_);
    rosterFailures_.erase(groupId);
    if (failure) rosterFailures_.emplace(groupId, *failure);
}

void FakeChatService::onRoster(std::function<void()> during) {
    std::lock_guard lock(mutex_);
    duringRoster_ = std::move(during);
}

// Called with the lock held.
GroupRoster& FakeChatService::rosterOf(const std::string& groupId) {
    return rosters_.try_emplace(groupId, GroupRoster{true, 0, {}}).first->second;
}

std::unique_ptr<Subscription> FakeChatService::chats(
    const Account&, std::function<void(std::vector<Chat>)> onUpdate, ErrorHandler) {
    std::lock_guard lock(mutex_);
    failIfAsked();
    if (notReadyCount_ > 0) {
        --notReadyCount_;
        throw Error(Error::Code::notReady, "not ready");
    }
    if (chats_) onUpdate(*chats_);
    return feed(chatFeeds_, std::move(onUpdate));
}

std::unique_ptr<Subscription> FakeChatService::conversation(
    const std::string& groupId, const Account&, std::function<void(Conversation)> onUpdate,
    ErrorHandler) {
    std::lock_guard lock(mutex_);
    failIfAsked();
    if (notReadyCount_ > 0) {
        --notReadyCount_;
        throw Error(Error::Code::notReady, "not ready");
    }
    if (auto found = conversations_.find(groupId); found != conversations_.end()) {
        shown_ = found->second;
        onUpdate(shown_);
    }
    return feed(conversationFeeds_, std::move(onUpdate));
}

std::optional<int> FakeChatService::loadOlder(const std::string&, const Account&) {
    std::function<void()> during;
    {
        std::lock_guard lock(mutex_);
        failIfAsked();
        ++olderReads_;
        during = duringLoadOlder_;
    }
    if (during) during();
    std::lock_guard lock(mutex_);
    if (olderFailure_) throw *olderFailure_;
    if (olderPages_.empty()) return std::nullopt;
    const std::vector<ChatMessage> page = std::move(olderPages_.front());
    olderPages_.erase(olderPages_.begin());
    Conversation shown = shown_;
    shown.messages.insert(shown.messages.begin(), page.begin(), page.end());
    shown.hasOlder = !olderPages_.empty();
    pushConversation(shown);
    return static_cast<int>(page.size());
}

void FakeChatService::sendText(const std::string& text, const std::string&, const Account&) {
    std::function<void()> work;
    {
        std::lock_guard lock(mutex_);
        work = onSendText_;
    }
    if (work) work();
    std::lock_guard lock(mutex_);
    failIfAsked();
    sentTexts_.push_back(text);
    writes_.push_back("sent " + text);
}

bool FakeChatService::discardFailedSend(const std::string& messageId, const std::string&,
                                        const Account&) {
    std::lock_guard lock(mutex_);
    if (discardFailure_) throw *discardFailure_;
    writes_.push_back("discarded " + messageId);
    return isDiscarded_;
}

std::string FakeChatService::draft(const std::string& groupId, const Account&) {
    std::lock_guard lock(mutex_);
    if (draftFailure_) throw *draftFailure_;
    return drafts_[groupId];
}

void FakeChatService::saveDraft(const std::string& text, const std::string& groupId,
                                const Account&) {
    std::lock_guard lock(mutex_);
    if (draftFailure_) throw *draftFailure_;
    if (std::exchange(drafts_[groupId], text) != text) writes_.push_back("stored " + text);
}

void FakeChatService::markRead(const std::string& messageId, const std::string&,
                               const Account&) {
    std::lock_guard lock(mutex_);
    readMarks_.push_back(messageId);
}

bool FakeChatService::sendGroupEvent(std::uint64_t kind, const std::string& content,
                                     const std::vector<std::vector<std::string>>&,
                                     const std::string& groupId, const Account& account) {
    std::function<void()> during;
    {
        std::lock_guard lock(mutex_);
        during = duringSending_;
    }
    if (during) during();
    std::shared_ptr<FakeGroupHub> hub;
    std::function<void(const SentEvent&)> before;
    {
        std::lock_guard lock(mutex_);
        before = beforeSendEvent_;
    }
    if (before) before({kind, content, groupId});
    {
        std::lock_guard lock(mutex_);
        failIfAsked();
        if (sendFailure_) throw *sendFailure_;
        if (rosterOf(groupId).isDisbanded) throw Error(Error::Code::other, "disbanded");
        sentEvents_.push_back({kind, content, groupId});
        if (holdsBack_) {
            GroupMessage message;
            message.id = "held-" + std::to_string(sentEvents_.size());
            message.senderId = account.id;
            message.kind = kind;
            message.content = content;
            message.sentAt = now_();
            heldEvents_.push_back({account.id, groupId, message});
            return false;
        }
        hub = hub_;
    }
    if (hub) hub->carry(kind, content, groupId, account.id);
    return true;
}

std::unique_ptr<Subscription> FakeChatService::groupEvents(
    std::function<void(const GroupEvent&)> onEvent) {
    return eventFeeds_->add(std::move(onEvent));
}

std::vector<StoredGroupEvent> FakeChatService::storedGroupEvents(
    const std::string& groupId, const std::vector<std::uint64_t>& kinds, const Account& account) {
    std::lock_guard lock(mutex_);
    failIfAsked();
    std::vector<StoredGroupEvent> result;
    const auto add = [&](const std::vector<GroupEvent>& events, bool arePublished) {
        for (const auto& event : events) {
            const auto& message = std::get<GroupMessage>(event.payload);
            if (event.groupId == groupId && event.accountId == account.id &&
                std::find(kinds.begin(), kinds.end(), message.kind) != kinds.end())
                result.push_back({message, arePublished});
        }
    };
    add(storedEvents_, true);
    add(heldEvents_, false);
    add(refusedEvents_, false);
    return result;
}

void FakeChatService::setMembers(const std::vector<std::string>& names,
                                 const std::string& groupId) {
    std::vector<GroupMember> members;
    for (const auto& name : names) {
        std::string display = name;
        if (!display.empty()) display[0] = char(std::toupper(static_cast<unsigned char>(display[0])));
        members.push_back({name, display});
    }
    std::lock_guard lock(mutex_);
    auto& devices = rosterOf(groupId).devices;
    devices.clear();
    for (const auto& member : members) devices[member.id] = 1;
    groupMembers_[groupId] = std::move(members);
}

void FakeChatService::setDeviceCount(int count, const std::string& memberId,
                                     const std::string& groupId) {
    std::lock_guard lock(mutex_);
    rosterOf(groupId).devices[memberId] = count;
}

void FakeChatService::setEpoch(std::uint64_t epoch, const std::string& groupId) {
    std::lock_guard lock(mutex_);
    rosterOf(groupId).epoch = epoch;
}

void FakeChatService::setIsInGroup(bool isInGroup, const std::string& groupId) {
    std::lock_guard lock(mutex_);
    rosterOf(groupId).isThisDeviceIn = isInGroup;
}

void FakeChatService::disband(const std::string& groupId) {
    std::lock_guard lock(mutex_);
    rosterOf(groupId).isThisDeviceIn = false;
    rosterOf(groupId).isDisbanded = true;
}

void FakeChatService::setHoldsBack(bool holdsBack) {
    std::lock_guard lock(mutex_);
    holdsBack_ = holdsBack;
}

void FakeChatService::publishHeld() {
    std::vector<GroupEvent> held;
    std::shared_ptr<FakeGroupHub> hub;
    {
        std::lock_guard lock(mutex_);
        held.swap(heldEvents_);
        hub = hub_;
    }
    for (const auto& event : held) {
        const auto& message = std::get<GroupMessage>(event.payload);
        if (hub) hub->carry(message.kind, message.content, event.groupId, message.senderId);
    }
}

void FakeChatService::dropHeld() {
    std::lock_guard lock(mutex_);
    heldEvents_.clear();
}

void FakeChatService::refuseHeld() {
    std::lock_guard lock(mutex_);
    std::move(heldEvents_.begin(), heldEvents_.end(), std::back_inserter(refusedEvents_));
    heldEvents_.clear();
}

void FakeChatService::setClock(std::function<Timestamp()> now) {
    std::lock_guard lock(mutex_);
    now_ = std::move(now);
}

void FakeChatService::onSendEvent(std::function<void(const SentEvent&)> before) {
    std::lock_guard lock(mutex_);
    beforeSendEvent_ = std::move(before);
}

void FakeChatService::invalidate(const std::string& content) {
    std::lock_guard lock(mutex_);
    std::erase_if(storedEvents_, [&](const GroupEvent& event) {
        return std::get<GroupMessage>(event.payload).content == content;
    });
}

void FakeChatService::setCatchUpFailure(std::optional<Error> failure) {
    std::lock_guard lock(mutex_);
    catchUpFailure_ = std::move(failure);
}

void FakeChatService::onCatchUp(std::function<void()> during) {
    std::lock_guard lock(mutex_);
    duringCatchUp_ = std::move(during);
}

void FakeChatService::setIsSilent(bool isSilent, const std::string& groupId) {
    std::lock_guard lock(mutex_);
    if (isSilent)
        silent_.insert(groupId);
    else
        silent_.erase(groupId);
}

std::vector<std::vector<std::string>> FakeChatService::catchUps() {
    std::lock_guard lock(mutex_);
    return catchUps_;
}

void FakeChatService::setSendFailure(std::optional<Error> failure) {
    std::lock_guard lock(mutex_);
    sendFailure_ = std::move(failure);
}

void FakeChatService::onMembers(std::function<void()> during) {
    std::lock_guard lock(mutex_);
    duringMembers_ = std::move(during);
}

void FakeChatService::setHub(std::shared_ptr<FakeGroupHub> hub) {
    std::lock_guard lock(mutex_);
    hub_ = std::move(hub);
}

void FakeChatService::pushEvent(const GroupEvent& event) {
    if (std::holds_alternative<GroupMessage>(event.payload)) {
        std::lock_guard lock(mutex_);
        storedEvents_.push_back(event);
    }
    eventFeeds_->deliver(event);
}

int FakeChatService::openEventFeeds() {
    return eventFeeds_->count();
}

std::vector<FakeChatService::SentEvent> FakeChatService::sentEvents() {
    std::lock_guard lock(mutex_);
    return sentEvents_;
}

void FakeGroupHub::add(const std::shared_ptr<FakeChatService>& service,
                       const std::string& accountId) {
    std::lock_guard lock(mutex_);
    services_.emplace_back(accountId, service);
}

void FakeGroupHub::carry(std::uint64_t kind, const std::string& content,
                         const std::string& groupId, const std::string& senderId) {
    std::vector<std::pair<std::string, std::shared_ptr<FakeChatService>>> reached;
    GroupMessage message;
    {
        std::lock_guard lock(mutex_);
        for (const auto& [accountId, service] : services_)
            if (auto alive = service.lock()) reached.emplace_back(accountId, alive);
        message.id = "hub-" + std::to_string(nextId_++);
    }
    message.senderId = senderId;
    message.kind = kind;
    message.content = content;
    message.sentAt = static_cast<Timestamp>(std::time(nullptr));
    for (const auto& [accountId, service] : reached)
        service->pushEvent(GroupEvent{accountId, groupId, message});
}

Account testAccount(const std::string& name) {
    return {name, name, "npub1" + name, name};
}

Chat testChat(const std::string& id, bool invitation) {
    Chat chat;
    chat.id = id;
    chat.title = {ChatTitle::Kind::named, id, std::nullopt};
    chat.isInvitation = invitation;
    return chat;
}

ChatMessage testMessage(const std::string& id, MessageContent content) {
    ChatMessage message;
    message.id = id;
    message.senderId = "peer";
    message.senderName = "Peer";
    message.content = std::move(content);
    return message;
}

Conversation testConversation(std::vector<ChatMessage> messages, bool canSend) {
    Conversation conversation;
    conversation.title = {ChatTitle::Kind::named, "Group", std::nullopt};
    conversation.memberCount = 2;
    conversation.messages = std::move(messages);
    conversation.canSend = canSend;
    conversation.canInvite = true;
    return conversation;
}

SignInProgress testSignIn(std::uint64_t revision, bool ready,
                          std::vector<SignInProgress::Step> steps) {
    SignInProgress progress;
    progress.accountId = "imported";
    progress.revision = revision;
    progress.isReady = ready;
    progress.steps = std::move(steps);
    return progress;
}

}  // namespace kannu::test
