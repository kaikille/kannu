#include "kannu/models/sign_out_models.h"

#include <QClipboard>
#include <QGuiApplication>

#include <string>
#include <utility>

#include "background.h"

namespace kannu::models {

SignOutNotice::SignOutNotice(const SignOutResult& result)
    : groupsNotLeft(result.groupsNotLeft),
      groupsOfOtherDevice(result.groupsOfOtherDevice),
      isKeyPackageLeft(result.isKeyPackageLeft),
      areDevicesNotReached(result.areDevicesNotReached),
      isRemoved(result.isRemoved),
      isInterrupted(result.isInterrupted),
      areGroupsUnsure(result.areGroupsUnsure),
      isSharingUntold(result.isSharingUntold) {}

namespace {

void wipe(const void* data, qsizetype size) {
    // Through volatile, so the compiler keeps the writes.
    auto* at = static_cast<volatile char*>(const_cast<void*>(data));
    while (size-- > 0) *at++ = 0;
}

std::shared_ptr<const std::string> wipedAtTheEnd(std::string text) {
    return {new std::string(std::move(text)), [](const std::string* held) {
                wipe(held->data(), qsizetype(held->size()));
                delete held;
            }};
}

}  // namespace

SignOutModel::SignOutModel(const Account& account, std::shared_ptr<ChatService> service,
                           QObject* parent)
    : ViewModel(parent), account_(account), service_(std::move(service)) {
    inBackground(
        this, [service = service_, account] { return service->onlyAdminChats(account); },
        [this](OnlyAdminChats chats) { install(chats); },
        [this](const Error&) { install({.titles = {}, .isComplete = false}); });
}

void SignOutModel::install(const OnlyAdminChats& chats) {
    for (const auto& title : chats.titles)
        onlyAdminOf_.append(
            QVariantMap{{"titleKind", QVariant::fromValue(KannuEnums::TitleKind(title.kind))},
                        {"titleName", QString::fromStdString(title.name)},
                        {"titleMemberCount", title.memberCount.value_or(-1)}});
    isComplete_ = chats.isComplete;
    isChecked_ = true;
    emit checked();
}

void SignOutModel::checkOtherKey(const QString& secretKey) {
    if (isCheckingKey_) return;
    clearError();
    setCheckingKey(true);
    const auto key = wipedAtTheEnd(secretKey.toStdString());
    inBackground(
        this,
        [service = service_, account = account_, key] { service->checkOtherKey(*key, account); },
        [this, key] {
            otherKey_ = key;
            setCheckingKey(false);
            emit otherKeyAccepted();
        },
        [this](const Error& error) {
            setCheckingKey(false);
            fail(error);
        });
}

void SignOutModel::setCheckingKey(bool isChecking) {
    isCheckingKey_ = isChecking;
    emit isCheckingKeyChanged();
}

namespace {

// Wiped wherever it ends, also where nobody is left to take it.
class ReadSecret {
public:
    explicit ReadSecret(std::string text) : text_(std::move(text)) {}
    ReadSecret(ReadSecret&& other) noexcept : text_(std::exchange(other.text_, {})) {}
    ReadSecret& operator=(ReadSecret&&) = delete;
    ~ReadSecret() { wipe(text_.data(), qsizetype(text_.size())); }

    const std::string& text() const { return text_; }

private:
    std::string text_;
};

}  // namespace

CopiedSecret::CopiedSecret(QObject* parent) : QObject(parent) {
    connect(QGuiApplication::clipboard(), &QClipboard::dataChanged, this, [this] {
        if (!isHeld()) setAccountId({});
    });
}

void CopiedSecret::copy(const QString& secret, const std::string& accountId) {
    data_ = new QMimeData;
    // With memory of its own, since the model wipes the text it shows.
    data_->setText(QString(secret.constData(), secret.size()));
    // Klipper, KDE's clipboard history, keeps no text with this mark.
    data_->setData("x-kde-passwordManagerHint", "secret");
    QGuiApplication::clipboard()->setMimeData(data_);
    setAccountId(isHeld() ? std::optional(accountId) : std::nullopt);
}

// The clipboard returns this very object for as long as Kannu holds it.
bool CopiedSecret::isHeld() const {
    return data_ && QGuiApplication::clipboard()->mimeData() == data_;
}

void CopiedSecret::setAccountId(std::optional<std::string> accountId) {
    if (accountId == accountId_) return;
    accountId_ = std::move(accountId);
    emit accountIdChanged();
}

SecretKeyModel::SecretKeyModel(const Account& account, std::shared_ptr<ChatService> service,
                               CopiedSecret* copied, QObject* parent)
    : ViewModel(parent), account_(account), service_(std::move(service)), copied_(copied) {
    connect(copied_, &CopiedSecret::accountIdChanged, this, &SecretKeyModel::isCopiedChanged);
}

SecretKeyModel::~SecretKeyModel() {
    hide();
}

void SecretKeyModel::show() {
    isWanted_ = true;
    inBackground(
        this,
        [service = service_, account = account_] {
            return ReadSecret(service->secretKey(account));
        },
        [this](ReadSecret key) {
            if (!isWanted_ || !secretKey_.isEmpty()) return;
            secretKey_ = QString::fromStdString(key.text());
            emit secretKeyChanged();
        },
        [this](const Error& error) { fail(error); });
}

void SecretKeyModel::hide() {
    isWanted_ = false;
    if (secretKey_.isEmpty()) return;
    const QString shown = std::exchange(secretKey_, {});
    emit secretKeyChanged();
    // The views share this text's memory, so it is wiped in place.
    wipe(shown.constData(), shown.size() * qsizetype(sizeof(QChar)));
}

void SecretKeyModel::copy() {
    if (!secretKey_.isEmpty()) copied_->copy(secretKey_, account_.id);
}

}  // namespace kannu::models
