#include "pch.h"

#include "ui.h"

#include <cmath>

#include "texts.h"

namespace kannu::app {

using winrt::box_value;
using winrt::hstring;
using winrt::Windows::Foundation::IInspectable;

HWND prepareWindow(const xaml::Window& window, SIZE size, SIZE least, HWND beside) {
    HWND hwnd = nullptr;
    winrt::check_hresult(window.as<::IWindowNative>()->get_WindowHandle(&hwnd));
    const auto icon = [](int side) {
        return reinterpret_cast<LPARAM>(LoadImageW(GetModuleHandleW(nullptr), MAKEINTRESOURCEW(1),
                                                   IMAGE_ICON, side, side, LR_DEFAULTCOLOR));
    };
    static const LPARAM bigIcon = icon(GetSystemMetrics(SM_CXICON));
    static const LPARAM smallIcon = icon(GetSystemMetrics(SM_CXSMICON));
    SendMessageW(hwnd, WM_SETICON, ICON_BIG, bigIcon);
    SendMessageW(hwnd, WM_SETICON, ICON_SMALL, smallIcon);

    const auto shown = window.AppWindow();
    MONITORINFO display{};
    display.cbSize = sizeof display;
    const bool isBeside =
        beside && GetMonitorInfoW(MonitorFromWindow(beside, MONITOR_DEFAULTTONEAREST), &display);
    const RECT& room = display.rcWork;
    // There first, since the scale is that of the display it is on.
    if (isBeside) shown.Move({room.left, room.top});
    const auto scaled = [hwnd](LONG side) { return MulDiv(side, GetDpiForWindow(hwnd), 96); };
    const winrt::Windows::Graphics::SizeInt32 made{scaled(size.cx), scaled(size.cy)};
    shown.Resize(made);
    if (isBeside)
        shown.Move({room.left + (room.right - room.left - made.Width) / 2,
                    room.top + (room.bottom - room.top - made.Height) / 2});
    // Light also in Windows' dark mode unless told otherwise.
    shown.TitleBar().PreferredTheme(
        winrt::Microsoft::UI::Windowing::TitleBarTheme::UseDefaultAppMode);
    if (const auto presenter =
            shown.Presenter().try_as<winrt::Microsoft::UI::Windowing::OverlappedPresenter>()) {
        presenter.PreferredMinimumWidth(scaled(least.cx));
        presenter.PreferredMinimumHeight(scaled(least.cy));
    }
    return hwnd;
}

xaml::Style style(const wchar_t* key) {
    return xaml::Application::Current().Resources().Lookup(box_value(key)).as<xaml::Style>();
}

xaml::Visibility visible(bool shown) {
    return shown ? xaml::Visibility::Visible : xaml::Visibility::Collapsed;
}

controls::TextBlock label(const hstring& text, const wchar_t* styleKey) {
    controls::TextBlock block;
    block.Style(style(styleKey));
    block.Text(text);
    return block;
}

controls::TextBlock heading(const hstring& text) {
    return label(text, L"BodyStrongTextBlockStyle");
}

controls::TextBlock note(const hstring& text) {
    auto block = label(text, L"KannuNoteStyle");
    block.TextWrapping(xaml::TextWrapping::Wrap);
    return block;
}

controls::TextBlock warning(const hstring& text) {
    auto block = label(text, L"KannuWarningStyle");
    block.TextWrapping(xaml::TextWrapping::Wrap);
    return block;
}

controls::TextBlock caption(const hstring& text) { return label(text, L"KannuCaptionStyle"); }

controls::TextBlock key(const hstring& npub) {
    auto block = label(npub);
    block.FontFamily(xaml::Media::FontFamily(L"Cascadia Mono, Consolas"));
    block.TextWrapping(xaml::TextWrapping::NoWrap);
    block.TextTrimming(xaml::TextTrimming::CharacterEllipsis);
    controls::ToolTipService::SetToolTip(block, box_value(npub));
    return block;
}

bool hasFocus(const xaml::UIElement& element) {
    const auto root = element.XamlRoot();
    if (!root) return false;
    auto focused =
        xaml::Input::FocusManager::GetFocusedElement(root).try_as<xaml::DependencyObject>();
    while (focused && focused != element)
        focused = xaml::Media::VisualTreeHelper::GetParent(focused);
    return focused != nullptr;
}

void announce(const controls::TextBlock& text, const hstring& said) {
    namespace peers = xaml::Automation::Peers;
    const auto say = [said](const controls::TextBlock& shown) {
        if (const auto peer = peers::FrameworkElementAutomationPeer::CreatePeerForElement(shown))
            peer.RaiseNotificationEvent(
                peers::AutomationNotificationKind::Other,
                peers::AutomationNotificationProcessing::ImportantMostRecent,
                said.empty() ? shown.Text() : said, L"KannuNotice");
    };
    if (text.IsLoaded()) return say(text);
    text.Loaded([say](IInspectable const& sender, auto&&) {
        say(sender.as<controls::TextBlock>());
    });
}

namespace {

HWND windowOf(const xaml::XamlRoot& root) {
    return winrt::Microsoft::UI::GetWindowFromWindowId(
        root.ContentIslandEnvironment().AppWindowId());
}

bool putOnClipboard(UINT format, const void* data, std::size_t size) {
    const HGLOBAL memory = GlobalAlloc(GMEM_MOVEABLE, size);
    if (!memory) return false;
    std::memcpy(GlobalLock(memory), data, size);
    GlobalUnlock(memory);
    // Windows owns the memory once this has worked.
    if (SetClipboardData(format, memory)) return true;
    GlobalFree(memory);
    return false;
}

// Beside a secret key that Kannu copied, and gone from the clipboard with it.
UINT secretKeyMark() {
    static const UINT format = RegisterClipboardFormatW(L"app.kannu.secret-key");
    return format;
}

// https://learn.microsoft.com/en-us/windows/win32/dataxchg/clipboard-formats names the formats
// that keep a text out of the history, of other devices and of programs that watch the clipboard.
bool copyToClipboard(HWND window, const wchar_t* text, CopiedText kind) {
    bool isOpen = OpenClipboard(window);
    for (int i = 0; i < 10 && !isOpen; ++i) {
        Sleep(20);
        isOpen = OpenClipboard(window);
    }
    if (!isOpen) return false;
    bool isDone = EmptyClipboard();
    const DWORD no = 0;
    if (kind != CopiedText::shared)
        for (const auto* format : {L"ExcludeClipboardContentFromMonitorProcessing",
                                   L"CanIncludeInClipboardHistory", L"CanUploadToCloudClipboard"})
            isDone = isDone && putOnClipboard(RegisterClipboardFormatW(format), &no, sizeof no);
    if (kind == CopiedText::secretKey)
        isDone = isDone && putOnClipboard(secretKeyMark(), &no, sizeof no);
    isDone = isDone && putOnClipboard(CF_UNICODETEXT, text,
                                      (std::wcslen(text) + 1) * sizeof(wchar_t));
    if (!isDone) EmptyClipboard();
    CloseClipboard();
    return isDone;
}

}  // namespace

void hideFromCapture(const xaml::XamlRoot& root, bool isHidden) {
    static bool isLimited = false;
    static int change = 0;
    if (!isHidden && !isLimited) return;
    const HWND window = windowOf(root);
    const int current = ++change;
    if (isHidden) {
        isLimited = SetWindowDisplayAffinity(window, WDA_EXCLUDEFROMCAPTURE);
        return;
    }
    struct Wait {
        winrt::event_token token;
        int frames = 0;
        std::chrono::steady_clock::time_point drawn;
    };
    const auto wait = std::make_shared<Wait>();
    using xaml::Media::CompositionTarget;
    // Comes before each frame, so the second one tells that a frame without the secret is made.
    // The desktop shows that frame a little later, which nothing reports.
    wait->token = CompositionTarget::Rendering([wait, window, current](auto&&, auto&&) {
        const auto now = std::chrono::steady_clock::now();
        if (++wait->frames == 2) wait->drawn = now;
        const bool isOver = current != change;
        if (!isOver && (wait->frames < 2 || now - wait->drawn < std::chrono::milliseconds(200)))
            return;
        if (!isOver) {
            SetWindowDisplayAffinity(window, WDA_NONE);
            isLimited = false;
        }
        // The handler goes with this, and what it holds.
        CompositionTarget::Rendering(winrt::event_token(wait->token));
    });
}

// UTF-16 never has more units than UTF-8 has bytes, so the text stays where it is first put.
WideSecret::WideSecret(std::string_view secret) : text_(secret.size(), L'\0') {
    if (secret.empty()) return;
    const int size = int(secret.size());
    text_.resize(MultiByteToWideChar(CP_UTF8, 0, secret.data(), size, text_.data(), size));
}

bool copy(const wchar_t* text, CopiedText kind, const controls::TextBlock& problem) {
    const bool isCopied = copyToClipboard(windowOf(problem.XamlRoot()), text, kind);
    problem.Text(isCopied ? L""
                          : L"Not copied: another program is using the clipboard. Try again.");
    problem.Visibility(visible(!isCopied));
    if (!isCopied) announce(problem);
    return isCopied;
}

bool isSecretKeyOnClipboard() { return IsClipboardFormatAvailable(secretKeyMark()); }

controls::Button button(const hstring& text, bool accent) {
    controls::Button button;
    button.Content(box_value(text));
    if (accent) button.Style(style(L"AccentButtonStyle"));
    return button;
}

void showIcon(const controls::Primitives::ButtonBase& button, const wchar_t* glyph, bool warns,
              const hstring& tip, const hstring& name) {
    controls::FontIcon icon;
    icon.Glyph(glyph);
    icon.FontSize(16);
    if (warns) icon.Style(style(L"KannuWarningIconStyle"));
    button.Content(icon);
    controls::ToolTipService::SetToolTip(button, box_value(tip));
    xaml::Automation::AutomationProperties::SetName(button, name.empty() ? tip : name);
}

MuteButtons::MuteButtons(std::function<void()> switchMute, std::function<void()> switchDeafen) {
    mute_.Click([act = std::move(switchMute)](auto&&...) { act(); });
    deafen_.Click([act = std::move(switchDeafen)](auto&&...) { act(); });
}

void MuteButtons::addTo(const controls::StackPanel& row) const {
    row.Children().Append(mute_);
    row.Children().Append(deafen_);
}

void MuteButtons::show(bool isMuted, bool isDeafened) const {
    // Deafened, the microphone is closed too, and unmuting ends both.
    const bool isClosed = isMuted || isDeafened;
    const hstring mute = isClosed ? L"Unmute" : L"Mute";
    showIcon(mute_, isClosed ? L"\xEC54" : L"\xE720", isClosed, mute + L" (Ctrl+Shift+M)", mute);
    showIcon(deafen_, isDeafened ? L"\xE74F" : L"\xE767", isDeafened,
             isDeafened ? L"Hear the others again (Ctrl+Shift+D)"
                        : L"Hear nobody, and nobody hears you (Ctrl+Shift+D)",
             isDeafened ? L"Undeafen" : L"Deafen");
}

SpeakingMark::SpeakingMark(const hstring& name) {
    place_.Width(13);
    place_.Height(14);
    place_.VerticalAlignment(xaml::VerticalAlignment::Center);
    mark_.Style(style(L"KannuSpeakingMarkStyle"));
    // The plate of a contrast theme goes 2 past the bars on each side.
    mark_.Margin(xaml::ThicknessHelper::FromLengths(-2, 0, -2, 0));
    // Shapes and panels are nothing to a screen reader, a text with a name is. It lies under the
    // bars, since a contrast theme draws a plate behind every text.
    controls::TextBlock text;
    text.Text(L"\xA0");
    xaml::Automation::AutomationProperties::SetName(text, name);
    mark_.Children().Append(text);
    double left = 2;
    for (const double height : {7, 14, 10}) {
        xaml::Shapes::Rectangle bar;
        bar.Style(style(L"KannuSpeakingBarStyle"));
        bar.Width(3);
        bar.Height(height);
        bar.Margin(xaml::ThicknessHelper::FromLengths(left, 0, 0, 0));
        mark_.Children().Append(bar);
        left += 5;
    }
    place_.Children().Append(mark_);
    show(false);
}

controls::Grid nameWithMark(const controls::TextBlock& name, const SpeakingMark& mark) {
    name.TextWrapping(xaml::TextWrapping::NoWrap);
    name.MaxLines(1);
    name.TextTrimming(xaml::TextTrimming::CharacterEllipsis);
    name.VerticalAlignment(xaml::VerticalAlignment::Center);
    // As wide as the two, not as the row.
    controls::Grid both;
    both.HorizontalAlignment(xaml::HorizontalAlignment::Left);
    both.ColumnSpacing(8);
    both.ColumnDefinitions().Append(
        column(xaml::GridLengthHelper::FromValueAndType(1, xaml::GridUnitType::Star)));
    both.ColumnDefinitions().Append(column(xaml::GridLengthHelper::Auto()));
    both.Children().Append(name);
    controls::Grid::SetColumn(mark.element(), 1);
    both.Children().Append(mark.element());
    return both;
}

VolumeSlider::VolumeSlider(std::function<void(int)> pick) {
    // Before the value, which is cut to it.
    slider_.Maximum(CallChoices::maxVolume);
    slider_.StepFrequency(5);
    slider_.SmallChange(5);
    slider_.LargeChange(25);
    slider_.Value(CallChoices::normalVolume);
    slider_.Width(110);
    slider_.ValueChanged(
        [pick = std::move(pick)](
            auto&&, controls::Primitives::RangeBaseValueChangedEventArgs const& args) {
            pick(static_cast<int>(std::lround(args.NewValue())));
        });
    percent_.MinWidth(56);
    percent_.Padding(xaml::ThicknessHelper::FromUniformLength(4));
    const hstring back = L"Back to " + texts::percent(CallChoices::normalVolume);
    controls::ToolTipService::SetToolTip(percent_, box_value(back));
    xaml::Automation::AutomationProperties::SetHelpText(percent_, back);
    percent_.Click([slider = slider_](auto&&...) {
        // At the normal volume the button is off, and cannot keep the keyboard.
        slider.Focus(xaml::FocusState::Programmatic);
        slider.Value(CallChoices::normalVolume);
    });
    place_.ColumnSpacing(8);
    place_.HorizontalAlignment(xaml::HorizontalAlignment::Right);
    place_.VerticalAlignment(xaml::VerticalAlignment::Center);
    place_.Margin(xaml::ThicknessHelper::FromLengths(8, 0, 0, 0));
    for (int i = 0; i < 2; ++i)
        place_.ColumnDefinitions().Append(column(xaml::GridLengthHelper::Auto()));
    place_.Children().Append(slider_);
    controls::Grid::SetColumn(percent_, 1);
    place_.Children().Append(percent_);
}

void VolumeSlider::addTo(const controls::Grid& row, int32_t column) const {
    for (int i = 0; i < 2; ++i) {
        controls::RowDefinition line;
        line.Height(xaml::GridLengthHelper::Auto());
        row.RowDefinitions().Append(line);
    }
    row.ColumnDefinitions().Append(app::column(xaml::GridLengthHelper::Auto()));
    controls::Grid::SetColumn(place_, column);
    row.Children().Append(place_);
    row.SizeChanged([place = place_, column](auto&&, xaml::SizeChangedEventArgs const& args) {
        const bool isNarrow = args.NewSize().Width < 440;
        controls::Grid::SetRow(place, isNarrow ? 1 : 0);
        controls::Grid::SetColumn(place, isNarrow ? 0 : column);
        controls::Grid::SetColumnSpan(place, isNarrow ? column + 1 : 1);
    });
}

void VolumeSlider::show(int percent, const hstring& person) const {
    slider_.Value(percent);
    const auto shown = texts::percent(percent);
    percent_.Content(box_value(shown));
    percent_.IsEnabled(percent != CallChoices::normalVolume);
    const hstring volume = L"Volume of " + person;
    xaml::Automation::AutomationProperties::SetName(slider_, volume);
    xaml::Automation::AutomationProperties::SetName(percent_, volume + L", " + shown);
}

TalkingLine::TalkingLine() : text_(caption(L"")), longest_(caption(L"")) {
    longest_.Opacity(0);
    xaml::Automation::AutomationProperties::SetAccessibilityView(
        longest_, xaml::Automation::Peers::AccessibilityView::Raw);
    for (const auto& text : {longest_, text_}) {
        text.TextWrapping(xaml::TextWrapping::Wrap);
        place_.Children().Append(text);
    }
}

void TalkingLine::show(const kannu::win::CallChoicesModel* choices, bool isHere, Talking talking,
                       bool isMuted, bool isDeafened) const {
    // The room hears of push to talk a moment later than choices.
    const bool isShown =
        isHere && choices && choices->isPushToTalk() && talking != Talking::open;
    place_.Visibility(visible(isShown));
    if (!isShown) return;
    text_.Text(texts::pushToTalk(talking, isMuted, isDeafened, *choices));
    longest_.Text(texts::pushToTalk(Talking::closed, false, false, *choices));
}

controls::ProgressRing ring(double size) {
    controls::ProgressRing ring;
    ring.Width(size);
    ring.Height(size);
    ring.IsActive(true);
    return ring;
}

controls::Border card(const xaml::UIElement& content) {
    controls::Border border;
    border.Style(style(L"KannuCardStyle"));
    border.Child(content);
    return border;
}

controls::ColumnDefinition column(xaml::GridLength width) {
    controls::ColumnDefinition definition;
    definition.Width(width);
    return definition;
}

controls::Grid titleRow(const hstring& title,
                        std::initializer_list<xaml::FrameworkElement> buttons) {
    controls::Grid row;
    row.ColumnSpacing(8);
    row.ColumnDefinitions().Append(
        column(xaml::GridLengthHelper::FromValueAndType(1, xaml::GridUnitType::Star)));
    row.ColumnDefinitions().Append(column(xaml::GridLengthHelper::Auto()));
    for (int i = 0; i < 2; ++i) {
        controls::RowDefinition line;
        line.Height(xaml::GridLengthHelper::Auto());
        row.RowDefinitions().Append(line);
    }
    auto text = label(title, L"BodyStrongTextBlockStyle");
    text.TextWrapping(xaml::TextWrapping::NoWrap);
    text.TextTrimming(xaml::TextTrimming::CharacterEllipsis);
    text.VerticalAlignment(xaml::VerticalAlignment::Center);
    row.Children().Append(text);
    for (const auto& each : buttons) {
        controls::Grid::SetColumn(each, 1);
        each.HorizontalAlignment(xaml::HorizontalAlignment::Right);
        row.Children().Append(each);
        const auto place = [row = winrt::make_weak(row), each = winrt::make_weak(each)](auto&&...) {
            // What either room's title takes, with the space between.
            constexpr double titleWidth = 90;
            const auto all = row.get();
            const auto one = each.get();
            if (!all || !one) return;
            const bool isUnder = one.ActualWidth() + titleWidth > all.ActualWidth();
            controls::Grid::SetRow(one, isUnder ? 1 : 0);
            controls::Grid::SetColumn(one, isUnder ? 0 : 1);
            controls::Grid::SetColumnSpan(one, isUnder ? 2 : 1);
        };
        row.SizeChanged(place);
        each.SizeChanged(place);
    }
    return row;
}

xaml::DataTemplate gridTemplate() {
    return xaml::Markup::XamlReader::Load(
               L"<DataTemplate xmlns=\"http://schemas.microsoft.com/winfx/2006/xaml/presentation\">"
               L"<Grid/></DataTemplate>")
        .as<xaml::DataTemplate>();
}

void nameRow(const xaml::DependencyObject& row, std::initializer_list<winrt::hstring> parts) {
    std::wstring name;
    for (const auto& part : parts) {
        if (part.empty()) continue;
        if (!name.empty()) name += L", ";
        name += part;
    }
    xaml::Automation::AutomationProperties::SetName(row, winrt::hstring(name));
}

controls::InfoBar errorBar(std::weak_ptr<kannu::win::ViewModel> model) {
    controls::InfoBar bar;
    bar.Severity(controls::InfoBarSeverity::Error);
    bar.IsClosable(true);
    bar.IsOpen(false);
    bar.CloseButtonClick([model](auto&&, auto&&) {
        if (const auto shown = model.lock()) shown->clearError();
    });
    return bar;
}

void showError(const controls::InfoBar& bar, const kannu::win::ViewModel& model,
               bool isAboutThis) {
    if (const auto& code = model.error(); code && isAboutThis) {
        bar.Message(texts::error(*code, model.errorDetail()));
        bar.IsOpen(true);
    } else {
        bar.IsOpen(false);
    }
}

void showNotAdded(const controls::StackPanel& panel,
                  const std::vector<kannu::win::NotAdded>& notAdded) {
    const bool wasShown = panel.Children().Size() > 0;
    panel.Children().Clear();
    panel.Visibility(visible(!notAdded.empty()));
    if (notAdded.empty()) return;
    panel.Spacing(6);
    const auto title = heading(L"Not added");
    panel.Children().Append(title);
    std::wstring said = title.Text().c_str();
    for (const auto& each : notAdded) {
        const auto outcome = texts::outcome(each.status);
        controls::StackPanel row;
        row.Children().Append(key(winrt::to_hstring(each.npub)));
        row.Children().Append(note(outcome));
        panel.Children().Append(row);
        said += L". " + outcome;
    }
    if (!wasShown) announce(title, hstring(said));
}

std::shared_ptr<MemberSection> MemberSection::make(std::shared_ptr<void> owner,
                                                   kannu::win::MemberEntry& entry) {
    std::shared_ptr<MemberSection> section(new MemberSection(std::move(owner), entry));
    section->build();
    return section;
}

MemberSection::MemberSection(std::shared_ptr<void> owner, kannu::win::MemberEntry& entry)
    : owner_(std::move(owner)), entry_(entry) {}

void MemberSection::build() {
    root_.Spacing(8);
    root_.Children().Append(heading(L"People"));
    members_.Spacing(4);
    root_.Children().Append(members_);

    controls::Grid row;
    row.ColumnSpacing(8);
    row.ColumnDefinitions().Append(controls::ColumnDefinition());
    controls::ColumnDefinition buttonColumn;
    buttonColumn.Width(xaml::GridLengthHelper::Auto());
    row.ColumnDefinitions().Append(buttonColumn);
    reference_.PlaceholderText(L"Public key (npub1...)");
    reference_.IsSpellCheckEnabled(false);
    reference_.TextChanged(weakly(*this, [](MemberSection& self) {
        self.entry_.setReference(self.typed_.take());
    }));
    reference_.PreviewKeyDown([weak = weak_from_this()](auto&&, xaml::Input::KeyRoutedEventArgs const& args) {
        if (args.Key() != winrt::Windows::System::VirtualKey::Enter) return;
        if (const auto self = weak.lock()) {
            args.Handled(true);
            self->add();
        }
    });
    row.Children().Append(reference_);
    add_ = button(L"Add");
    add_.Click(weakly(*this, [](MemberSection& self) { self.add(); }));
    controls::Grid::SetColumn(add_, 1);
    row.Children().Append(add_);
    root_.Children().Append(row);

    problem_ = warning(L"");
    root_.Children().Append(problem_);
    root_.Children().Append(note(L"Ask each person for their public key. They find it under Your key."));
    error_ = errorBar(std::weak_ptr<kannu::win::ViewModel>(
        std::shared_ptr<kannu::win::ViewModel>(owner_, &entry_)));
    root_.Children().Append(error_);

    changed_ = Connection(owner_, entry_.changed, weakly(*this, [](MemberSection& self) {
                              self.render();
                          }));
    membersChanged_ = Connection(owner_, entry_.members().changed,
                                 weakly(*this, [](MemberSection& self) { self.render(); }));
    render();
}

void MemberSection::add() {
    entry_.setReference(typed_.take());
    entry_.add();
}

void MemberSection::render() {
    typed_.show(entry_.reference());
    reference_.IsEnabled(enabled_);
    add_.IsEnabled(enabled_ && entry_.hasPendingReference());
    const auto problem = texts::memberProblem(entry_.problem());
    const bool isNewProblem = !problem.empty() && problem != problem_.Text();
    problem_.Text(problem);
    problem_.Visibility(visible(!problem.empty()));
    if (isNewProblem) announce(problem_);
    showError(error_, entry_);

    members_.Children().Clear();
    for (const auto& member : entry_.members().rows()) {
        controls::Grid row;
        row.ColumnSpacing(8);
        row.ColumnDefinitions().Append(controls::ColumnDefinition());
        controls::ColumnDefinition buttonColumn;
        buttonColumn.Width(xaml::GridLengthHelper::Auto());
        row.ColumnDefinitions().Append(buttonColumn);
        auto npub = key(winrt::to_hstring(member.npub));
        npub.VerticalAlignment(xaml::VerticalAlignment::Center);
        row.Children().Append(npub);
        auto remove = button(L"Remove");
        remove.IsEnabled(enabled_);
        remove.Click(weakly(*this, [id = member.id](MemberSection& self) { self.entry_.remove(id); }));
        controls::Grid::SetColumn(remove, 1);
        row.Children().Append(remove);
        members_.Children().Append(row);
    }
    members_.Visibility(visible(entry_.members().size() > 0));
}

void MemberSection::setEnabled(bool enabled) {
    enabled_ = enabled;
    render();
}

}  // namespace kannu::app
