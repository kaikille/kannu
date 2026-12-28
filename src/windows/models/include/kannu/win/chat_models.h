#pragma once

#include <atomic>
#include <chrono>
#include <map>
#include <memory>
#include <optional>
#include <string>

#include "kannu/chat_service.h"
#include "kannu/connection_watch.h"
#include "kannu/win/rows.h"
#include "kannu/win/view_model.h"

namespace kannu::win {

class ChatListModel final : public ViewModel {
public:
    ChatListModel(Dispatcher& dispatcher, Account account, std::shared_ptr<ChatService> service,
                  std::chrono::milliseconds retryInterval = std::chrono::seconds(1));

    const ChatRows& chats() const { return chats_; }
    const ChatRows& invitations() const { return invitations_; }
    ChatRows& chats() { return chats_; }
    ChatRows& invitations() { return invitations_; }
    bool isLoaded() const { return isLoaded_; }
    // The invitation being accepted or declined, empty when none is.
    const std::string& answering() const { return answering_; }
    // By chat id, for a view that names a chat it does not list, such as the bar of the voice
    // room the device is in.
    const std::map<std::string, ChatTitle>& titles() const { return titles_; }

    // What an accept waits for, off the app's thread. When it fails, the accept goes on. Call
    // before the first accept.
    void setBeforeAccepting(std::function<void(const std::string& groupId)> before) {
        beforeAccepting_ = std::move(before);
    }
    // Follows the account's chat list until the model goes away.
    void observe();
    void accept(const std::string& groupId);
    void decline(const std::string& groupId);

private:
    void install(const std::vector<Chat>& rows);
    void answer(const std::string& groupId, bool accept);

    Account account_;
    std::shared_ptr<ChatService> service_;
    std::chrono::milliseconds retryInterval_;
    std::unique_ptr<Subscription> feed_;
    bool isObserving_ = false;
    ChatRows chats_;
    ChatRows invitations_;
    bool isLoaded_ = false;
    std::string answering_;
    std::function<void(const std::string&)> beforeAccepting_;
    std::map<std::string, ChatTitle> titles_;
};

// Looks whether a relay is connected, from when it is made until it goes away.
class ConnectionModel final : public ViewModel {
public:
    ConnectionModel(Dispatcher& dispatcher, std::shared_ptr<ChatService> service,
                    std::chrono::milliseconds interval = ConnectionWatch::interval);

    // Whether there was none for so long that the chats say so. changed comes only with this.
    bool isLost() const { return watch_.isLost(); }

private:
    void look();

    std::shared_ptr<ChatService> service_;
    const std::chrono::milliseconds interval_;
    ConnectionWatch watch_;
};

// What of a chat a person can see, as the view finds it.
struct ChatSight {
    // The chat's last row when its end is on screen, and none while the person is further up.
    std::optional<std::string> lastRow;
    // Not while the window is minimised or the screen is off.
    bool isWindowShown = false;
    // The chat's first row while any of it is on screen.
    std::optional<std::string> firstRow = std::nullopt;
    // Whether the messages are being scrolled.
    bool isMoving = false;
};

class ConversationModel final : public ViewModel {
public:
    // More messages than a screen shows.
    static constexpr int screenful = 40;

    ConversationModel(Dispatcher& dispatcher, Account account, std::string groupId,
                      std::shared_ptr<ChatService> service,
                      std::chrono::milliseconds retryInterval = std::chrono::seconds(1));
    ~ConversationModel() override;

    const std::string& groupId() const { return groupId_; }
    bool isLoaded() const { return conversation_.has_value(); }
    // Unavailable until Marmot gave the chat.
    ChatTitle title() const;
    bool isInvitation() const { return conversation_ && conversation_->isInvitation; }
    bool canInvite() const { return conversation_ && conversation_->canInvite; }
    const MessageRows& messages() const { return messages_; }
    MessageRows& messages() { return messages_; }
    const std::string& draft() const { return writing_->text(); }
    void setDraft(const std::string& draft);
    // Whether the account can write in the chat, draft or not, as joining its voice room and making
    // a guest room there do.
    bool canJoinRoom() const { return conversation_ && conversation_->canSend; }
    bool canSend() const;

    // Follows the chat until the model goes away.
    void observe();
    // Reads older messages until a screenful more are there, or none are left.
    void loadOlder();
    void send();
    // Whether the text of a message that did not go out can be sent as a new one.
    bool canSendAgain(const std::string& messageId) const;
    void sendAgain(const std::string& messageId);
    bool canDiscard(const std::string& messageId) const;
    // Takes a message that did not go out from the chat on this device.
    void discard(const std::string& messageId);
    // Closes the error that is shown, and shows the next one.
    void clearError() override;
    // Call whenever what a person sees of the chat may have changed. Only the newest message, when
    // it is text and its end was seen, moves the read marker, so reading old history marks nothing.
    // The first one reads older ones, once each time it comes into sight. Those wait until the
    // scrolling rests, since what moves the list reckons from where it was.
    void see(const ChatSight& sight);

private:
    void install(Conversation conversation);
    void showMessages();
    void setIsMoving(bool isMoving);
    void fillScreen();
    bool hasFailedToRead() const;
    const ChatMessage* find(const std::string& messageId) const;
    void showWriting();

    Account account_;
    std::string groupId_;
    std::shared_ptr<ChatService> service_;
    std::chrono::milliseconds retryInterval_;
    std::unique_ptr<Subscription> feed_;
    bool isObserving_ = false;
    std::optional<Conversation> conversation_;
    MessageRows messages_;
    bool isMoving_ = false;
    // The first message there was as the list began to move.
    std::string firstShown_;
    // The first message while it is in sight.
    std::string firstSeen_;
    bool isLoadingOlder_ = false;
    bool hasFailedToLoad_ = false;
    const std::shared_ptr<std::atomic<bool>> isLeft_ = std::make_shared<std::atomic<bool>>(false);
    std::shared_ptr<ChatWriting> writing_;
    std::shared_ptr<void> writingChanged_;
    std::string lastMarkedRead_;
};

}  // namespace kannu::win
