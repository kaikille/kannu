#pragma once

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

xaml::Style style(const wchar_t* key);
xaml::Media::Brush brush(const wchar_t* key);
xaml::Visibility visible(bool shown);

controls::TextBlock label(const winrt::hstring& text,
                          const wchar_t* styleKey = L"BodyTextBlockStyle");
// A heading inside a screen.
controls::TextBlock heading(const winrt::hstring& text);
// Wrapped text in the secondary colour, for what explains the rest.
controls::TextBlock note(const winrt::hstring& text);
// A public key on one line, in full in its tooltip.
controls::TextBlock key(const winrt::hstring& npub);
controls::Button button(const winrt::hstring& text, bool accent = false);
controls::ProgressRing ring(double size = 32);
controls::Border card(const xaml::UIElement& content);
// A template whose root is an empty Grid, which the list fills for each row it shows.
xaml::DataTemplate gridTemplate();
// Names a list row by the texts it shows, in order, so that UI Automation, and so a screen
// reader, reads them in place of the id the list holds for the row.
void nameRow(const xaml::DependencyObject& row, std::initializer_list<winrt::hstring> parts);

// Shows a model's error until it is closed.
controls::InfoBar errorBar(std::weak_ptr<kannu::win::ViewModel> model);
void showError(const controls::InfoBar& bar, const kannu::win::ViewModel& model);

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

    std::shared_ptr<void> owner_;
    kannu::win::MemberEntry& entry_;
    controls::StackPanel root_;
    controls::StackPanel members_;
    controls::TextBox reference_;
    controls::Button add_{nullptr};
    controls::TextBlock problem_;
    controls::InfoBar error_{nullptr};
    Connection changed_;
    Connection membersChanged_;
    bool enabled_ = true;
};

}  // namespace kannu::app
