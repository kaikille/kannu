#include "pch.h"

#include "ui.h"
#include "views.h"

namespace kannu::app {

namespace {

// Create a key or sign in with one, as WelcomeView.qml on Linux.
class WelcomeView final : public View, public std::enable_shared_from_this<WelcomeView> {
public:
    explicit WelcomeView(std::shared_ptr<kannu::win::SessionModel> session)
        : session_(std::move(session)) {}

    void build();
    xaml::UIElement element() const override { return root_; }

private:
    void render();
    void signIn();

    std::shared_ptr<kannu::win::SessionModel> session_;
    controls::StackPanel root_;
    controls::Button create_{nullptr};
    controls::Button existing_{nullptr};
    controls::PasswordBox secretKey_;
    controls::Button signIn_{nullptr};
    controls::Button back_{nullptr};
    controls::ProgressRing working_{nullptr};
    bool showsSignIn_ = false;
    Connection changed_;
};

void WelcomeView::build() {
    root_.Spacing(16);
    root_.MaxWidth(420);
    root_.Padding(xaml::ThicknessHelper::FromUniformLength(24));
    root_.HorizontalAlignment(xaml::HorizontalAlignment::Stretch);
    root_.VerticalAlignment(xaml::VerticalAlignment::Center);

    auto name = label(L"Kannu", L"TitleLargeTextBlockStyle");
    name.HorizontalAlignment(xaml::HorizontalAlignment::Center);
    root_.Children().Append(name);
    auto about = note(L"A voice room for playing with friends, with screen sharing and encrypted chat. "
                      L"Your identity is a Nostr key that stays on this device.");
    about.TextAlignment(xaml::TextAlignment::Center);
    about.Margin(xaml::ThicknessHelper::FromLengths(0, 0, 0, 24));
    root_.Children().Append(about);

    const auto wide = [](controls::Button button) {
        button.HorizontalAlignment(xaml::HorizontalAlignment::Stretch);
        return button;
    };
    create_ = wide(button(L"Create a new key", true));
    create_.Click(weakly(*this, [](WelcomeView& self) { self.session_->createAccount(); }));
    root_.Children().Append(create_);
    existing_ = wide(button(L"Sign in with an existing key"));
    existing_.Click(weakly(*this, [](WelcomeView& self) {
        self.showsSignIn_ = true;
        self.render();
        self.secretKey_.Focus(xaml::FocusState::Programmatic);
    }));
    root_.Children().Append(existing_);

    secretKey_.PlaceholderText(L"Secret key (nsec1...)");
    secretKey_.PasswordChanged(weakly(*this, [](WelcomeView& self) { self.render(); }));
    secretKey_.PreviewKeyDown(
        [weak = weak_from_this()](auto&&, xaml::Input::KeyRoutedEventArgs const& args) {
            if (args.Key() != winrt::Windows::System::VirtualKey::Enter) return;
            if (const auto self = weak.lock()) {
                args.Handled(true);
                self->signIn();
            }
        });
    root_.Children().Append(secretKey_);
    signIn_ = wide(button(L"Sign in", true));
    signIn_.Click(weakly(*this, [](WelcomeView& self) { self.signIn(); }));
    root_.Children().Append(signIn_);
    back_ = wide(button(L"Back"));
    back_.Click(weakly(*this, [](WelcomeView& self) {
        self.secretKey_.Password(L"");
        self.showsSignIn_ = false;
        self.render();
    }));
    root_.Children().Append(back_);

    working_ = ring();
    working_.HorizontalAlignment(xaml::HorizontalAlignment::Center);
    root_.Children().Append(working_);

    changed_ = Connection(session_, session_->changed,
                          weakly(*this, [](WelcomeView& self) { self.render(); }));
    render();
}

void WelcomeView::render() {
    const bool working = session_->isWorking();
    create_.Visibility(visible(!showsSignIn_));
    create_.IsEnabled(!working);
    existing_.Visibility(visible(!showsSignIn_));
    existing_.IsEnabled(!working);
    secretKey_.Visibility(visible(showsSignIn_));
    signIn_.Visibility(visible(showsSignIn_));
    signIn_.IsEnabled(!secretKey_.Password().empty() && !working);
    back_.Visibility(visible(showsSignIn_));
    working_.Visibility(visible(working));
}

void WelcomeView::signIn() {
    if (secretKey_.Password().empty() || session_->isWorking()) return;
    session_->signInWithKey(winrt::to_string(secretKey_.Password()));
    secretKey_.Password(L"");
}

}  // namespace

std::shared_ptr<View> welcomeView(std::shared_ptr<kannu::win::SessionModel> session) {
    auto view = std::make_shared<WelcomeView>(std::move(session));
    view->build();
    return view;
}

}  // namespace kannu::app
