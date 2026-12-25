#include "kannu/win/sign_out_models.h"

namespace kannu::win {

namespace {

std::shared_ptr<const std::string> wipedAtTheEnd(std::string secret) {
    return {new std::string(std::move(secret)), [](std::string* text) {
                // Through volatile, so the compiler keeps the writes.
                auto* at = static_cast<volatile char*>(text->data());
                for (std::size_t i = 0; i < text->size(); ++i) at[i] = 0;
                delete text;
            }};
}

}  // namespace

SignOutModel::SignOutModel(Dispatcher& dispatcher, const Account& account,
                           std::shared_ptr<ChatService> service)
    : ViewModel(dispatcher), account_(account), service_(std::move(service)) {
    inBackground(
        [service = service_, account] { return service->onlyAdminChats(account); },
        [this](OnlyAdminChats chats) { install(std::move(chats)); },
        [this](const Error&) { install({.titles = {}, .isComplete = false}); });
}

void SignOutModel::install(OnlyAdminChats chats) {
    onlyAdminChats_ = std::move(chats);
    changed();
}

void SignOutModel::checkOtherKey(std::string secretKey) {
    if (isCheckingKey_) return;
    clearError();
    isCheckingKey_ = true;
    changed();
    const auto key = wipedAtTheEnd(std::move(secretKey));
    inBackground(
        [service = service_, account = account_, key] { service->checkOtherKey(*key, account); },
        [this, key] {
            otherKey_ = key;
            isCheckingKey_ = false;
            changed();
            otherKeyAccepted();
        },
        [this](const Error& error) {
            isCheckingKey_ = false;
            fail(error);
        });
}

void CopiedSecret::setAccountId(std::optional<std::string> accountId) {
    if (accountId == accountId_) return;
    accountId_ = std::move(accountId);
    changed();
}

SecretKeyModel::SecretKeyModel(Dispatcher& dispatcher, const Account& account,
                               std::shared_ptr<ChatService> service,
                               std::shared_ptr<CopiedSecret> copied)
    : ViewModel(dispatcher),
      account_(account),
      service_(std::move(service)),
      copied_(std::move(copied)),
      copiedChanged_(copied_->changed.connect([this] { changed(); })) {}

SecretKeyModel::~SecretKeyModel() { copied_->changed.disconnect(copiedChanged_); }

void SecretKeyModel::show() {
    clearError();
    isWanted_ = true;
    inBackground(
        [service = service_, account = account_] {
            return wipedAtTheEnd(service->secretKey(account));
        },
        [this](std::shared_ptr<const std::string> key) {
            if (!isWanted_ || secretKey_) return;
            secretKey_ = std::move(key);
            changed();
        },
        [this](const Error& error) { fail(error); });
}

void SecretKeyModel::hide() {
    isWanted_ = false;
    if (!std::exchange(secretKey_, nullptr)) return;
    changed();
}

}  // namespace kannu::win
