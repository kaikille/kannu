#include "pch.h"

#include "texts.h"
#include "ui.h"
#include "views.h"

namespace kannu::app {

namespace {

using winrt::box_value;
using kannu::win::GuestRoomsModel;
using kannu::win::InviteModel;
using kannu::win::NewGroupModel;
using kannu::win::SecretKeyModel;
using kannu::win::SessionModel;
using kannu::win::SignOutModel;

// WinUI shows one ContentDialog per window at a time and throws on a second.
bool dialogShown = false;

// With the style alone a dialog stays light in a contrast theme turned on while Kannu runs.
constexpr auto dialogMarkup = LR"(
<ContentDialog xmlns="http://schemas.microsoft.com/winfx/2006/xaml/presentation"
               Style="{StaticResource DefaultContentDialogStyle}"
               Foreground="{ThemeResource ContentDialogForeground}"
               Background="{ThemeResource ContentDialogBackground}"
               BorderBrush="{ThemeResource ContentDialogBorderBrush}" />)";

controls::ContentDialog makeDialog(const xaml::XamlRoot& root, const wchar_t* title,
                                   const xaml::UIElement& content) {
    const auto dialog =
        xaml::Markup::XamlReader::Load(dialogMarkup).as<controls::ContentDialog>();
    dialog.XamlRoot(root);
    dialog.Title(box_value(title));
    controls::ScrollViewer scroll;
    scroll.Content(content);
    dialog.Content(scroll);
    return dialog;
}

bool show(const controls::ContentDialog& dialog) {
    dialog.Closed([](auto&&, auto&&) { dialogShown = false; });
    try {
        dialog.ShowAsync();
    } catch (const winrt::hresult_error&) {
        return false;
    }
    dialogShown = true;
    return true;
}

// Opens another dialog once this one has closed. Inside Closed itself WinUI refuses it.
void showNext(const xaml::XamlRoot& root, std::function<void()> next) {
    if (next) root.Content().DispatcherQueue().TryEnqueue([next = std::move(next)] { next(); });
}

controls::ProgressRing working() {
    auto shown = ring(24);
    shown.HorizontalAlignment(xaml::HorizontalAlignment::Left);
    return shown;
}

// As NewGroupView.qml on Linux.
struct NewGroupDialog : std::enable_shared_from_this<NewGroupDialog> {
    std::shared_ptr<NewGroupModel> model;
    std::function<void(const std::string&)> opened;
    winrt::weak_ref<controls::ContentDialog> dialog;
    controls::StackPanel content;
    controls::TextBox name;
    TypedText typed{name};
    std::shared_ptr<MemberSection> members;
    controls::StackPanel notAdded;
    controls::InfoBar error{nullptr};
    controls::ProgressRing ring{nullptr};
    Connection changed;
    bool hiding = false;

    void build() {
        content.Spacing(12);
        content.MinWidth(400);
        error = errorBar(std::weak_ptr<kannu::win::ViewModel>(model));
        content.Children().Append(error);
        content.Children().Append(heading(L"Name"));
        name.PlaceholderText(L"Group name");
        name.TextChanged(weakly(*this, [](NewGroupDialog& self) {
            self.model->setName(self.typed.take());
        }));
        content.Children().Append(name);
        members = MemberSection::make(model, model->entry());
        content.Children().Append(members->element());
        content.Children().Append(notAdded);
        ring = working();
        content.Children().Append(ring);
        changed = Connection(model, model->changed,
                             weakly(*this, [](NewGroupDialog& self) { self.render(); }));
    }

    void render() {
        const auto shown = dialog.get();
        if (!shown) return;
        showError(error, *model);
        const bool created = !model->createdGroupId().empty();
        const bool editable = !model->isCreating() && !created;
        typed.show(model->name());
        name.IsEnabled(editable);
        members->setEnabled(editable);
        showNotAdded(notAdded, model->notAdded());
        ring.Visibility(visible(model->isCreating()));
        shown.PrimaryButtonText(created ? L"Done" : L"Create");
        shown.CloseButtonText(created ? L"" : L"Cancel");
        shown.IsPrimaryButtonEnabled(created || model->canCreate());
        if (model->isDone() && !hiding) {
            hiding = true;
            shown.Hide();
        }
    }
};

// As InviteView.qml on Linux.
struct InviteDialog : std::enable_shared_from_this<InviteDialog> {
    std::shared_ptr<InviteModel> model;
    winrt::weak_ref<controls::ContentDialog> dialog;
    controls::StackPanel content;
    std::shared_ptr<MemberSection> members;
    controls::StackPanel notAdded;
    controls::InfoBar error{nullptr};
    controls::ProgressRing ring{nullptr};
    Connection changed;
    bool hiding = false;

    void build() {
        content.Spacing(12);
        content.MinWidth(400);
        error = errorBar(std::weak_ptr<kannu::win::ViewModel>(model));
        content.Children().Append(error);
        members = MemberSection::make(model, model->entry());
        content.Children().Append(members->element());
        content.Children().Append(notAdded);
        ring = working();
        content.Children().Append(ring);
        changed = Connection(model, model->changed,
                             weakly(*this, [](InviteDialog& self) { self.render(); }));
    }

    void render() {
        const auto shown = dialog.get();
        if (!shown) return;
        showError(error, *model);
        members->setEnabled(!model->isInviting());
        showNotAdded(notAdded, model->notAdded());
        ring.Visibility(visible(model->isInviting()));
        shown.IsPrimaryButtonEnabled(model->canInvite());
        if (model->isDone() && !hiding) {
            hiding = true;
            shown.Hide();
        }
    }
};

// Whether the account goes from this device to make room for another key.
enum class SigningOut { forGood, forAnotherKey };

// The one place that shows the account's secret key.
struct ProfileDialog : std::enable_shared_from_this<ProfileDialog> {
    std::shared_ptr<SessionModel> session;
    std::shared_ptr<SecretKeyModel> secret;
    xaml::XamlRoot root{nullptr};
    winrt::weak_ref<controls::ContentDialog> dialog;
    controls::StackPanel content;
    controls::TextBlock setup{nullptr};
    controls::InfoBar error{nullptr};
    controls::Button showSecret{nullptr};
    controls::TextBlock secretKey{nullptr};
    controls::TextBlock secretCopied{nullptr};
    controls::StackPanel secretButtons;
    controls::TextBlock secretNotCopied{nullptr};
    Connection changed;
    Connection secretChanged;
    bool hasSecretText = false;
    std::optional<SigningOut> signingOut;

    void build() {
        content.Spacing(8);
        content.MinWidth(400);
        const auto& account = session->account();
        const auto npub = winrt::to_hstring(account ? account->npub : std::string());
        content.Children().Append(heading(L"Name"));
        auto shownName = label(winrt::to_hstring(account ? account->displayName : std::string()));
        shownName.TextTrimming(xaml::TextTrimming::CharacterEllipsis);
        shownName.Margin(xaml::ThicknessHelper::FromLengths(0, 0, 0, 8));
        content.Children().Append(shownName);
        content.Children().Append(heading(L"Public key"));
        auto key = label(npub);
        key.FontFamily(xaml::Media::FontFamily(L"Cascadia Mono, Consolas"));
        key.TextWrapping(xaml::TextWrapping::Wrap);
        key.IsTextSelectionEnabled(true);
        content.Children().Append(key);
        const auto notCopied = warning(L"");
        notCopied.Visibility(visible(false));
        auto copy = button(L"Copy");
        xaml::Automation::AutomationProperties::SetName(copy, L"Copy public key");
        copy.Click([npub, notCopied](auto&&, auto&&) {
            kannu::app::copy(npub.c_str(), CopiedText::shared, notCopied);
        });
        content.Children().Append(copy);
        content.Children().Append(notCopied);
        content.Children().Append(
            note(L"Give this key to the people who should be able to invite you. It is safe to share."));
        setup = note(L"");
        setup.Margin(xaml::ThicknessHelper::FromLengths(0, 8, 0, 0));
        content.Children().Append(setup);
        buildSecretKey();

        const auto leading = [this](const wchar_t* text, SigningOut to) {
            auto leads = button(text);
            leads.Click(weakly(*this, [to](ProfileDialog& self) {
                self.signingOut = to;
                if (const auto shown = self.dialog.get()) shown.Hide();
            }));
            content.Children().Append(leads);
            return leads;
        };
        leading(L"Use another key", SigningOut::forAnotherKey)
            .Margin(xaml::ThicknessHelper::FromLengths(0, 16, 0, 0));
        leading(L"Sign out", SigningOut::forGood);
        changed = Connection(session, session->changed,
                             weakly(*this, [](ProfileDialog& self) { self.render(); }));
        secretChanged = Connection(secret, secret->changed, weakly(*this, [](ProfileDialog& self) {
                                       self.renderSecretKey();
                                   }));
        render();
        renderSecretKey();
    }

    void buildSecretKey() {
        auto title = heading(L"Secret key");
        title.Margin(xaml::ThicknessHelper::FromLengths(0, 16, 0, 0));
        content.Children().Append(title);
        content.Children().Append(
            note(L"Whoever has this key can read your chats and write in your name. Kannu keeps the "
                 L"only copy unless you save one, such as in a password manager."));
        error = errorBar(std::weak_ptr<kannu::win::ViewModel>(secret));
        content.Children().Append(error);
        showSecret = button(L"Show secret key");
        showSecret.Click(weakly(*this, [](ProfileDialog& self) { self.secret->show(); }));
        content.Children().Append(showSecret);
        // Not selectable, since a copy made that way would go into the clipboard's history.
        secretKey = label(L"");
        secretKey.FontFamily(xaml::Media::FontFamily(L"Cascadia Mono, Consolas"));
        secretKey.TextWrapping(xaml::TextWrapping::Wrap);
        content.Children().Append(secretKey);
        // Above the buttons, so that it is in sight with the one that was pressed.
        secretCopied = label(L"Copied. Paste it somewhere safe before you close Kannu, then copy "
                             L"something else.");
        secretCopied.TextWrapping(xaml::TextWrapping::Wrap);
        content.Children().Append(secretCopied);
        secretButtons.Orientation(controls::Orientation::Horizontal);
        secretButtons.Spacing(8);
        secretNotCopied = warning(L"");
        secretNotCopied.Visibility(visible(false));
        auto copy = button(L"Copy");
        xaml::Automation::AutomationProperties::SetName(copy, L"Copy secret key");
        copy.Click(weakly(*this, [](ProfileDialog& self) {
            const WideSecret key(self.secret->secretKey());
            if (!kannu::app::copy(key.c_str(), CopiedText::secretKey, self.secretNotCopied)) return;
            self.secret->wasCopied();
            announce(self.secretCopied);
        }));
        secretButtons.Children().Append(copy);
        auto hide = button(L"Hide");
        xaml::Automation::AutomationProperties::SetName(hide, L"Hide secret key");
        hide.Click(weakly(*this, [](ProfileDialog& self) {
            self.secret->hide();
            self.showSecret.Focus(xaml::FocusState::Programmatic);
        }));
        secretButtons.Children().Append(hide);
        content.Children().Append(secretButtons);
        content.Children().Append(secretNotCopied);
    }

    void render() {
        const auto& pending = session->pendingSetup();
        setup.Visibility(visible(pending.has_value()));
        if (pending) setup.Text(texts::setup(*pending));
    }

    void renderSecretKey() {
        showError(error, *secret);
        const bool isShown = !secret->secretKey().empty();
        if (isShown) hideFromCapture(root, true);
        if (isShown != hasSecretText) {
            hasSecretText = isShown;
            secretKey.Text(WideSecret(secret->secretKey()).c_str());
        }
        secretKey.Visibility(visible(isShown));
        secretCopied.Visibility(visible(secret->isCopied()));
        secretButtons.Visibility(visible(isShown));
        if (!isShown) secretNotCopied.Visibility(visible(false));
        showSecret.Visibility(visible(!isShown));
        if (!isShown) hideFromCapture(root, false);
    }
};

// Goes away when leaving would no longer end the room, as when another host joins meanwhile.
struct EndRoomDialog : std::enable_shared_from_this<EndRoomDialog> {
    std::shared_ptr<GuestRoomsModel> guests;
    winrt::weak_ref<controls::ContentDialog> dialog;
    Connection changed;

    void build() {
        changed = Connection(guests, guests->changed, weakly(*this, [](EndRoomDialog& self) {
                                 const auto shown = self.dialog.get();
                                 if (shown && !self.guests->leavingEndsRoom()) shown.Hide();
                             }));
    }
};

struct SignOutDialog : std::enable_shared_from_this<SignOutDialog> {
    std::shared_ptr<SignOutModel> model;
    bool isForOtherKey = false;
    winrt::weak_ref<controls::ContentDialog> dialog;
    controls::StackPanel content;
    controls::PasswordBox otherKey;
    controls::InfoBar error{nullptr};
    controls::StackPanel checked;
    Connection changed;
    Connection keyAccepted;
    std::optional<bool> saysChats;
    bool isAskingForKey = false;
    // A key can be accepted after the person has cancelled.
    bool isClosing = false;
    std::shared_ptr<const std::string> acceptedKey;

    void build() {
        content.Spacing(12);
        content.MinWidth(400);
        content.Children().Append(wrapped(
            isForOtherKey
                ? L"Kannu has one key at a time. This device leaves your chats and loses your "
                  L"messages and the key it has now, which may be the only copy. Then it signs in "
                  L"with the other key. To come back to these chats you need a saved copy of the "
                  L"key it has now and a new invitation to each chat. The others may still see you "
                  L"in a chat afterwards."
                : L"This device leaves your chats and loses your messages and your secret key, "
                  L"which may be the only copy. Then Kannu makes a new key. To come back you need "
                  L"a saved copy of the key it has now and a new invitation to each chat. The "
                  L"others may still see you in a chat afterwards."));
        if (isForOtherKey) {
            otherKey.PlaceholderText(L"The other secret key (nsec1...)");
            otherKey.PasswordChanged(weakly(*this, [](SignOutDialog& self) {
                self.model->clearError();
                self.render();
            }));
            content.Children().Append(otherKey);
        }
        error = errorBar(std::weak_ptr<kannu::win::ViewModel>(model));
        content.Children().Append(error);
        auto key = button(L"Show secret key");
        key.Click(weakly(*this, [](SignOutDialog& self) {
            self.isAskingForKey = true;
            if (const auto shown = self.dialog.get()) shown.Hide();
        }));
        content.Children().Append(key);
        checked.Spacing(8);
        content.Children().Append(checked);
        content.Children().Append(
            wrapped(L"This can take a few minutes. Keep Kannu open until it is done."));
        changed = Connection(model, model->changed,
                             weakly(*this, [](SignOutDialog& self) { self.render(); }));
        keyAccepted = Connection(model, model->otherKeyAccepted,
                                 weakly(*this, [](SignOutDialog& self) {
                                     const auto shown = self.dialog.get();
                                     if (self.isClosing || !shown) return;
                                     self.acceptedKey = self.model->takeOtherKey();
                                     shown.Hide();
                                 }));
    }

    static controls::TextBlock wrapped(const winrt::hstring& text) {
        auto block = label(text);
        block.TextWrapping(xaml::TextWrapping::Wrap);
        return block;
    }

    void render() {
        const auto shown = dialog.get();
        if (!shown) return;
        showError(error, *model);
        const auto& chats = model->onlyAdminChats();
        shown.IsPrimaryButtonEnabled(
            chats.has_value() &&
            (!isForOtherKey || (!otherKey.Password().empty() && !model->isCheckingKey())));
        // Typing a key renders again, and what was said is not said twice.
        if (saysChats == chats.has_value()) return;
        saysChats = chats.has_value();
        checked.Children().Clear();
        if (!chats) {
            const auto ring = working();
            xaml::Automation::AutomationProperties::SetName(ring, L"Checking your chats");
            return checked.Children().Append(ring);
        }
        std::wstring said;
        const auto say = [&](const winrt::hstring& text, bool isTitle) {
            auto block = isTitle ? heading(text) : wrapped(text);
            block.TextWrapping(xaml::TextWrapping::Wrap);
            checked.Children().Append(block);
            said += (said.empty() ? L"" : L" ") + text;
        };
        if (!chats->titles.empty())
            say(L"You are the only admin of these chats, so this device cannot leave them. Their "
                L"members still see you there, and nobody can invite or remove people in them any "
                L"more, unless another device of yours is there too:", false);
        for (const auto& title : chats->titles) say(texts::title(title), true);
        if (!chats->isComplete)
            say(L"Kannu could not check in every chat whether you are its only admin. Such a chat "
                L"would stay without an admin anyone can act as.", false);
        if (!said.empty())
            announce(checked.Children().GetAt(0).as<controls::TextBlock>(), winrt::hstring(said));
    }
};

bool showSignOut(const xaml::XamlRoot& root, std::shared_ptr<SessionModel> session,
                 SigningOut signingOut) {
    auto model = session->signOutQuestion();
    if (dialogShown || !model) return false;
    auto state = std::make_shared<SignOutDialog>();
    state->model = std::move(model);
    state->isForOtherKey = signingOut == SigningOut::forAnotherKey;
    state->build();
    auto dialog = makeDialog(
        root, state->isForOtherKey ? L"Use another key" : L"Sign out of this device?",
        state->content);
    dialog.PrimaryButtonText(state->isForOtherKey ? L"Use this key" : L"Sign out");
    dialog.CloseButtonText(L"Cancel");
    dialog.DefaultButton(state->isForOtherKey ? controls::ContentDialogButton::Primary
                                              : controls::ContentDialogButton::Close);
    state->dialog = winrt::make_weak(dialog);
    dialog.PrimaryButtonClick(
        [state](auto&&, controls::ContentDialogButtonClickEventArgs const& args) {
            if (!state->isForOtherKey) return;
            args.Cancel(true);
            state->model->checkOtherKey(winrt::to_string(state->otherKey.Password()));
        });
    dialog.Closing([state](auto&&, auto&&) { state->isClosing = true; });
    dialog.Closed([state, root, session](auto&&, const auto& args) {
        state->otherKey.Password(L"");
        if (state->isAskingForKey)
            showNext(root, [root, session] { showProfile(root, session, true); });
        else if (state->acceptedKey)
            showNext(root, [session, key = state->acceptedKey] { session->useOtherKey(key); });
        else if (args.Result() == controls::ContentDialogResult::Primary)
            showNext(root, [session] { session->signOut(); });
    });
    state->render();
    return show(dialog);
}

}  // namespace

bool showNewGroup(const xaml::XamlRoot& root, std::shared_ptr<NewGroupModel> model,
                  std::function<void(const std::string& groupId)> opened) {
    if (dialogShown || !model) return false;
    auto state = std::make_shared<NewGroupDialog>();
    state->model = std::move(model);
    state->opened = std::move(opened);
    state->build();
    auto dialog = makeDialog(root, L"New group", state->content);
    dialog.DefaultButton(controls::ContentDialogButton::Primary);
    state->dialog = winrt::make_weak(dialog);
    dialog.PrimaryButtonClick([state](auto&&, controls::ContentDialogButtonClickEventArgs const& args) {
        if (!state->model->createdGroupId().empty()) return;
        args.Cancel(true);
        state->model->setName(state->typed.take());
        state->model->create();
    });
    dialog.Closing([state](auto&&, controls::ContentDialogClosingEventArgs const& args) {
        if (state->model->isCreating()) args.Cancel(true);
    });
    dialog.Closed([state](auto&&, auto&&) {
        if (!state->model->createdGroupId().empty()) state->opened(state->model->createdGroupId());
    });
    state->render();
    return show(dialog);
}

bool showInvite(const xaml::XamlRoot& root, std::shared_ptr<InviteModel> model) {
    if (dialogShown || !model) return false;
    auto state = std::make_shared<InviteDialog>();
    state->model = std::move(model);
    state->build();
    auto dialog = makeDialog(root, L"Invite", state->content);
    dialog.PrimaryButtonText(L"Invite");
    dialog.CloseButtonText(L"Close");
    dialog.DefaultButton(controls::ContentDialogButton::Primary);
    state->dialog = winrt::make_weak(dialog);
    dialog.PrimaryButtonClick([state](auto&&, controls::ContentDialogButtonClickEventArgs const& args) {
        args.Cancel(true);
        state->model->invite();
    });
    dialog.Closing([state](auto&&, controls::ContentDialogClosingEventArgs const& args) {
        if (state->model->isInviting()) args.Cancel(true);
    });
    state->render();
    return show(dialog);
}

void leavingGuestRoom(const xaml::XamlRoot& root, std::shared_ptr<GuestRoomsModel> guests,
                      const wchar_t* ending, std::function<void()> act) {
    if (!guests || !guests->leavingEndsRoom()) return act();
    if (dialogShown) return;
    auto state = std::make_shared<EndRoomDialog>();
    state->guests = std::move(guests);
    state->build();
    auto text = label(L"Kannu sees no other member of the group in the guest room you are in. "
                      L"Leaving ends it: its guests are put out and its link stops working.");
    text.TextWrapping(xaml::TextWrapping::Wrap);
    auto dialog = makeDialog(root, L"End the guest room?", text);
    dialog.PrimaryButtonText(ending);
    dialog.CloseButtonText(L"Cancel");
    dialog.DefaultButton(controls::ContentDialogButton::Close);
    state->dialog = winrt::make_weak(dialog);
    dialog.Closed([state, act = std::move(act)](auto&&, const auto& args) {
        if (args.Result() == controls::ContentDialogResult::Primary) act();
    });
    show(dialog);
}

bool showProfile(const xaml::XamlRoot& root, std::shared_ptr<SessionModel> session,
                 bool showsSecretKey) {
    auto secret = session ? session->secretKey() : nullptr;
    if (dialogShown || !secret) return false;
    auto state = std::make_shared<ProfileDialog>();
    state->session = session;
    state->secret = std::move(secret);
    state->root = root;
    state->build();
    auto dialog = makeDialog(root, L"Your key", state->content);
    dialog.CloseButtonText(L"Done");
    state->dialog = winrt::make_weak(dialog);
    dialog.Closed([state, root, session](auto&&, auto&&) {
        state->secret->hide();
        if (state->signingOut)
            showNext(root, [root, session, signingOut = *state->signingOut] {
                showSignOut(root, session, signingOut);
            });
    });
    if (showsSecretKey) state->secret->show();
    return show(dialog);
}

}  // namespace kannu::app
