#pragma once

#include <QMimeData>
#include <QPointer>
#include <QVariantList>

#include <memory>
#include <optional>
#include <string>
#include <utility>

#include "kannu/chat_service.h"
#include "kannu/models/view_model.h"

namespace kannu::models {

// What signing out could not do.
class SignOutNotice {
    Q_GADGET
    QML_VALUE_TYPE(signOutNotice)
    Q_PROPERTY(int groupsNotLeft MEMBER groupsNotLeft)
    Q_PROPERTY(int groupsOfOtherDevice MEMBER groupsOfOtherDevice)
    Q_PROPERTY(bool isKeyPackageLeft MEMBER isKeyPackageLeft)
    Q_PROPERTY(bool areDevicesNotReached MEMBER areDevicesNotReached)
    Q_PROPERTY(bool isRemoved MEMBER isRemoved)
    Q_PROPERTY(bool isInterrupted MEMBER isInterrupted)
    Q_PROPERTY(bool areGroupsUnsure MEMBER areGroupsUnsure)
    Q_PROPERTY(bool isSharingUntold MEMBER isSharingUntold)

public:
    SignOutNotice() = default;
    explicit SignOutNotice(const SignOutResult& result);

    int groupsNotLeft = 0;
    int groupsOfOtherDevice = 0;
    bool isKeyPackageLeft = false;
    bool areDevicesNotReached = false;
    bool isRemoved = true;
    bool isInterrupted = false;
    bool areGroupsUnsure = false;
    bool isSharingUntold = false;
};

// The question before signing out: which chats would stay without an admin, and for a person who
// signs out to use another key, whether that key can be used.
class SignOutModel final : public ViewModel {
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("The session makes it")
    // False until the chats are checked, and until then there is nothing to say yes to.
    Q_PROPERTY(bool isChecked READ isChecked NOTIFY checked)
    // Whether every chat could be checked.
    Q_PROPERTY(bool isComplete READ isComplete NOTIFY checked)
    // The titles of the chats the account is the only admin of: titleKind, titleName and
    // titleMemberCount.
    Q_PROPERTY(QVariantList onlyAdminOf READ onlyAdminOf NOTIFY checked)
    Q_PROPERTY(bool isCheckingKey READ isCheckingKey NOTIFY isCheckingKeyChanged)

public:
    SignOutModel(const Account& account, std::shared_ptr<ChatService> service,
                 QObject* parent = nullptr);

    bool isChecked() const { return isChecked_; }
    bool isComplete() const { return isComplete_; }
    QVariantList onlyAdminOf() const { return onlyAdminOf_; }
    bool isCheckingKey() const { return isCheckingKey_; }

    // otherKeyAccepted comes when it is a secret key and not the account's own, else an error.
    Q_INVOKABLE void checkOtherKey(const QString& secretKey);
    // The accepted key, once.
    std::shared_ptr<const std::string> takeOtherKey() { return std::exchange(otherKey_, nullptr); }

signals:
    void checked();
    void isCheckingKeyChanged();
    void otherKeyAccepted();

private:
    void install(const OnlyAdminChats& chats);
    void setCheckingKey(bool isChecking);

    Account account_;
    std::shared_ptr<ChatService> service_;
    bool isCheckingKey_ = false;
    std::shared_ptr<const std::string> otherKey_;
    bool isChecked_ = false;
    bool isComplete_ = false;
    QVariantList onlyAdminOf_;
};

// An account's secret on the clipboard, which may lose it once Kannu closes.
class CopiedSecret final : public QObject {
    Q_OBJECT

public:
    explicit CopiedSecret(QObject* parent = nullptr);

    // Marked for the clipboard's history as a secret.
    void copy(const QString& secret, const std::string& accountId);
    // Whose secret the clipboard holds, until something else is copied, in Kannu or in another
    // app.
    const std::optional<std::string>& accountId() const { return accountId_; }

signals:
    void accountIdChanged();

private:
    bool isHeld() const;
    void setAccountId(std::optional<std::string> accountId);

    QPointer<QMimeData> data_;
    std::optional<std::string> accountId_;
};

// The account's secret key, for as long as the person looks at it.
class SecretKeyModel final : public ViewModel {
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("The session makes it")
    // Empty while hidden.
    Q_PROPERTY(QString secretKey READ secretKey NOTIFY secretKeyChanged)
    // Whether the clipboard holds this account's key, also from an earlier time it was shown.
    Q_PROPERTY(bool isCopied READ isCopied NOTIFY isCopiedChanged)

public:
    // copied outlives the model.
    SecretKeyModel(const Account& account, std::shared_ptr<ChatService> service,
                   CopiedSecret* copied, QObject* parent = nullptr);
    ~SecretKeyModel() override;

    QString secretKey() const { return secretKey_; }
    bool isCopied() const { return copied_->accountId() == account_.id; }

    Q_INVOKABLE void show();
    Q_INVOKABLE void hide();
    Q_INVOKABLE void copy();

signals:
    void secretKeyChanged();
    void isCopiedChanged();

private:
    Account account_;
    std::shared_ptr<ChatService> service_;
    CopiedSecret* copied_;
    // Whether the person still wants the key when it has been read.
    bool isWanted_ = false;
    QString secretKey_;
};

}  // namespace kannu::models
