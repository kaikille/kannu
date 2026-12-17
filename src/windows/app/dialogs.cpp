#include "pch.h"

#include "texts.h"
#include "ui.h"
#include "views.h"

namespace kannu::app {

namespace {

using winrt::box_value;
using kannu::win::InviteModel;
using kannu::win::NewGroupModel;
using kannu::win::SessionModel;

// WinUI shows one ContentDialog per window at a time and throws on a second.
bool dialogShown = false;

controls::ContentDialog makeDialog(const xaml::XamlRoot& root, const wchar_t* title,
                                   const xaml::UIElement& content) {
    controls::ContentDialog dialog;
    dialog.XamlRoot(root);
    dialog.Style(style(L"DefaultContentDialogStyle"));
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
            self.model->setName(winrt::to_string(self.name.Text()));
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
        const auto typed = winrt::to_hstring(model->name());
        if (name.Text() != typed) name.Text(typed);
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

// As ProfileView.qml on Linux.
struct ProfileDialog : std::enable_shared_from_this<ProfileDialog> {
    std::shared_ptr<SessionModel> session;
    controls::StackPanel content;
    controls::TextBlock setup{nullptr};
    Connection changed;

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
        auto copy = button(L"Copy");
        copy.Click([npub](auto&&, auto&&) {
            winrt::Windows::ApplicationModel::DataTransfer::DataPackage package;
            package.SetText(npub);
            winrt::Windows::ApplicationModel::DataTransfer::Clipboard::SetContent(package);
        });
        content.Children().Append(copy);
        content.Children().Append(
            note(L"Give this key to the people who should be able to invite you. It is safe to share."));
        setup = note(L"");
        setup.Margin(xaml::ThicknessHelper::FromLengths(0, 8, 0, 0));
        content.Children().Append(setup);
        changed = Connection(session, session->changed,
                             weakly(*this, [](ProfileDialog& self) { self.render(); }));
        render();
    }

    void render() {
        const auto& pending = session->pendingSetup();
        setup.Visibility(visible(pending.has_value()));
        if (pending) setup.Text(texts::setup(*pending));
    }
};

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

bool showProfile(const xaml::XamlRoot& root, std::shared_ptr<SessionModel> session) {
    if (dialogShown || !session || !session->account()) return false;
    auto state = std::make_shared<ProfileDialog>();
    state->session = std::move(session);
    state->build();
    auto dialog = makeDialog(root, L"Your key", state->content);
    dialog.CloseButtonText(L"Done");
    dialog.Closed([state](auto&&, auto&&) {});
    return show(dialog);
}

}  // namespace kannu::app
