#include "pch.h"

#include "texts.h"
#include "ui.h"
#include "views.h"

namespace kannu::app {

namespace {

using kannu::win::CallChoicesModel;
using kannu::win::MicrophoneModel;
using Automation = xaml::Automation::AutomationProperties;

controls::TextBlock wrapped(const winrt::hstring& text) {
    auto line = caption(text);
    line.TextWrapping(xaml::TextWrapping::Wrap);
    return line;
}

// A slider with what it stands at beside it.
struct LabelledSlider {
    LabelledSlider(const winrt::hstring& name, double from, double to, double step) {
        // Before the value, which is cut to them.
        slider.Minimum(from);
        slider.Maximum(to);
        slider.StepFrequency(step);
        slider.SmallChange(step);
        slider.LargeChange(5 * step);
        slider.IsThumbToolTipEnabled(false);
        Automation::SetName(slider, name);
        // Read with the slider.
        Automation::SetAccessibilityView(value,
                                         xaml::Automation::Peers::AccessibilityView::Raw);
        value.Width(besideIt - 8);
        value.TextAlignment(xaml::TextAlignment::Right);
        value.VerticalAlignment(xaml::VerticalAlignment::Center);
        row.ColumnSpacing(8);
        row.ColumnDefinitions().Append(
            column(xaml::GridLengthHelper::FromValueAndType(1, xaml::GridUnitType::Star)));
        row.ColumnDefinitions().Append(column(xaml::GridLengthHelper::Auto()));
        row.Children().Append(slider);
        controls::Grid::SetColumn(value, 1);
        row.Children().Append(value);
    }

    void show(double at, const winrt::hstring& text) const {
        slider.Value(at);
        value.Text(text);
    }

    // The width of the words and the space before them.
    static constexpr double besideIt = 64;

    controls::Grid row;
    controls::Slider slider;
    controls::TextBlock value{label(L"")};
};

// How loud the microphone is, from everything to the loudest its slider can ask for, and in green
// while the sound goes out.
class LevelBar {
public:
    LevelBar() {
        place_.Height(6);
        place_.Style(style(L"KannuLevelGroundStyle"));
        for (const auto& width : {filled_, rest_}) place_.ColumnDefinitions().Append(width);
        bar_.Style(style(L"KannuLevelStyle"));
        place_.Children().Append(bar_);
        show({});
    }

    const controls::Grid& element() const { return place_; }
    // It keeps its place while there is nothing to show, so that a test moves no button.
    void show(const MicrophoneLevel& level) {
        place_.Opacity(level.loudness ? 1 : 0);
        constexpr double quietest = CallChoices::everything;
        const double part =
            std::clamp((quietest - level.loudness.value_or(CallChoices::everything)) /
                           (quietest - CallChoices::loudest),
                       0.0, 1.0);
        filled_.Width(xaml::GridLengthHelper::FromValueAndType(part, xaml::GridUnitType::Star));
        rest_.Width(xaml::GridLengthHelper::FromValueAndType(1 - part, xaml::GridUnitType::Star));
        if (std::exchange(isSending_, level.isSending) != level.isSending)
            bar_.Style(style(level.isSending ? L"KannuLevelSentStyle" : L"KannuLevelStyle"));
    }

private:
    controls::Grid place_;
    controls::ColumnDefinition filled_;
    controls::ColumnDefinition rest_;
    controls::Border bar_;
    bool isSending_ = false;
};

// When the others hear this person, how the microphone sounds, its test, and the keys for mute and
// deafen, as CallChoiceSwitches.qml on Linux.
class MicrophoneChoices final : public MenuPart,
                                public std::enable_shared_from_this<MicrophoneChoices> {
public:
    explicit MicrophoneChoices(std::shared_ptr<CallChoicesModel> choices)
        : choices_(std::move(choices)) {}

    void build();
    xaml::UIElement element() const override { return panel_; }
    void setOpen(bool isOpen) override { shown_ = isOpen ? choices_->show() : nullptr; }

private:
    // Picks the key for one use.
    struct KeyButton {
        CallChoicesModel::Use use = CallChoicesModel::Use::talk;
        controls::Button button;
        controls::TextBlock text{nullptr};
    };

    controls::CheckBox addBox(const controls::StackPanel& panel, const wchar_t* text,
                              void (CallChoicesModel::*set)(bool));
    void addHeld();
    void addOpen();
    void addTest(const std::shared_ptr<MicrophoneModel>& microphone);
    void addMuteKeys();
    void addKey(const controls::StackPanel& panel, CallChoicesModel::Use use);
    void render();
    void renderTest();

    std::shared_ptr<CallChoicesModel> choices_;
    controls::StackPanel panel_;
    controls::CheckBox pushToTalk_{nullptr};
    // Of push to talk alone.
    controls::StackPanel held_;
    std::vector<KeyButton> keys_;
    LabelledSlider delay_{L"How long the others hear you after you let go of the key, in seconds", 0,
                          std::chrono::duration<double>(CallChoices::maxReleaseDelay).count(), 0.1};
    controls::CheckBox keyDownSound_{nullptr};
    controls::CheckBox keyUpSound_{nullptr};
    // And without it.
    controls::StackPanel open_;
    controls::CheckBox findsSpeech_{nullptr};
    controls::TextBlock whatIsSent_{wrapped(L"")};
    LabelledSlider quietest_{L"How loud a sound has to be to go out, in decibels",
                             -CallChoices::everything, -CallChoices::loudest, 1};
    LevelBar level_;
    controls::CheckBox suppressesNoise_{nullptr};
    controls::Button test_{button(L"")};
    controls::TextBlock testLine_{wrapped(L"")};
    controls::CheckBox muteKeys_{nullptr};
    // While the menu is open.
    std::shared_ptr<void> shown_;
    Connection changed_;
    Connection testChanged_;
    Connection levelChanged_;
};

void MicrophoneChoices::build() {
    panel_.Spacing(4);
    // The key that is being picked does nothing else here, such as close the menu.
    const auto take = [weak = weak_from_this()](auto&&,
                                                xaml::Input::KeyRoutedEventArgs const& args) {
        const auto self = weak.lock();
        if (self && self->choices_->pickingKey()) args.Handled(true);
    };
    panel_.PreviewKeyDown(take);
    panel_.PreviewKeyUp(take);

    pushToTalk_ = addBox(panel_, L"Push to talk", &CallChoicesModel::setPushToTalk);
    for (const auto& part : {held_, open_}) {
        part.Spacing(4);
        panel_.Children().Append(part);
    }
    addHeld();
    addOpen();
    const auto& microphone = choices_->microphone();
    if (microphone) panel_.Children().Append(level_.element());
    suppressesNoise_ =
        addBox(panel_, L"Noise suppression", &CallChoicesModel::setSuppressesNoise);
    if (microphone) addTest(microphone);
    addMuteKeys();
    changed_ = Connection(choices_, choices_->changed,
                          weakly(*this, [](MicrophoneChoices& self) { self.render(); }));
    render();
}

// A box for one choice.
controls::CheckBox MicrophoneChoices::addBox(const controls::StackPanel& panel,
                                             const wchar_t* text,
                                             void (CallChoicesModel::*set)(bool)) {
    controls::CheckBox box;
    box.Content(winrt::box_value(text));
    // Not Click, which a screen reader's or another program's pick does not raise.
    box.Checked(weakly(*this, [set](MicrophoneChoices& self) { (*self.choices_.*set)(true); }));
    box.Unchecked(weakly(*this, [set](MicrophoneChoices& self) { (*self.choices_.*set)(false); }));
    panel.Children().Append(box);
    return box;
}

void MicrophoneChoices::addHeld() {
    addKey(held_, CallChoicesModel::Use::talk);
    auto line = label(L"After you let go, the others hear you for");
    line.TextWrapping(xaml::TextWrapping::Wrap);
    held_.Children().Append(line);
    delay_.slider.ValueChanged(weakly(*this, [](MicrophoneChoices& self) {
        self.choices_->setReleaseDelay(
            std::chrono::milliseconds(std::lround(self.delay_.slider.Value() * 10) * 100));
    }));
    held_.Children().Append(delay_.row);
    keyDownSound_ =
        addBox(held_, L"Sound when the key goes down", &CallChoicesModel::setKeyDownSound);
    keyUpSound_ = addBox(held_, L"Sound when the key comes up", &CallChoicesModel::setKeyUpSound);
}

void MicrophoneChoices::addOpen() {
    findsSpeech_ =
        addBox(open_, L"Find speech automatically", &CallChoicesModel::setFindsSpeech);
    open_.Children().Append(whatIsSent_);
    quietest_.slider.ValueChanged(weakly(*this, [](MicrophoneChoices& self) {
        self.choices_->setQuietest(static_cast<int>(-std::lround(self.quietest_.slider.Value())));
    }));
    open_.Children().Append(quietest_.row);
}

void MicrophoneChoices::addTest(const std::shared_ptr<MicrophoneModel>& microphone) {
    test_.Click(weakly(*this, [](MicrophoneChoices& self) {
        const auto& microphone = self.choices_->microphone();
        if (microphone->test() == MicrophoneModel::Phase::off)
            microphone->startTest();
        else
            microphone->stopTest();
    }));
    panel_.Children().Append(test_);
    // As high as its longest text, so that the button stays where it is as the test goes on.
    auto longest = wrapped(texts::microphoneTest(MicrophoneModel::Phase::off, false, {}, {}));
    longest.Opacity(0);
    Automation::SetAccessibilityView(longest, xaml::Automation::Peers::AccessibilityView::Raw);
    controls::Grid place;
    place.Children().Append(longest);
    place.Children().Append(testLine_);
    place.Margin(xaml::ThicknessHelper::FromLengths(0, 0, 0, 8));
    panel_.Children().Append(place);
    testChanged_ = Connection(microphone, microphone->changed,
                              weakly(*this, [](MicrophoneChoices& self) { self.renderTest(); }));
    levelChanged_ = Connection(microphone, microphone->levelChanged,
                               weakly(*this, [](MicrophoneChoices& self) {
                                   self.level_.show(self.choices_->microphone()->level());
                               }));
    renderTest();
}

void MicrophoneChoices::addMuteKeys() {
    muteKeys_ = addBox(panel_, L"Keys for mute and deafen outside Kannu",
                       &CallChoicesModel::setMuteKeys);
    // Windows would break the line inside a shortcut.
    auto shortcuts =
        wrapped(L"In Kannu's own window:\nCtrl+Shift+M mutes, Ctrl+Shift+D deafens.");
    shortcuts.Margin(xaml::ThicknessHelper::FromLengths(0, 0, 0, 8));
    panel_.Children().Append(shortcuts);
    addKey(panel_, CallChoicesModel::Use::mute);
    addKey(panel_, CallChoicesModel::Use::deafen);
}

void MicrophoneChoices::addKey(const controls::StackPanel& panel, CallChoicesModel::Use use) {
    KeyButton key;
    key.use = use;
    key.text = label(L"");
    // Read with the button's own name.
    Automation::SetAccessibilityView(key.text,
                                     xaml::Automation::Peers::AccessibilityView::Raw);
    key.button.Content(key.text);
    key.button.HorizontalAlignment(xaml::HorizontalAlignment::Stretch);
    key.button.Click(weakly(*this, [use](MicrophoneChoices& self) {
        if (self.choices_->pickingKey() == use)
            self.choices_->stopPickingKey();
        else
            self.choices_->pickKey(use);
    }));
    panel.Children().Append(key.button);
    keys_.push_back(std::move(key));
}

void MicrophoneChoices::render() {
    const bool isHeld = choices_->isPushToTalk();
    const bool hasQuietest = !isHeld && !choices_->findsSpeech();
    pushToTalk_.IsChecked(isHeld);
    held_.Visibility(visible(isHeld));
    delay_.show(std::chrono::duration<double>(choices_->releaseDelay()).count(),
                texts::seconds(choices_->releaseDelay()));
    keyDownSound_.IsChecked(choices_->hasKeyDownSound());
    keyUpSound_.IsChecked(choices_->hasKeyUpSound());
    open_.Visibility(visible(!isHeld));
    findsSpeech_.IsChecked(choices_->findsSpeech());
    whatIsSent_.Text(texts::whatIsSent(*choices_));
    quietest_.row.Visibility(visible(hasQuietest));
    quietest_.show(-choices_->quietest(), texts::decibels(-choices_->quietest()));
    // Under the slider, from one end of its scale to the other.
    level_.element().Margin(xaml::ThicknessHelper::FromLengths(
        10, 0, hasQuietest ? 10 + LabelledSlider::besideIt : 10, 4));
    suppressesNoise_.IsChecked(choices_->suppressesNoise());
    muteKeys_.IsChecked(choices_->hasMuteKeys());
    for (const auto& key : keys_) {
        const bool isShown =
            key.use == CallChoicesModel::Use::talk ? isHeld : choices_->hasMuteKeys();
        key.button.Visibility(visible(isShown));
        const auto text = texts::talkKeyChoice(*choices_, key.use);
        if (key.text.Text() == text) continue;
        key.text.Text(text);
        Automation::SetName(key.button, text);
        // Said as a key is asked for and once it is picked.
        if (shown_ && isShown) announce(key.text);
    }
}

void MicrophoneChoices::renderTest() {
    const auto& microphone = *choices_->microphone();
    test_.Content(winrt::box_value(microphone.test() == MicrophoneModel::Phase::off
                                       ? L"Test the microphone"
                                       : L"Stop the test"));
    const auto line = texts::microphoneTest(microphone.test(), microphone.isSilent(),
                                            microphone.error(), microphone.errorDetail());
    if (testLine_.Text() == line) return;
    testLine_.Text(line);
    if (shown_) announce(testLine_);
}

}  // namespace

std::shared_ptr<MenuPart> microphoneChoices(
    std::shared_ptr<kannu::win::CallChoicesModel> choices) {
    auto view = std::make_shared<MicrophoneChoices>(std::move(choices));
    view->build();
    return view;
}

}  // namespace kannu::app
