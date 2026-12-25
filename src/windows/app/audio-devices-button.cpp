#include "pch.h"

#include "kannu/win/rows.h"
#include "texts.h"
#include "ui.h"
#include "views.h"

namespace kannu::app {

namespace {

using kannu::win::AudioDevicesModel;
using kannu::win::CallChoicesModel;
using Automation = xaml::Automation::AutomationProperties;

// The microphones and the speakers behind a button, as AudioDevicesButton.qml on Linux, with push
// to talk under the first and the chimes under the second.
class AudioDevicesButton final : public View,
                                 public std::enable_shared_from_this<AudioDevicesButton> {
public:
    AudioDevicesButton(std::shared_ptr<AudioDevicesModel> devices,
                       std::shared_ptr<CallChoicesModel> choices)
        : devices_(std::move(devices)), choices_(std::move(choices)) {}

    void build();
    xaml::UIElement element() const override { return button_; }

private:
    struct Choice {
        std::string id;
        controls::RadioButton button;
        controls::TextBlock name{nullptr};
    };
    struct Choices {
        AudioDevicesModel::Kind kind;
        winrt::hstring title;
        // One each, since the radio buttons of one panel are one choice.
        controls::StackPanel panel;
        std::vector<Choice> shown;
    };

    void render();
    void render(Choices& choices);
    void addPushToTalk(const controls::StackPanel& panel);
    void addChimes(const controls::StackPanel& panel);
    void renderCallChoices();
    Choice makeChoice(AudioDevicesModel::Kind kind, const std::string& id);
    static void focusChosen(const Choices& choices);

    std::shared_ptr<AudioDevicesModel> devices_;
    std::shared_ptr<CallChoicesModel> choices_;
    controls::Button button_;
    controls::Flyout flyout_;
    Choices microphones_{AudioDevicesModel::Kind::microphone, L"Microphone"};
    Choices speakers_{AudioDevicesModel::Kind::speaker, L"Speaker"};
    controls::CheckBox pushToTalk_;
    controls::Button key_;
    controls::TextBlock keyText_{nullptr};
    controls::CheckBox chimes_;
    controls::TextBlock replaced_{nullptr};
    // Has the model follow the devices while the lists are open.
    std::shared_ptr<void> shown_;
    Connection changed_;
    Connection choicesChanged_;
};

void AudioDevicesButton::build() {
    controls::StackPanel panel;
    panel.Width(300);
    panel.Spacing(4);
    for (auto* choices : {&microphones_, &speakers_}) {
        panel.Children().Append(label(choices->title, L"BodyStrongTextBlockStyle"));
        panel.Children().Append(choices->panel);
        if (!choices_) continue;
        if (choices == &microphones_)
            addPushToTalk(panel);
        else
            addChimes(panel);
    }
    replaced_ = caption(L"");
    replaced_.TextWrapping(xaml::TextWrapping::Wrap);
    panel.Children().Append(replaced_);
    flyout_.Content(panel);
    flyout_.Placement(controls::Primitives::FlyoutPlacementMode::Bottom);
    flyout_.Opened(weakly(*this, [](AudioDevicesButton& self) {
        self.shown_ = self.devices_->show();
        focusChosen(self.microphones_);
    }));
    flyout_.Closed(weakly(*this, [](AudioDevicesButton& self) {
        self.shown_.reset();
        if (self.choices_) self.choices_->stopPickingKey();
    }));
    button_.Flyout(flyout_);
    button_.Unloaded(weakly(*this, [](AudioDevicesButton& self) { self.flyout_.Hide(); }));
    changed_ = Connection(devices_, devices_->changed,
                          weakly(*this, [](AudioDevicesButton& self) { self.render(); }));
    if (choices_) {
        choicesChanged_ = Connection(
            choices_, choices_->changed,
            weakly(*this, [](AudioDevicesButton& self) { self.renderCallChoices(); }));
        renderCallChoices();
    }
    render();
}

void AudioDevicesButton::addPushToTalk(const controls::StackPanel& panel) {
    pushToTalk_.Content(winrt::box_value(L"Push to talk"));
    // As with the devices, not Click.
    pushToTalk_.Checked(weakly(
        *this, [](AudioDevicesButton& self) { self.choices_->setPushToTalk(true); }));
    pushToTalk_.Unchecked(weakly(
        *this, [](AudioDevicesButton& self) { self.choices_->setPushToTalk(false); }));
    panel.Children().Append(pushToTalk_);
    keyText_ = label(L"");
    // Read with the button's own name.
    Automation::SetAccessibilityView(keyText_,
                                     xaml::Automation::Peers::AccessibilityView::Raw);
    key_.Content(keyText_);
    key_.HorizontalAlignment(xaml::HorizontalAlignment::Stretch);
    key_.Click(weakly(*this, [](AudioDevicesButton& self) {
        if (self.choices_->isPickingKey())
            self.choices_->stopPickingKey();
        else
            self.choices_->pickKey();
    }));
    panel.Children().Append(key_);
    // The key that is being picked does nothing else here, such as close the menu.
    const auto take = [weak = weak_from_this()](auto&&,
                                                xaml::Input::KeyRoutedEventArgs const& args) {
        const auto self = weak.lock();
        if (self && self->choices_->isPickingKey()) args.Handled(true);
    };
    panel.PreviewKeyDown(take);
    panel.PreviewKeyUp(take);
}

void AudioDevicesButton::addChimes(const controls::StackPanel& panel) {
    chimes_.Content(winrt::box_value(L"Sounds when people come and go"));
    chimes_.Checked(
        weakly(*this, [](AudioDevicesButton& self) { self.choices_->setChimes(true); }));
    chimes_.Unchecked(
        weakly(*this, [](AudioDevicesButton& self) { self.choices_->setChimes(false); }));
    panel.Children().Append(chimes_);
}

void AudioDevicesButton::renderCallChoices() {
    pushToTalk_.IsChecked(choices_->isPushToTalk());
    chimes_.IsChecked(choices_->hasChimes());
    key_.Visibility(visible(choices_->isPushToTalk()));
    const auto text = texts::talkKeyChoice(*choices_);
    if (keyText_.Text() == text) return;
    keyText_.Text(text);
    Automation::SetName(key_, text);
    // Said as a key is asked for and once it is picked.
    if (flyout_.IsOpen() && choices_->isPushToTalk()) announce(keyText_);
}

void AudioDevicesButton::render() {
    // The button goes with the room, and would leave the lists behind.
    if (!devices_->isInCall()) flyout_.Hide();
    const auto replaced = texts::replacedDevices(*devices_);
    const winrt::hstring name = L"Microphone and speaker";
    showIcon(button_, L"\xE95B", !replaced.empty(), replaced.empty() ? name : replaced, name);
    Automation::SetHelpText(button_, replaced);
    replaced_.Text(replaced);
    replaced_.Visibility(visible(!replaced.empty()));
    render(microphones_);
    render(speakers_);
}

// Leaves the devices that stay where they stand, and the keyboard on its own.
void AudioDevicesButton::render(Choices& choices) {
    auto& shown = choices.shown;
    const auto options = devices_->options(choices.kind);
    std::optional<std::size_t> focused;
    if (const auto root = button_.XamlRoot()) {
        const auto element = xaml::Input::FocusManager::GetFocusedElement(root);
        for (std::size_t i = 0; i < shown.size(); ++i)
            if (element == shown[i].button) focused = i;
    }
    const std::string focusedId = focused ? shown[*focused].id : std::string();
    std::vector<std::string> shownIds;
    for (const auto& choice : shown) shownIds.push_back(choice.id);
    std::vector<std::string> ids;
    for (const auto& option : options) ids.push_back(option.id);
    for (const auto& step : kannu::win::rowSteps(shownIds, ids, focusedId)) {
        const auto at = shown.begin() + static_cast<std::ptrdiff_t>(step.index);
        const auto index = static_cast<uint32_t>(step.index);
        if (step.id) {
            const auto added = shown.insert(at, makeChoice(choices.kind, *step.id));
            choices.panel.Children().InsertAt(index, added->button);
        } else {
            shown.erase(at);
            choices.panel.Children().RemoveAt(index);
        }
    }
    for (std::size_t i = 0; i < options.size(); ++i) {
        const auto name = texts::audioDevice(options[i]);
        shown[i].name.Text(name);
        Automation::SetName(shown[i].button, choices.title + L": " + name);
        shown[i].button.IsEnabled(!options[i].isMissing);
        shown[i].button.IsChecked(options[i].id == devices_->chosen(choices.kind));
    }
    if (!focused) return;
    // The nearest that can be picked, which the first always can.
    std::size_t next = std::min(*focused, options.size() - 1);
    for (std::size_t i = 0; i < options.size(); ++i)
        if (options[i].id == focusedId) next = i;
    while (next > 0 && options[next].isMissing) --next;
    if (shown[next].button.FocusState() == xaml::FocusState::Unfocused)
        shown[next].button.Focus(xaml::FocusState::Programmatic);
}

AudioDevicesButton::Choice AudioDevicesButton::makeChoice(AudioDevicesModel::Kind kind,
                                                          const std::string& id) {
    Choice choice;
    choice.id = id;
    choice.name = label(L"");
    // Read with the button's own name.
    Automation::SetAccessibilityView(choice.name,
                                     xaml::Automation::Peers::AccessibilityView::Raw);
    choice.button.Content(choice.name);
    // Not Click, which a screen reader's or another program's pick does not raise.
    choice.button.Checked(weakly(*this, [kind, id](AudioDevicesButton& self) {
        self.devices_->choose(kind, id);
    }));
    return choice;
}

void AudioDevicesButton::focusChosen(const Choices& choices) {
    for (const auto& choice : choices.shown)
        if (choice.button.IsEnabled() && choice.button.IsChecked().Value())
            choice.button.Focus(xaml::FocusState::Programmatic);
}

}  // namespace

std::shared_ptr<View> audioDevicesButton(
    std::shared_ptr<kannu::win::AudioDevicesModel> devices,
    std::shared_ptr<kannu::win::CallChoicesModel> choices) {
    auto view = std::make_shared<AudioDevicesButton>(std::move(devices), std::move(choices));
    view->build();
    return view;
}

void showReplacedDevices(const controls::TextBlock& line,
                         const std::shared_ptr<AudioDevicesModel>& devices, bool isHere) {
    const auto replaced =
        isHere && devices ? texts::replacedDevices(*devices) : winrt::hstring();
    line.Visibility(visible(!replaced.empty()));
    if (line.Text() == replaced) return;
    line.Text(replaced);
    if (!replaced.empty()) announce(line);
}

}  // namespace kannu::app
