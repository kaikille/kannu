#include "pch.h"

#include "texts.h"
#include "ui.h"
#include "views.h"

namespace kannu::app {

namespace {

using kannu::win::SessionModel;

// A few sentences in the middle of the window, with what follows them.
class Page final : public View {
public:
    Page(const wchar_t* title, const std::vector<winrt::hstring>& said) {
        panel_.Spacing(12);
        panel_.MaxWidth(480);
        panel_.Padding(xaml::ThicknessHelper::FromUniformLength(24));
        panel_.HorizontalAlignment(xaml::HorizontalAlignment::Center);
        panel_.VerticalAlignment(xaml::VerticalAlignment::Center);
        const auto heading = label(title, L"SubtitleTextBlockStyle");
        heading.TextWrapping(xaml::TextWrapping::Wrap);
        xaml::Automation::AutomationProperties::SetHeadingLevel(
            heading, xaml::Automation::Peers::AutomationHeadingLevel::Level1);
        panel_.Children().Append(heading);
        std::wstring all = std::wstring(title) + L".";
        for (const auto& sentence : said) {
            auto text = label(sentence);
            text.TextWrapping(xaml::TextWrapping::Wrap);
            panel_.Children().Append(text);
            all += L" " + sentence;
        }
        announce(heading, winrt::hstring(all));
        scroll_.Content(panel_);
    }

    controls::StackPanel panel() const { return panel_; }
    xaml::UIElement element() const override { return scroll_; }

private:
    controls::ScrollViewer scroll_;
    controls::StackPanel panel_;
};

void focusOnceShown(const controls::Button& button) {
    button.Loaded([](const auto& sender, auto&&) {
        sender.template as<controls::Button>().Focus(xaml::FocusState::Programmatic);
    });
}

}  // namespace

std::shared_ptr<View> signOutNoticeView(std::shared_ptr<SessionModel> session) {
    auto said = texts::keyOnClipboard(session->copiedKey());
    for (const auto& left : texts::signOut(session->signOutNotice().value_or(SignOutResult())))
        said.push_back(left);
    auto page = std::make_shared<Page>(L"Signed out", said);
    auto read = button(L"OK", true);
    read.Click([session](auto&&, auto&&) { session->signOutWasRead(); });
    focusOnceShown(read);
    page->panel().Children().Append(read);
    return page;
}

std::shared_ptr<View> unfinishedSignOutView(std::shared_ptr<SessionModel> session) {
    auto page = std::make_shared<Page>(
        L"Signing out did not finish",
        std::vector<winrt::hstring>{
            L"It stopped before your key and your messages were deleted from this device. You may "
            L"have left some of your chats already, and Kannu goes on leaving those it had begun "
            L"to leave, also if you stay signed in. Do you want to finish signing out?",
            L"The secret key on this device may be the only copy. Without a copy you cannot come "
            L"back to this account."});
    auto key = button(L"Show secret key");
    key.Click([session](const auto& sender, auto&&) {
        showProfile(sender.template as<xaml::UIElement>().XamlRoot(), session, true);
    });
    page->panel().Children().Append(key);
    controls::StackPanel answers;
    answers.Orientation(controls::Orientation::Horizontal);
    answers.Spacing(8);
    auto stay = button(L"Stay signed in");
    stay.Click([session](auto&&, auto&&) { session->signOutWasRead(); });
    focusOnceShown(stay);
    answers.Children().Append(stay);
    auto finish = button(L"Sign out");
    finish.Click([session](auto&&, auto&&) { session->signOut(); });
    answers.Children().Append(finish);
    page->panel().Children().Append(answers);
    return page;
}

std::shared_ptr<View> signingOutView(const SessionModel& session) {
    auto page = std::make_shared<Page>(
        L"Signing out", texts::signingOut(session.isClosing(), session.isSignOutSlow(),
                                          session.copiedKey()));
    page->panel().Children().InsertAt(0, ring(48));
    if (session.isSignOutSlow()) {
        auto close = button(L"Close anyway");
        // At once, since a sign-out that hangs could hold up the app's ordinary end as well.
        close.Click([](auto&&, auto&&) { TerminateProcess(GetCurrentProcess(), 0); });
        page->panel().Children().Append(close);
    }
    return page;
}

}  // namespace kannu::app
