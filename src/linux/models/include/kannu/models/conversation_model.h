#pragma once

#include <chrono>
#include <memory>
#include <optional>

#include "kannu/chat_service.h"
#include "kannu/models/rows.h"
#include "kannu/models/view_model.h"

namespace kannu::models {

class ConversationModel final : public ViewModel {
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("The session makes it")
    Q_PROPERTY(QString groupId READ groupId CONSTANT)
    Q_PROPERTY(bool isLoaded READ isLoaded NOTIFY conversationChanged)
    Q_PROPERTY(KannuEnums::TitleKind titleKind READ titleKind NOTIFY conversationChanged)
    Q_PROPERTY(QString titleName READ titleName NOTIFY conversationChanged)
    // -1 when Marmot gave none.
    Q_PROPERTY(int titleMemberCount READ titleMemberCount NOTIFY conversationChanged)
    Q_PROPERTY(bool isInvitation READ isInvitation NOTIFY conversationChanged)
    Q_PROPERTY(bool canInvite READ canInvite NOTIFY conversationChanged)
    Q_PROPERTY(kannu::models::RowList* messages READ messages CONSTANT)
    Q_PROPERTY(QString draft READ draft WRITE setDraft NOTIFY draftChanged)
    Q_PROPERTY(bool canSend READ canSend NOTIFY canSendChanged)
    // Whether the account may write to the group, which each room there begins with.
    Q_PROPERTY(bool canJoinRoom READ canJoinRoom NOTIFY conversationChanged)

public:
    ConversationModel(Account account, std::string groupId, std::shared_ptr<ChatService> service,
                      std::chrono::milliseconds retryInterval = std::chrono::seconds(1),
                      QObject* parent = nullptr);
    ~ConversationModel() override;

    QString groupId() const { return QString::fromStdString(groupId_); }
    bool isLoaded() const { return conversation_.has_value(); }
    KannuEnums::TitleKind titleKind() const;
    QString titleName() const;
    int titleMemberCount() const;
    bool isInvitation() const { return conversation_ && conversation_->isInvitation; }
    bool canInvite() const { return conversation_ && conversation_->canInvite; }
    RowList* messages() { return &messages_; }
    const MessageRows& messageRows() const { return messages_; }
    QString draft() const { return draft_; }
    void setDraft(const QString& draft);
    bool canSend() const;
    bool canJoinRoom() const { return conversation_ && conversation_->canSend; }

    // Follows the chat until the model goes away.
    Q_INVOKABLE void observe();
    Q_INVOKABLE void send();
    // Whether the text of a message that did not go out can be sent as a new one.
    Q_INVOKABLE bool canSendAgain(const QString& messageId) const;
    Q_INVOKABLE void sendAgain(const QString& messageId);
    Q_INVOKABLE bool canDiscard(const QString& messageId) const;
    // Takes a message that did not go out from the chat on this device.
    Q_INVOKABLE void discard(const QString& messageId);
    Q_INVOKABLE void copy(const QString& messageId) const;
    // Closes the error that is shown, and shows the next one.
    void clearError() override;
    // Call when the end of the chat was shown. Only the newest message moves the read marker, so
    // reading old history marks nothing.
    Q_INVOKABLE void endAppeared();

signals:
    void conversationChanged();
    void draftChanged();
    void canSendChanged();

private:
    void install(Conversation conversation);
    const ChatMessage* find(const QString& messageId) const;
    void showWriting();
    void showError();
    void updateCanSend();

    Account account_;
    std::string groupId_;
    std::shared_ptr<ChatService> service_;
    std::chrono::milliseconds retryInterval_;
    std::unique_ptr<Subscription> feed_;
    bool isObserving_ = false;
    std::optional<Conversation> conversation_;
    MessageRows messages_;
    std::shared_ptr<ChatWriting> writing_;
    std::shared_ptr<void> writingChanged_;
    // As it was last shown.
    QString draft_;
    bool canSend_ = false;
    std::string lastMarkedRead_;
};

}  // namespace kannu::models
