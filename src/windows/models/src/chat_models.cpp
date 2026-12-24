#include "kannu/win/chat_models.h"

#include <algorithm>

namespace kannu::win {

ChatListModel::ChatListModel(Dispatcher& dispatcher, Account account,
                             std::shared_ptr<ChatService> service,
                             std::chrono::milliseconds retryInterval)
    : ViewModel(dispatcher),
      account_(std::move(account)),
      service_(std::move(service)),
      retryInterval_(retryInterval) {}

void ChatListModel::observe() {
    if (isObserving_) return;
    isObserving_ = true;
    auto onUpdate = [this, post = poster()](std::vector<Chat> rows) {
        post([this, rows = std::move(rows)] { install(rows); });
    };
    auto onError = [this, post = poster()](const Error& error) {
        post([this, error] { fail(error); });
    };
    inBackground(
        [service = service_, account = account_, onUpdate, onError] {
            return service->chats(account, onUpdate, onError);
        },
        [this](std::unique_ptr<Subscription> feed) { feed_ = std::move(feed); },
        [this](const Error& error) {
            isObserving_ = false;
            // Marmot is still preparing the list after a first start.
            if (error.code() == Error::Code::notReady)
                after(retryInterval_, [this] { observe(); });
            else
                fail(error);
        });
}

void ChatListModel::install(const std::vector<Chat>& rows) {
    std::vector<Chat> chats;
    std::vector<Chat> invitations;
    std::map<std::string, ChatTitle> titles;
    for (const auto& chat : rows) {
        (chat.isInvitation ? invitations : chats).push_back(chat);
        titles.emplace(chat.id, chat.title);
    }
    titles_ = std::move(titles);
    invitations_.replace(std::move(invitations));
    chats_.replace(std::move(chats));
    isLoaded_ = true;
    changed();
}

void ChatListModel::accept(const std::string& groupId) {
    answer(groupId, true);
}

void ChatListModel::decline(const std::string& groupId) {
    answer(groupId, false);
}

void ChatListModel::answer(const std::string& groupId, bool accept) {
    if (!answering_.empty() || groupId.empty()) return;
    answering_ = groupId;
    changed();
    auto done = [this] {
        answering_.clear();
        changed();
    };
    inBackground(
        [service = service_, account = account_, groupId, accept] {
            if (accept)
                service->acceptInvitation(groupId, account);
            else
                service->declineInvitation(groupId, account);
        },
        done,
        [this, done](const Error& error) {
            done();
            fail(error);
        });
}

ConversationModel::ConversationModel(Dispatcher& dispatcher, Account account, std::string groupId,
                                     std::shared_ptr<ChatService> service,
                                     std::chrono::milliseconds retryInterval)
    : ViewModel(dispatcher),
      account_(std::move(account)),
      groupId_(std::move(groupId)),
      service_(std::move(service)),
      retryInterval_(retryInterval),
      writing_(service_->writings().open(service_, account_, groupId_, chatRunner(dispatcher))),
      writingChanged_(writing_->listen([this] { showWriting(); })) {
    showWriting();
}

ConversationModel::~ConversationModel() {
    writingChanged_.reset();
    writing_->leave();
}

ChatTitle ConversationModel::title() const {
    return conversation_ ? conversation_->title : ChatTitle{};
}

void ConversationModel::setDraft(const std::string& draft) {
    writing_->setText(draft);
}

void ConversationModel::showWriting() {
    const Error* next = writing_->error();
    if (!next)
        ViewModel::clearError();
    else if (error() != next->code() ||
             (next->code() == Error::Code::other && errorDetail() != next->what()))
        fail(*next);
    changed();
}

void ConversationModel::clearError() { writing_->closeError(); }

bool ConversationModel::canSend() const {
    return conversation_ && conversation_->canSend && !trimmed(draft()).empty();
}

void ConversationModel::observe() {
    if (isObserving_) return;
    isObserving_ = true;
    writing_->load();
    auto onUpdate = [this, post = poster()](Conversation update) {
        post([this, update = std::move(update)]() mutable { install(std::move(update)); });
    };
    auto onError = [this, post = poster()](const Error& error) {
        post([this, error] { writing_->tell(error); });
    };
    inBackground(
        [service = service_, account = account_, id = groupId_, onUpdate, onError] {
            return service->conversation(id, account, onUpdate, onError);
        },
        [this](std::unique_ptr<Subscription> feed) { feed_ = std::move(feed); },
        [this](const Error& error) {
            isObserving_ = false;
            if (error.code() == Error::Code::notReady)
                after(retryInterval_, [this] { observe(); });
            else
                writing_->tell(error);
        });
}

void ConversationModel::install(Conversation conversation) {
    messages_.replace(conversation.messages);
    conversation_ = std::move(conversation);
    changed();
}

void ConversationModel::send() {
    if (canSend()) writing_->send(trimmed(draft()));
}

const ChatMessage* ConversationModel::find(const std::string& messageId) const {
    const auto& rows = messages_.rows();
    const auto found = std::ranges::find(rows, messageId, &ChatMessage::id);
    return found == rows.end() ? nullptr : &*found;
}

bool ConversationModel::canSendAgain(const std::string& messageId) const {
    const ChatMessage* message = find(messageId);
    return message && canJoinRoom() && writing_->canSendAgain(*message);
}

void ConversationModel::sendAgain(const std::string& messageId) {
    if (canSendAgain(messageId)) writing_->sendAgain(*find(messageId));
}

bool ConversationModel::canDiscard(const std::string& messageId) const {
    const ChatMessage* message = find(messageId);
    return message && writing_->canDiscard(*message);
}

void ConversationModel::discard(const std::string& messageId) {
    if (const ChatMessage* message = find(messageId)) writing_->discard(*message);
}

void ConversationModel::see(const ChatSight& sight) {
    const auto& rows = messages_.rows();
    if (rows.empty() || !sight.isWindowShown) return;
    const ChatMessage& newest = rows.back();
    if (sight.lastRow != newest.id || newest.id == lastMarkedRead_ ||
        !std::holds_alternative<std::string>(newest.content))
        return;
    lastMarkedRead_ = newest.id;
    inBackground(
        [service = service_, account = account_, group = groupId_, id = newest.id] {
            service->markRead(id, group, account);
        },
        [] {}, [](const Error&) {});
}

}  // namespace kannu::win
