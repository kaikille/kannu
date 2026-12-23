#pragma once

#include <memory>
#include <optional>
#include <string>
#include <string_view>

#include "kannu/chat_service.h"
#include "kannu/win/view_model.h"

namespace kannu::win {

// The question before signing out: which chats would stay without an admin.
class SignOutModel final : public ViewModel {
public:
    SignOutModel(Dispatcher& dispatcher, const Account& account,
                 std::shared_ptr<ChatService> service);

    // Empty until the chats are checked, and until then there is nothing to say yes to.
    const std::optional<OnlyAdminChats>& onlyAdminChats() const { return onlyAdminChats_; }

private:
    void install(OnlyAdminChats chats);

    std::optional<OnlyAdminChats> onlyAdminChats_;
};

// Whose secret key the clipboard holds, for as long as it is one that Kannu copied. The app
// copies and hears of every change of the clipboard, and tells it here.
class CopiedSecret {
public:
    // Empty once something else is copied, in Kannu or in another program.
    const std::optional<std::string>& accountId() const { return accountId_; }
    void setAccountId(std::optional<std::string> accountId);

    Signal<> changed;

private:
    std::optional<std::string> accountId_;
};

// The account's secret key, for as long as the person looks at it.
class SecretKeyModel final : public ViewModel {
public:
    SecretKeyModel(Dispatcher& dispatcher, const Account& account,
                   std::shared_ptr<ChatService> service, std::shared_ptr<CopiedSecret> copied);
    ~SecretKeyModel() override;

    // Empty while hidden.
    std::string_view secretKey() const { return secretKey_ ? *secretKey_ : std::string_view(); }

    // Whether the clipboard holds this account's key, also from an earlier time it was shown.
    bool isCopied() const { return copied_->accountId() == account_.id; }

    void show();
    void hide();
    // Call once the key is on the clipboard.
    void wasCopied() { copied_->setAccountId(account_.id); }

private:
    const Account account_;
    const std::shared_ptr<ChatService> service_;
    const std::shared_ptr<CopiedSecret> copied_;
    Signal<>::Connection copiedChanged_;
    // Whether the person still wants the key when it has been read.
    bool isWanted_ = false;
    // Wiped as it goes. The copy that WinUI keeps for the text on screen is not.
    std::shared_ptr<const std::string> secretKey_;
};

}  // namespace kannu::win
