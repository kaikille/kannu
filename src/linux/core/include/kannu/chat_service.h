#pragma once

#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <vector>

#include "kannu/chat_writing.h"
#include "kannu/models.h"

namespace kannu {

// Updates flow while it lives. Destroying it stops them and waits for a handler that runs, so a
// handler never destroys its own subscription.
class Subscription {
public:
    virtual ~Subscription() = default;
};

using ErrorHandler = std::function<void(const Error&)>;

// Everything the app asks of the chat backend; KannuClient is the one that talks to Marmot C.
// Every call blocks until Marmot C answers, so the app makes them off its UI thread, and
// handlers run on threads of the service's own.
class ChatService {
public:
    virtual ~ChatService() = default;

    virtual void start() = 0;
    virtual void close() = 0;
    // Tells Marmot the network is usable again, so sends waiting on a retry go out now.
    virtual void connectivityRestored() = 0;
    // Whether a relay is connected now, whichever account uses it. Throws when Marmot cannot tell.
    virtual bool isConnected() = 0;
    // The groups among these whose relays answered in this call, with everything they had to say
    // taken in, so that the rosters are as the relays have them. Blocks for 3 to 11 seconds, and
    // for some 12 more for each message that the account is sending to a silent relay. Throws when
    // Marmot cannot tell.
    virtual std::set<std::string> catchUp(const std::vector<std::string>& groupIds,
                                          const Account& account) = 0;

    virtual std::vector<Account> accounts() = 0;
    virtual Account createAccount() = 0;
    virtual AccountSetupState setupState(const Account& account) = 0;

    // The account's key as an nsec, for the person to keep. The caller wipes it. Never logged.
    virtual std::string secretKey(const Account& account) = 0;
    // The chats with other members whose only admin is the account, also where another of its
    // devices is listed. It cannot leave them.
    virtual OnlyAdminChats onlyAdminChats(const Account& account) = 0;
    // Leaves the account's chats and removes its key and its messages from this device, which can
    // take minutes. End every subscription first. unreadSignOut says from the first step on that
    // it was interrupted, so an app that ends meanwhile finds that at the next start. Then
    // leaveRooms runs, on the calling thread, to leave a joined room, and beside it endShares, to
    // end the account's location shares, which answers whether every group was told. The chats are
    // left after both, and what either throws stops nothing. An error means that the account is
    // still there; with leaveRooms not run, nothing was begun. After an answer, close the service:
    // the next one made on the storage erases what is left of it.
    virtual SignOutResult signOut(const Account& account,
                                  const std::function<void()>& leaveRooms = {},
                                  const std::function<bool()>& endShares = {}) = 0;
    // What the last sign-out left behind, kept over a restart of the app until it was read. With
    // the account still listed and isRemoved false, that sign-out did not finish.
    virtual std::optional<SignOutResult> unreadSignOut() = 0;
    virtual void signOutWasRead() = 0;

    // Throws what beginSignIn would for anything but an nsec, and accountAlreadyOnDevice for the
    // account's own. Asked before the account makes room for another key.
    virtual void checkOtherKey(const std::string& key, const Account& account) = 0;
    // Takes an nsec only: Marmot would open a read-only account for an npub.
    virtual SignInProgress beginSignIn(const std::string& secretKey) = 0;
    // The unfinished sign-in of an account, or empty when it has none.
    virtual std::optional<SignInProgress> pendingSignIn(const std::string& accountId) = 0;
    virtual std::unique_ptr<Subscription> signInUpdates(
        const std::string& accountId, std::function<void(SignInProgress)> onUpdate,
        ErrorHandler onError) = 0;
    // Runs the checks until they finish or need the user.
    virtual SignInProgress continueSignIn(const std::string& accountId) = 0;
    virtual SignInProgress performSignIn(const SignInCommand& command,
                                         const SignInProgress& progress) = 0;
    // Deletes the key. With no other account, close the service then: the next one made on the
    // storage erases what the checks met of the key's id, npub and name.
    virtual void cancelSignIn(const std::string& accountId) = 0;

    // Reads an npub, a hex key, an nprofile or a nostr: link.
    virtual Member resolveMember(const std::string& reference) = 0;
    virtual GroupCreation createGroup(const std::string& name, const std::vector<Member>& members,
                                      const Account& account) = 0;
    virtual std::vector<MemberOutcome> invite(const std::vector<Member>& members,
                                              const std::string& groupId,
                                              const Account& account) = 0;
    virtual void acceptInvitation(const std::string& groupId, const Account& account) = 0;
    virtual void declineInvitation(const std::string& groupId, const Account& account) = 0;
    // The accounts in the group now, each once however many devices it has there.
    virtual std::vector<GroupMember> members(const std::string& groupId,
                                             const Account& account) = 0;
    virtual GroupRoster roster(const std::string& groupId, const Account& account) = 0;

    virtual std::unique_ptr<Subscription> chats(const Account& account,
                                                std::function<void(std::vector<Chat>)> onUpdate,
                                                ErrorHandler onError) = 0;
    virtual std::unique_ptr<Subscription> conversation(
        const std::string& groupId, const Account& account,
        std::function<void(Conversation)> onUpdate, ErrorHandler onError) = 0;
    // Has an open conversation reach further back, through its onUpdate, and answers how many
    // messages it gained: none when those rows are all ones no chat shows. Empty when there is
    // nothing older.
    virtual std::optional<int> loadOlder(const std::string& groupId, const Account& account) = 0;
    virtual void sendText(const std::string& text, const std::string& groupId,
                          const Account& account) = 0;
    // Takes a message that no relay is known to have taken from this device's chat. False when it
    // is no longer such a message. Throws notReady while Marmot may still publish it.
    virtual bool discardFailedSend(const std::string& messageId, const std::string& groupId,
                                   const Account& account) = 0;
    // What was written in the chat and not sent, or an empty text.
    virtual std::string draft(const std::string& groupId, const Account& account) = 0;
    // One of white space alone counts as none.
    virtual void saveDraft(const std::string& text, const std::string& groupId,
                           const Account& account) = 0;
    // Used on the app's thread alone, unlike the calls above.
    ChatWritings& writings() { return writings_; }
    virtual void markRead(const std::string& messageId, const std::string& groupId,
                          const Account& account) = 0;

    // Sends an app-defined event to the group, encrypted like any message. The voice room's
    // events and those of a location share go through here. False while Marmot holds it back,
    // which can end in dropping it: storedGroupEvents tells.
    virtual bool sendGroupEvent(std::uint64_t kind, const std::string& content,
                                const std::vector<std::vector<std::string>>& tags,
                                const std::string& groupId, const Account& account) = 0;
    // Every group event of every account on this device, from the moment of the call.
    virtual std::unique_ptr<Subscription> groupEvents(
        std::function<void(const GroupEvent&)> onEvent) = 0;
    // The group's events of these kinds that this device has stored, the newest last. One the
    // group went on without is not among them. One of this device's own that was dropped stays, as
    // not published.
    virtual std::vector<StoredGroupEvent> storedGroupEvents(
        const std::string& groupId, const std::vector<std::uint64_t>& kinds,
        const Account& account) = 0;

private:
    ChatWritings writings_;
};

}  // namespace kannu
