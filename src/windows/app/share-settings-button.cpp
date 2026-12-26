#include "pch.h"

#include "texts.h"
#include "ui.h"
#include "views.h"

namespace kannu::app {

namespace {

using kannu::win::VoiceRoomModel;
using Quality = ShareSettings::Quality;
using Priority = ShareSettings::Priority;
using Automation = xaml::Automation::AutomationProperties;

// How this device's screen is sent, behind a button, as ShareSettingsButton.qml on Linux.
class ShareSettingsButton final : public View,
                                  public std::enable_shared_from_this<ShareSettingsButton> {
public:
    explicit ShareSettingsButton(std::shared_ptr<VoiceRoomModel> voice)
        : voice_(std::move(voice)) {}

    void build();
    xaml::UIElement element() const override { return button_; }

private:
    template <typename Value>
    using Choices = std::vector<std::pair<Value, controls::RadioButton>>;

    template <typename Value>
    void add(const controls::StackPanel& panel, Choices<Value>& choices,
             const winrt::hstring& title, std::initializer_list<Value> values,
             winrt::hstring (*name)(Value), void (VoiceRoomModel::*pick)(Value));
    void render();

    std::shared_ptr<VoiceRoomModel> voice_;
    controls::Button button_;
    controls::Flyout flyout_;
    Choices<Quality> qualities_;
    Choices<Priority> priorities_;
    Connection changed_;
};

void ShareSettingsButton::build() {
    controls::StackPanel panel;
    panel.Width(300);
    panel.Spacing(4);
    add<Quality>(panel, qualities_, L"Quality of your screen",
                 {Quality::lighter, Quality::normal, Quality::higher}, texts::shareQuality,
                 &VoiceRoomModel::setShareQuality);
    add<Priority>(panel, priorities_, L"When this computer or a connection is too slow, keep",
                  {Priority::movement, Priority::sharpness}, texts::sharePriority,
                  &VoiceRoomModel::setSharePriority);
    flyout_.Content(panel);
    flyout_.Placement(controls::Primitives::FlyoutPlacementMode::Bottom);
    flyout_.Opened(weakly(*this, [](ShareSettingsButton& self) {
        for (const auto& [value, choice] : self.qualities_)
            if (value == self.voice_->shareSettings().quality)
                choice.Focus(xaml::FocusState::Programmatic);
    }));
    showIcon(button_, L"\xE713", false, L"How your screen is sent");
    button_.Flyout(flyout_);
    button_.Unloaded(weakly(*this, [](ShareSettingsButton& self) { self.flyout_.Hide(); }));
    changed_ = Connection(voice_, voice_->changed,
                          weakly(*this, [](ShareSettingsButton& self) { self.render(); }));
    render();
}

template <typename Value>
void ShareSettingsButton::add(const controls::StackPanel& panel, Choices<Value>& choices,
                              const winrt::hstring& title, std::initializer_list<Value> values,
                              winrt::hstring (*name)(Value),
                              void (VoiceRoomModel::*pick)(Value)) {
    auto heading = label(title, L"BodyStrongTextBlockStyle");
    heading.TextWrapping(xaml::TextWrapping::Wrap);
    panel.Children().Append(heading);
    // One each, since the radio buttons of one panel are one choice.
    controls::StackPanel buttons;
    for (const Value value : values) {
        controls::RadioButton choice;
        auto text = label(name(value));
        text.TextWrapping(xaml::TextWrapping::Wrap);
        // Read with the button's own name.
        Automation::SetAccessibilityView(text, xaml::Automation::Peers::AccessibilityView::Raw);
        choice.Content(text);
        Automation::SetName(choice, title + L": " + name(value));
        // Not Click, which a screen reader's or another program's pick does not raise.
        choice.Checked(weakly(*this, [value, pick](ShareSettingsButton& self) {
            ((*self.voice_).*pick)(value);
        }));
        buttons.Children().Append(choice);
        choices.emplace_back(value, choice);
    }
    panel.Children().Append(buttons);
}

void ShareSettingsButton::render() {
    // The button goes with the share, and would leave the choices behind.
    if (!voice_->isSharingScreen()) flyout_.Hide();
    // A copy, since checking a button calls the model.
    const auto settings = voice_->shareSettings();
    for (const auto& [value, choice] : qualities_) choice.IsChecked(value == settings.quality);
    for (const auto& [value, choice] : priorities_) choice.IsChecked(value == settings.priority);
}

}  // namespace

std::shared_ptr<View> shareSettingsButton(std::shared_ptr<VoiceRoomModel> voice) {
    auto view = std::make_shared<ShareSettingsButton>(std::move(voice));
    view->build();
    return view;
}

}  // namespace kannu::app
