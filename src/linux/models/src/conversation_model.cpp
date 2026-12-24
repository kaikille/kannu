#include "kannu/models/conversation_model.h"

#include <QClipboard>
#include <QGuiApplication>
#include <QTimer>

#include <algorithm>

#include "background.h"

namespace kannu::models {

ConversationModel::ConversationModel(Account account, std::string groupId,
                                     std::shared_ptr<ChatService> service,
                                     std::chrono::milliseconds retryInterval, QObject* parent)
    : ViewModel(parent),
      account_(std::move(account)),
      groupId_(std::move(groupId)),
      service_(std::move(service)),
      retryInterval_(retryInterval),
      writing_(service_->writings().open(service_, account_, groupId_, chatRunner())),
      writingChanged_(writing_->listen([this] { showWriting(); })) {
    showWriting();
}

ConversationModel::~ConversationModel() {
    *isLeft_ = true;
    writingChanged_.reset();
    writing_->leave();
}

KannuEnums::TitleKind ConversationModel::titleKind() const {
    if (!conversation_) return KannuEnums::TitleKind::Unavailable;
    return static_cast<KannuEnums::TitleKind>(int(conversation_->title.kind));
}

QString ConversationModel::titleName() const {
    return conversation_ ? QString::fromStdString(conversation_->title.name) : QString();
}

int ConversationModel::titleMemberCount() const {
    return conversation_ ? conversation_->title.memberCount.value_or(-1) : -1;
}

void ConversationModel::setDraft(const QString& draft) {
    writing_->setText(draft.toStdString());
}

void ConversationModel::showWriting() {
    if (const auto text = QString::fromStdString(writing_->text()); text != draft_) {
        draft_ = text;
        emit draftChanged();
    }
    updateCanSend();
    showError();
}

void ConversationModel::updateCanSend() {
    if (canSend() == canSend_) return;
    canSend_ = canSend();
    emit canSendChanged();
}

// A dialog that is open takes no other error, so the next one waits until it has closed.
void ConversationModel::showError() {
    const Error* next = writing_->error();
    if (error() == KannuEnums::ErrorCode::None) {
        if (next) fail(*next);
        return;
    }
    if (next && errorCode(next->code()) == error() &&
        (next->code() != Error::Code::other || errorDetail() == next->what()))
        return;
    ViewModel::clearError();
    if (next) QTimer::singleShot(0, this, &ConversationModel::showError);
}

void ConversationModel::clearError() { writing_->closeError(); }

bool ConversationModel::canSend() const {
    return conversation_ && conversation_->canSend && !draft_.trimmed().isEmpty();
}

void ConversationModel::observe() {
    if (isObserving_) return;
    isObserving_ = true;
    writing_->load();
    QPointer<QObject> guard(this);
    auto onUpdate = [this, guard](Conversation update) {
        post(guard, [this, update = std::move(update)]() mutable { install(std::move(update)); });
    };
    auto onError = [this, guard](const Error& error) {
        post(guard, [this, error] { writing_->tell(error); });
    };
    inBackground(
        this,
        [service = service_, account = account_, id = groupId_, onUpdate, onError] {
            return service->conversation(id, account, onUpdate, onError);
        },
        [this](std::unique_ptr<Subscription> feed) { feed_ = std::move(feed); },
        [this](const Error& error) {
            isObserving_ = false;
            if (error.code() == Error::Code::notReady)
                QTimer::singleShot(retryInterval_, this, &ConversationModel::observe);
            else
                writing_->tell(error);
        });
}

void ConversationModel::install(Conversation conversation) {
    if (conversation.failure && !hasFailedToRead()) writing_->tell(*conversation.failure);
    conversation_ = std::move(conversation);
    showMessages();
    emit conversationChanged();
    updateCanSend();
    fillScreen();
}

void ConversationModel::showMessages() {
    const auto& messages = conversation_->messages;
    const auto first = std::ranges::find(messages, firstShown_, &ChatMessage::id);
    messages_.replace({first == messages.end() ? messages.begin() : first, messages.end()});
}

void ConversationModel::setIsMoving(bool isMoving) {
    if (isMoving == isMoving_) return;
    isMoving_ = isMoving;
    const auto& rows = messages_.rows();
    firstShown_ = isMoving && !rows.empty() ? rows.front().id : "";
    if (!isMoving && conversation_) showMessages();
    emit isMovingChanged();
}

// Whether the person has been told already that messages could not be read.
bool ConversationModel::hasFailedToRead() const {
    return hasFailedToLoad_ || (conversation_ && conversation_->failure);
}

// The events of a voice room are rows too, and can fill the whole window the chat opens with.
void ConversationModel::fillScreen() {
    if (conversation_->messages.size() < screenful) loadOlder();
}

void ConversationModel::loadOlder() {
    if (isLoadingOlder_ || !conversation_ || !conversation_->hasOlder) return;
    isLoadingOlder_ = true;
    inBackground(
        this,
        [service = service_, account = account_, group = groupId_, isLeft = isLeft_] {
            for (int found = 0; found < screenful && !*isLeft;) {
                const auto more = service->loadOlder(group, account);
                if (!more) return;
                found += *more;
            }
        },
        [this] { isLoadingOlder_ = hasFailedToLoad_ = false; },
        [this](const Error& error) {
            isLoadingOlder_ = false;
            if (!hasFailedToRead()) writing_->tell(error);
            hasFailedToLoad_ = true;
        });
}

void ConversationModel::send() {
    if (canSend()) writing_->send(draft_.trimmed().toStdString());
}

const ChatMessage* ConversationModel::find(const QString& messageId) const {
    const auto& rows = messages_.rows();
    const auto found = std::ranges::find(rows, messageId.toStdString(), &ChatMessage::id);
    return found == rows.end() ? nullptr : &*found;
}

bool ConversationModel::canSendAgain(const QString& messageId) const {
    const ChatMessage* message = find(messageId);
    return message && conversation_->canSend && writing_->canSendAgain(*message);
}

void ConversationModel::sendAgain(const QString& messageId) {
    if (canSendAgain(messageId)) writing_->sendAgain(*find(messageId));
}

bool ConversationModel::canDiscard(const QString& messageId) const {
    const ChatMessage* message = find(messageId);
    return message && writing_->canDiscard(*message);
}

void ConversationModel::discard(const QString& messageId) {
    if (const ChatMessage* message = find(messageId)) writing_->discard(*message);
}

void ConversationModel::copy(const QString& messageId) const {
    const ChatMessage* message = find(messageId);
    if (const auto* text = message ? std::get_if<std::string>(&message->content) : nullptr)
        QGuiApplication::clipboard()->setText(QString::fromStdString(*text));
}

void ConversationModel::endAppeared() {
    const auto& rows = messages_.rows();
    if (rows.empty()) return;
    const ChatMessage& newest = rows.back();
    if (newest.id == lastMarkedRead_ || !std::holds_alternative<std::string>(newest.content))
        return;
    lastMarkedRead_ = newest.id;
    inBackground(
        this,
        [service = service_, account = account_, group = groupId_, id = newest.id] {
            service->markRead(id, group, account);
        },
        [] {}, [](const Error&) {});
}

}  // namespace kannu::models
