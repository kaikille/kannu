#include "pch.h"

#include <inspectable.h>
#include <winrt/Microsoft.UI.Input.InputCursor.Interop.h>

#include <array>

#include "kannu/picture_zoom.h"
#include "texts.h"
#include "ui.h"
#include "views.h"

namespace kannu::app {

namespace {

namespace input = winrt::Microsoft::UI::Input;
namespace xinput = winrt::Microsoft::UI::Xaml::Input;
using kannu::win::VoiceRoomModel;
using Place = ScreenPlace::Place;
using Automation = xaml::Automation::AutomationProperties;

// WinUI has no cursor that shows nothing.
input::InputCursor emptyCursor() {
    constexpr int side = 32;
    std::array<BYTE, side * side / 8> kept;
    kept.fill(0xFF);
    const std::array<BYTE, side * side / 8> drawn{};
    static const HCURSOR empty = CreateCursor(GetModuleHandleW(nullptr), 0, 0, side, side,
                                              kept.data(), drawn.data());
    const auto cursors =
        winrt::get_activation_factory<input::InputCursor, input::IInputCursorStaticsInterop>();
    input::InputCursor made{nullptr};
    // The arrow stays where this fails.
    static_cast<void>(cursors->CreateFromHCursor(
        empty, reinterpret_cast<input::IInputCursor**>(winrt::put_abi(made))));
    return made;
}

// The screen the person watches, as SharedScreen.qml on Linux. PictureZoom says where the picture
// lies; what reaches it from the pointer and the keyboard is here.
class SharedScreen final : public View, public std::enable_shared_from_this<SharedScreen> {
public:
    SharedScreen(std::shared_ptr<VoiceRoomModel> voice, std::function<void(bool)> stayOnTop)
        : voice_(std::move(voice)), stayOnTop_(std::move(stayOnTop)) {
        voice_->screen().watch();
    }
    ~SharedScreen() override {
        if (sleep_) sleep_.Stop();
        voice_->screen().unwatch();
    }

    void build();
    xaml::UIElement element() const override { return root_; }

private:
    void buildButtons();
    void followPointer();
    void finishDoubleTap();
    void followTouch();
    void followKeys();
    void render();
    void renderButtons();
    void takePicture();
    void placePicture();
    void wake();
    PictureZoom::Point at(const xinput::PointerRoutedEventArgs& args) const {
        const auto point = args.GetCurrentPoint(ground_).Position();
        return {point.X, point.Y};
    }

    std::shared_ptr<VoiceRoomModel> voice_;
    const std::function<void(bool)> stayOnTop_;
    controls::UserControl root_;
    controls::Grid ground_;
    controls::Image image_;
    xaml::Media::Imaging::WriteableBitmap bitmap_{nullptr};
    PictureZoom zoom_;
    controls::TextBlock noPicture_{nullptr};
    controls::Border buttons_;
    controls::Button whole_{nullptr};
    controls::Primitives::ToggleButton onTop_;
    controls::Button apart_;
    controls::Button full_;
    std::optional<Place> shown_;
    const input::InputCursor emptyCursor_ = emptyCursor();
    winrt::Microsoft::UI::Dispatching::DispatcherQueueTimer sleep_{nullptr};
    // Whether the buttons show: for a moment after the pointer or a key was used, and as long as
    // the keyboard is on one.
    bool isAwake_ = false;
    PictureZoom::Point pointer_{-1, -1};
    bool isMoved_ = false;
    bool isPressed_ = false;
    bool isDoubleTapped_ = false;
    Connection changed_;
    Connection pictureChanged_;
};

void SharedScreen::build() {
    ground_.Style(style(L"KannuScreenStyle"));
    controls::Canvas canvas;
    image_.Stretch(xaml::Media::Stretch::Fill);
    canvas.Children().Append(image_);
    ground_.Children().Append(canvas);
    noPicture_ = label(L"No picture comes right now.", L"KannuOnScreenTextStyle");
    noPicture_.TextWrapping(xaml::TextWrapping::Wrap);
    noPicture_.TextAlignment(xaml::TextAlignment::Center);
    noPicture_.HorizontalAlignment(xaml::HorizontalAlignment::Center);
    noPicture_.VerticalAlignment(xaml::VerticalAlignment::Center);
    noPicture_.Margin(xaml::ThicknessHelper::FromUniformLength(12));
    ground_.Children().Append(noPicture_);
    buildButtons();
    ground_.Children().Append(buttons_);

    root_.Content(ground_);
    root_.IsTabStop(true);
    root_.UseSystemFocusVisuals(true);
    root_.HorizontalContentAlignment(xaml::HorizontalAlignment::Stretch);
    root_.VerticalContentAlignment(xaml::VerticalAlignment::Stretch);
    Automation::SetHelpText(
        root_, L"Plus and minus zoom, the arrow keys move the picture and 0 shows all of it.");
    ground_.SizeChanged([weak = weak_from_this()](auto&&, xaml::SizeChangedEventArgs const& args) {
        const auto self = weak.lock();
        if (!self) return;
        // A zoomed picture reaches past the view.
        xaml::Media::RectangleGeometry clip;
        clip.Rect({0, 0, args.NewSize().Width, args.NewSize().Height});
        self->ground_.Clip(clip);
        self->zoom_.setViewSize({args.NewSize().Width, args.NewSize().Height});
        self->placePicture();
    });

    sleep_ =
        winrt::Microsoft::UI::Dispatching::DispatcherQueue::GetForCurrentThread().CreateTimer();
    sleep_.Interval(std::chrono::seconds(3));
    sleep_.IsRepeating(false);
    sleep_.Tick(weakly(*this, [](SharedScreen& self) {
        self.isAwake_ = false;
        self.renderButtons();
    }));
    followPointer();
    followTouch();
    followKeys();
    changed_ = Connection(voice_, voice_->changed,
                          weakly(*this, [](SharedScreen& self) { self.render(); }));
    pictureChanged_ = Connection(voice_, voice_->screen().pictureChanged,
                                 weakly(*this, [](SharedScreen& self) { self.takePicture(); }));
    takePicture();
    render();
}

void SharedScreen::buildButtons() {
    buttons_.Style(style(L"KannuOnScreenStyle"));
    buttons_.HorizontalAlignment(xaml::HorizontalAlignment::Right);
    buttons_.VerticalAlignment(xaml::VerticalAlignment::Top);
    buttons_.Margin(xaml::ThicknessHelper::FromUniformLength(8));
    controls::StackPanel row;
    row.Orientation(controls::Orientation::Horizontal);
    row.Spacing(4);
    buttons_.Child(row);

    whole_ = button(L"Whole picture");
    whole_.Click(weakly(*this, [](SharedScreen& self) {
        // The button hides, and the keyboard would go with it.
        self.root_.Focus(xaml::FocusState::Programmatic);
        self.zoom_.showWhole();
        self.placePicture();
    }));
    row.Children().Append(whole_);
    showIcon(onTop_, L"\xE718", false, L"Stay on top of other windows");
    onTop_.Checked(weakly(*this, [](SharedScreen& self) { self.stayOnTop_(true); }));
    onTop_.Unchecked(weakly(*this, [](SharedScreen& self) { self.stayOnTop_(false); }));
    row.Children().Append(onTop_);
    apart_.Click(weakly(*this, [](SharedScreen& self) {
        if (self.voice_->screenPlace() == Place::room)
            self.voice_->showScreenInOwnWindow();
        else
            self.voice_->showScreenInRoom();
    }));
    row.Children().Append(apart_);
    full_.Click(weakly(*this, [](SharedScreen& self) {
        // The keyboard would hold the buttons on the full screen.
        self.root_.Focus(xaml::FocusState::Programmatic);
        self.voice_->switchFullScreen();
    }));
    row.Children().Append(full_);
    // Two quick presses of a button are no double tap on the picture.
    buttons_.DoubleTapped([](auto&&, xinput::DoubleTappedRoutedEventArgs const& args) {
        args.Handled(true);
    });
    buttons_.LostFocus(weakly(*this, [](SharedScreen& self) { self.renderButtons(); }));
}

void SharedScreen::followPointer() {
    root_.PointerMoved([weak = weak_from_this()](auto&&,
                                                 xinput::PointerRoutedEventArgs const& args) {
        const auto self = weak.lock();
        if (!self) return;
        // Also comes as what lies under a pointer that rests changes.
        const auto now = self->at(args);
        if (std::exchange(self->pointer_, now) == now) return;
        self->wake();
    });
    root_.PointerPressed(weakly(*this, [](SharedScreen& self) {
        self.isPressed_ = true;
        self.isDoubleTapped_ = false;
        self.root_.Focus(xaml::FocusState::Pointer);
    }));
    // Comes as the second press goes down. The pressed window comes to the front as the button goes
    // up, over a full screen that opened meanwhile.
    root_.DoubleTapped(weakly(*this, [](SharedScreen& self) {
        self.isDoubleTapped_ = true;
        self.finishDoubleTap();
    }));
    root_.PointerReleased(weakly(*this, [](SharedScreen& self) {
        self.isPressed_ = false;
        self.finishDoubleTap();
    }));
    root_.PointerWheelChanged([weak = weak_from_this()](
                                  auto&&, xinput::PointerRoutedEventArgs const& args) {
        using winrt::Windows::System::VirtualKeyModifiers;
        const auto self = weak.lock();
        if (!self) return;
        self->wake();
        const auto properties = args.GetCurrentPoint(self->ground_).Properties();
        const int turned = properties.MouseWheelDelta();
        const bool isControlDown = (args.KeyModifiers() & VirtualKeyModifiers::Control) !=
                                   VirtualKeyModifiers::None;
        const bool isTouchpad =
            args.Pointer().PointerDeviceType() == input::PointerDeviceType::Touchpad;
        // Windows tells of a pinch on a touchpad as of a wheel turned with Ctrl held.
        if (!properties.IsHorizontalMouseWheel() && (isControlDown || !isTouchpad)) {
            self->zoom_.turnWheel(turned, self->at(args));
        } else if (!self->zoom_.isZoomed()) {
            // For the view around this one, which scrolls.
            return;
        } else if (properties.IsHorizontalMouseWheel()) {
            self->zoom_.moveBy({-double(turned), 0});
        } else {
            self->zoom_.moveBy({0, double(turned)});
        }
        self->placePicture();
        args.Handled(true);
    });
}

void SharedScreen::finishDoubleTap() {
    if (isPressed_ || !std::exchange(isDoubleTapped_, false)) return;
    root_.DispatcherQueue().TryEnqueue(
        weakly(*this, [](SharedScreen& self) { self.voice_->switchFullScreen(); }));
}

// Fingers on the screen, and a drag with the mouse.
void SharedScreen::followTouch() {
    root_.ManipulationStarted(weakly(*this, [](SharedScreen& self) { self.isMoved_ = true; }));
    root_.ManipulationDelta(
        [weak = weak_from_this()](auto&&, xinput::ManipulationDeltaRoutedEventArgs const& args) {
            const auto self = weak.lock();
            if (!self) return;
            self->wake();
            const auto position = args.Position();
            const auto delta = args.Delta();
            if (delta.Scale != 1) self->zoom_.zoomBy(delta.Scale, {position.X, position.Y});
            if (self->zoom_.isZoomed())
                self->zoom_.moveBy({delta.Translation.X, delta.Translation.Y});
            self->placePicture();
            args.Handled(true);
        });
    root_.ManipulationCompleted(weakly(*this, [](SharedScreen& self) {
        self.isMoved_ = false;
        self.placePicture();
    }));
}

void SharedScreen::followKeys() {
    root_.GotFocus(weakly(*this, [](SharedScreen& self) { self.wake(); }));
    root_.KeyDown([weak = weak_from_this()](auto&&, xinput::KeyRoutedEventArgs const& args) {
        using winrt::Windows::System::VirtualKey;
        const auto self = weak.lock();
        if (!self) return;
        self->wake();
        switch (args.Key()) {
        case VirtualKey::Left:
            self->zoom_.step(-1, 0);
            break;
        case VirtualKey::Right:
            self->zoom_.step(1, 0);
            break;
        case VirtualKey::Up:
            self->zoom_.step(0, -1);
            break;
        case VirtualKey::Down:
            self->zoom_.step(0, 1);
            break;
        default:
            return;
        }
        self->placePicture();
        args.Handled(true);
    });
    // By what is written, since the keys for it differ from one layout to the next.
    root_.CharacterReceived([weak = weak_from_this()](
                                auto&&, xinput::CharacterReceivedRoutedEventArgs const& args) {
        const auto self = weak.lock();
        if (!self) return;
        switch (args.Character()) {
        case L'+':
        case L'=':
            self->zoom_.zoomIn();
            break;
        case L'-':
            self->zoom_.zoomOut();
            break;
        case L'0':
            self->zoom_.showWhole();
            break;
        default:
            return;
        }
        self->placePicture();
        args.Handled(true);
    });
}

void SharedScreen::wake() {
    sleep_.Stop();
    sleep_.Start();
    if (!std::exchange(isAwake_, true)) renderButtons();
}

void SharedScreen::render() {
    Automation::SetName(root_, texts::screenOf(voice_->watched()));
    noPicture_.Visibility(visible(!voice_->isWatchedScreenOn()));
    const auto place = voice_->screenPlace();
    if (std::exchange(shown_, place) == place) return;
    onTop_.Visibility(visible(stayOnTop_ && place == Place::ownWindow));
    apart_.Visibility(visible(place != Place::fullScreen));
    if (place == Place::room)
        showIcon(apart_, L"\xE8A7", false, L"Show in its own window");
    else
        showIcon(apart_, L"\xE90E", false, L"Show in the room");
    if (place == Place::fullScreen)
        showIcon(full_, L"\xE73F", false, L"Leave the full screen (Esc)",
                 L"Leave the full screen");
    else
        showIcon(full_, L"\xE740", false, L"Full screen");
    renderButtons();
}

void SharedScreen::renderButtons() {
    const auto holdsKeyboard = [](const xaml::UIElement& element) {
        return element.FocusState() == xaml::FocusState::Keyboard;
    };
    const bool isShown = isAwake_ || holdsKeyboard(whole_) || holdsKeyboard(onTop_) ||
                         holdsKeyboard(apart_) || holdsKeyboard(full_);
    buttons_.Visibility(visible(isShown));
    const bool hidesPointer = !isShown && shown_ == Place::fullScreen;
    root_.as<xaml::IUIElementProtected>().ProtectedCursor(hidesPointer ? emptyCursor_ : nullptr);
}

void SharedScreen::takePicture() {
    const auto& picture = voice_->screen().picture();
    if (!picture.pixels) {
        image_.Source(nullptr);
        bitmap_ = nullptr;
        zoom_.setPictureSize({});
        placePicture();
        return;
    }
    if (!bitmap_ || bitmap_.PixelWidth() != picture.width ||
        bitmap_.PixelHeight() != picture.height) {
        bitmap_ = xaml::Media::Imaging::WriteableBitmap(picture.width, picture.height);
        image_.Source(bitmap_);
        zoom_.setPictureSize({double(picture.width), double(picture.height)});
        placePicture();
    }
    const auto buffer = bitmap_.PixelBuffer();
    const std::size_t size = std::min<std::size_t>(picture.pixels->size(), buffer.Capacity());
    const auto* from = picture.pixels->data();
    auto* to = buffer.data();
    // The fourth byte of a pixel is unused in the picture, and in the bitmap how opaque it is.
    for (std::size_t i = 0; i + 4 <= size; i += 4) {
        std::uint32_t pixel;
        std::memcpy(&pixel, from + i, 4);
        pixel |= 0xFF000000;
        std::memcpy(to + i, &pixel, 4);
    }
    bitmap_.Invalidate();
}

void SharedScreen::placePicture() {
    const auto& rect = zoom_.pictureRect();
    controls::Canvas::SetLeft(image_, rect.x);
    controls::Canvas::SetTop(image_, rect.y);
    image_.Width(rect.width);
    image_.Height(rect.height);
    const bool isZoomed = zoom_.isZoomed();
    whole_.Visibility(visible(isZoomed));
    if (isMoved_) return;
    // Over a whole picture a finger scrolls the view around it.
    using Modes = xinput::ManipulationModes;
    root_.ManipulationMode(isZoomed ? Modes::Scale | Modes::TranslateX | Modes::TranslateY
                                    : Modes::Scale | Modes::System);
}

}  // namespace

std::shared_ptr<View> sharedScreen(std::shared_ptr<VoiceRoomModel> voice,
                                   std::function<void(bool)> stayOnTop) {
    auto view = std::make_shared<SharedScreen>(std::move(voice), std::move(stayOnTop));
    view->build();
    return view;
}

}  // namespace kannu::app
