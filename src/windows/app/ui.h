#pragma once

#include "kannu/win/call_choices_model.h"
#include "kannu/win/group_models.h"
#include "kannu/win/view_model.h"

namespace kannu::app {

namespace xaml = winrt::Microsoft::UI::Xaml;
namespace controls = winrt::Microsoft::UI::Xaml::Controls;

// Keeps a slot connected to a model's signal, and the model alive, until it goes away.
class Connection {
public:
    Connection() = default;
    template <typename... Args>
    Connection(std::shared_ptr<void> owner, kannu::win::Signal<Args...>& signal,
               std::type_identity_t<std::function<void(Args...)>> slot) {
        const auto id = signal.connect(std::move(slot));
        undo_ = [owner = std::move(owner), &signal, id] { signal.disconnect(id); };
    }
    ~Connection() {
        if (undo_) undo_();
    }
    Connection(Connection&& other) noexcept : undo_(std::exchange(other.undo_, nullptr)) {}
    Connection& operator=(Connection&& other) noexcept {
        if (this != &other) {
            if (undo_) undo_();
            undo_ = std::exchange(other.undo_, nullptr);
        }
        return *this;
    }

private:
    std::function<void()> undo_;
};

// A handler that runs only while the object it belongs to is there, whatever it is called with.
template <typename Owner, typename Body>
auto weakly(Owner& owner, Body body) {
    return [weak = owner.weak_from_this(), body = std::move(body)](auto&&...) {
        if (auto self = weak.lock()) body(*self);
    };
}

// Gives a new window Kannu's icon, its size and the least it can be made, both at the scale of its
// display, and the title bar of Windows' theme. It opens in the middle of the display that another
// window is on, or without one where Windows puts it.
HWND prepareWindow(const xaml::Window& window, SIZE size, SIZE least, HWND beside = nullptr);
xaml::Style style(const wchar_t* key);
xaml::Visibility visible(bool shown);

controls::TextBlock label(const winrt::hstring& text,
                          const wchar_t* styleKey = L"BodyTextBlockStyle");
// A heading inside a screen.
controls::TextBlock heading(const winrt::hstring& text);
// Wrapped text in the secondary colour, for what explains the rest.
controls::TextBlock note(const winrt::hstring& text);
// The same in red, for what went wrong.
controls::TextBlock warning(const winrt::hstring& text);
// Small text in the secondary colour.
controls::TextBlock caption(const winrt::hstring& text);
// A public key on one line, in full in its tooltip.
controls::TextBlock key(const winrt::hstring& npub);
// Whether the keyboard is on an element or on something in it.
bool hasFocus(const xaml::UIElement& element);
// Has a screen reader read a text aloud, now or once it shows, or what is said in its place.
void announce(const controls::TextBlock& text, const winrt::hstring& said = {});
// Keeps the window out of screenshots, recordings and shared screens while something secret is in
// it. Called before the secret shows, and with false once it is taken out, after which the window
// stays out until it has been drawn without it.
void hideFromCapture(const xaml::XamlRoot& root, bool isHidden);
// A secret in the form that WinUI and the clipboard take, wiped as it goes.
class WideSecret {
public:
    explicit WideSecret(std::string_view secret);
    ~WideSecret() { SecureZeroMemory(text_.data(), text_.size() * sizeof(wchar_t)); }
    WideSecret(const WideSecret&) = delete;
    WideSecret& operator=(const WideSecret&) = delete;

    const wchar_t* c_str() const { return text_.c_str(); }

private:
    std::wstring text_;
};
enum class CopiedText { shared, secret, secretKey };
// Copies a text, which stays on the clipboard after Kannu has closed. All but a shared one stay out
// of Windows' clipboard history and off the person's other devices. False, with problem shown, when
// another program would not let go of the clipboard.
bool copy(const wchar_t* text, CopiedText kind, const controls::TextBlock& problem);
// Whether the clipboard still holds what copy put there as a secret key.
bool isSecretKeyOnClipboard();
controls::Button button(const winrt::hstring& text, bool accent = false);
// Makes a button show a picture of Segoe Fluent Icons, in red when it warns, and gives it a
// tooltip and a name for a screen reader, the same unless name says otherwise.
void showIcon(const controls::Primitives::ButtonBase& button, const wchar_t* glyph, bool warns,
              const winrt::hstring& tip, const winrt::hstring& name = {});
// Mute and deafen, as they stand, for the controls of a room of either kind and beside Join.
class MuteButtons {
public:
    MuteButtons(std::function<void()> switchMute, std::function<void()> switchDeafen);

    void addTo(const controls::StackPanel& row) const;
    void show(bool isMuted, bool isDeafened) const;

private:
    controls::Button mute_;
    controls::Button deafen_;
};
// Three upright bars while somebody speaks, whose place stays while nobody does. A screen reader
// finds them under name, and is not told that they come and go.
class SpeakingMark {
public:
    explicit SpeakingMark(const winrt::hstring& name);

    const controls::Grid& element() const { return place_; }
    void show(bool isSpeaking) const { mark_.Visibility(visible(isSpeaking)); }

private:
    controls::Grid place_;
    controls::Grid mark_;
};
// A name with the mark right after it, which cuts off a long name.
controls::Grid nameWithMark(const controls::TextBlock& name, const SpeakingMark& mark);
// How loud somebody is played on this device, with a button back to the normal volume.
class VolumeSlider {
public:
    // Calls pick with each percent the person sets, all through a drag.
    explicit VolumeSlider(std::function<void(int)> pick);

    // Puts it at the end of a person's row, or under the rest where the row is narrow.
    void addTo(const controls::Grid& row, int32_t column) const;
    // Takes the percent that was picked last: an older one would move the slider back.
    void show(int percent, const winrt::hstring& person) const;

private:
    controls::Grid place_;
    controls::Slider slider_;
    controls::Button percent_;
};
// Says whether the others hear the person at this device while push to talk is on. It stays as
// high as its longest text, since it changes with each press of the key.
class TalkingLine {
public:
    TalkingLine();

    const controls::Grid& element() const { return place_; }
    // Hidden outside the room and without choices.
    void show(const kannu::win::CallChoicesModel* choices, bool isHere, Talking talking,
              bool isMuted, bool isDeafened) const;

private:
    controls::Grid place_;
    controls::TextBlock text_{nullptr};
    controls::TextBlock longest_{nullptr};
};
controls::ProgressRing ring(double size = 32);
controls::Border card(const xaml::UIElement& content);
controls::ColumnDefinition column(xaml::GridLength width);
// A room's title with its buttons beside it, or under it where they would cut it.
controls::Grid titleRow(const winrt::hstring& title,
                        std::initializer_list<xaml::FrameworkElement> buttons);
// A template whose root is an empty Grid, which the list fills for each row it shows.
xaml::DataTemplate gridTemplate();
// Names a list row by the texts it shows, in order, so that UI Automation, and so a screen
// reader, reads them in place of the id the list holds for the row.
void nameRow(const xaml::DependencyObject& row, std::initializer_list<winrt::hstring> parts);

// Shows a model's error until it is closed.
controls::InfoBar errorBar(std::weak_ptr<kannu::win::ViewModel> model);
void showError(const controls::InfoBar& bar, const kannu::win::ViewModel& model,
               bool isAboutThis = true);

// A field whose text a model holds. What is typed reaches the model only with TextChanged, which
// comes after the text shows, so the field is written to only when the model changed the text
// itself, and never over what was typed meanwhile.
class TypedText {
public:
    explicit TypedText(controls::TextBox field) : field_(std::move(field)) {}

    // What the field holds now, for the model. The field ends its lines with \r.
    const std::string& take() {
        taken_ = winrt::to_string(field_.Text());
        std::ranges::replace(taken_, '\r', '\n');
        return taken_;
    }
    void show(const std::string& text) {
        if (text == taken_) return;
        taken_ = text;
        field_.Text(winrt::to_hstring(text));
    }

private:
    controls::TextBox field_;
    std::string taken_;
};

// The accounts a group could not add, as NotAddedSection.qml on Linux.
void showNotAdded(const controls::StackPanel& panel,
                  const std::vector<kannu::win::NotAdded>& notAdded);

// The people a new group or an invitation names, as MemberEntrySection.qml on Linux.
class MemberSection : public std::enable_shared_from_this<MemberSection> {
public:
    static std::shared_ptr<MemberSection> make(std::shared_ptr<void> owner,
                                               kannu::win::MemberEntry& entry);

    const controls::StackPanel& element() const { return root_; }
    void setEnabled(bool enabled);

private:
    MemberSection(std::shared_ptr<void> owner, kannu::win::MemberEntry& entry);
    void build();
    void render();
    void add();

    std::shared_ptr<void> owner_;
    kannu::win::MemberEntry& entry_;
    controls::StackPanel root_;
    controls::StackPanel members_;
    controls::TextBox reference_;
    TypedText typed_{reference_};
    controls::Button add_{nullptr};
    controls::TextBlock problem_{nullptr};
    controls::InfoBar error_{nullptr};
    Connection changed_;
    Connection membersChanged_;
    bool enabled_ = true;
};

}  // namespace kannu::app
