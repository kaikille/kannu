#include "pch.h"

#include "ui.h"

#include "texts.h"

namespace kannu::app {

using winrt::box_value;
using winrt::hstring;

xaml::Style style(const wchar_t* key) {
    return xaml::Application::Current().Resources().Lookup(box_value(key)).as<xaml::Style>();
}

xaml::Media::Brush brush(const wchar_t* key) {
    return xaml::Application::Current().Resources().Lookup(box_value(key)).as<xaml::Media::Brush>();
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
    auto block = label(text);
    block.TextWrapping(xaml::TextWrapping::Wrap);
    block.Foreground(brush(L"TextFillColorSecondaryBrush"));
    return block;
}

controls::TextBlock key(const hstring& npub) {
    auto block = label(npub);
    block.FontFamily(xaml::Media::FontFamily(L"Cascadia Mono, Consolas"));
    block.TextWrapping(xaml::TextWrapping::NoWrap);
    block.TextTrimming(xaml::TextTrimming::CharacterEllipsis);
    controls::ToolTipService::SetToolTip(block, box_value(npub));
    return block;
}

controls::Button button(const hstring& text, bool accent) {
    controls::Button button;
    button.Content(box_value(text));
    if (accent) button.Style(style(L"AccentButtonStyle"));
    return button;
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
    border.Background(brush(L"CardBackgroundFillColorDefaultBrush"));
    border.BorderBrush(brush(L"CardStrokeColorDefaultBrush"));
    border.BorderThickness(xaml::ThicknessHelper::FromUniformLength(1));
    border.CornerRadius(xaml::CornerRadiusHelper::FromUniformRadius(8));
    border.Padding(xaml::ThicknessHelper::FromUniformLength(16));
    border.Child(content);
    return border;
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

void showError(const controls::InfoBar& bar, const kannu::win::ViewModel& model) {
    if (const auto& code = model.error()) {
        bar.Message(texts::error(*code, model.errorDetail()));
        bar.IsOpen(true);
    } else {
        bar.IsOpen(false);
    }
}

void showNotAdded(const controls::StackPanel& panel,
                  const std::vector<kannu::win::NotAdded>& notAdded) {
    panel.Children().Clear();
    panel.Visibility(visible(!notAdded.empty()));
    if (notAdded.empty()) return;
    panel.Spacing(6);
    panel.Children().Append(heading(L"Not added"));
    for (const auto& each : notAdded) {
        controls::StackPanel row;
        row.Children().Append(key(winrt::to_hstring(each.npub)));
        row.Children().Append(note(texts::outcome(each.status)));
        panel.Children().Append(row);
    }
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
        self.entry_.setReference(winrt::to_string(self.reference_.Text()));
    }));
    reference_.PreviewKeyDown([weak = weak_from_this()](auto&&, xaml::Input::KeyRoutedEventArgs const& args) {
        if (args.Key() != winrt::Windows::System::VirtualKey::Enter) return;
        if (const auto self = weak.lock()) {
            args.Handled(true);
            self->entry_.add();
        }
    });
    row.Children().Append(reference_);
    add_ = button(L"Add");
    add_.Click(weakly(*this, [](MemberSection& self) { self.entry_.add(); }));
    controls::Grid::SetColumn(add_, 1);
    row.Children().Append(add_);
    root_.Children().Append(row);

    problem_.TextWrapping(xaml::TextWrapping::Wrap);
    problem_.Foreground(brush(L"SystemFillColorCriticalBrush"));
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

void MemberSection::render() {
    const auto reference = winrt::to_hstring(entry_.reference());
    if (reference_.Text() != reference) reference_.Text(reference);
    reference_.IsEnabled(enabled_);
    add_.IsEnabled(enabled_ && entry_.hasPendingReference());
    const auto problem = texts::memberProblem(entry_.problem());
    problem_.Text(problem);
    problem_.Visibility(visible(!problem.empty()));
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
