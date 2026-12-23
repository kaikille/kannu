#pragma once

#include <chrono>
#include <map>
#include <memory>
#include <optional>
#include <string>

#include "kannu/chat_service.h"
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
    std::map<std::string, ChatTitle> titles_;
};

// What of a chat a person can see, as the view finds it.
struct ChatSight {
    // The chat's last row when its end is on screen, and none while the person is further up.
    std::optional<std::string> lastRow;
    // Not while the window is minimised or the screen is off.
    bool isWindowShown = false;
};

class ConversationModel final : public ViewModel {
public:
    ConversationModel(Dispatcher& dispatcher, Account account, std::string groupId,
                      std::shared_ptr<ChatService> service,
                      std::chrono::milliseconds retryInterval = std::chrono::seconds(1));

    const std::string& groupId() const { return groupId_; }
    bool isLoaded() const { return conversation_.has_value(); }
    // Unavailable until Marmot gave the chat.
    ChatTitle title() const;
    bool isInvitation() const { return conversation_ && conversation_->isInvitation; }
    bool canInvite() const { return conversation_ && conversation_->canInvite; }
    const MessageRows& messages() const { return messages_; }
    MessageRows& messages() { return messages_; }
    const std::string& draft() const { return draft_; }
    void setDraft(const std::string& draft);
    // Whether the account can write in the chat, draft or not, as joining its voice room and making
    // a guest room there do.
    bool canJoinRoom() const { return conversation_ && conversation_->canSend; }
    bool canSend() const;

    // Follows the chat until the model goes away.
    void observe();
    void send();
    // Call whenever what a person sees of the chat may have changed. Only the newest message, when
    // it is text and its end was seen, moves the read marker, so reading old history marks nothing.
    void see(const ChatSight& sight);

private:
    void install(Conversation conversation);

    Account account_;
    std::string groupId_;
    std::shared_ptr<ChatService> service_;
    std::chrono::milliseconds retryInterval_;
    std::unique_ptr<Subscription> feed_;
    bool isObserving_ = false;
    std::optional<Conversation> conversation_;
    MessageRows messages_;
    std::string draft_;
    std::string lastMarkedRead_;
};

}  // namespace kannu::win
