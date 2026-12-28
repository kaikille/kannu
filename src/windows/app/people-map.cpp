#include "pch.h"

#include <cmath>
#include <set>

#include "texts.h"
#include "ui.h"
#include "views.h"

namespace kannu::app {

namespace {

namespace input = winrt::Microsoft::UI::Input;
namespace shapes = winrt::Microsoft::UI::Xaml::Shapes;
namespace xinput = winrt::Microsoft::UI::Xaml::Input;
using kannu::win::LocationMapModel;
using kannu::win::MapGround;
using kannu::win::MapImage;
using kannu::win::RowChange;
using Automation = xaml::Automation::AutomationProperties;

constexpr double markSide = 16;
// Around the mark too, so that a finger finds it.
constexpr double markReach = 32;
constexpr double maxNameWidth = 160;

// A person's mark, with the name under it.
struct Mark {
    // As wide as the widest name, with the mark in the middle of its top.
    controls::Grid root;
    controls::TextBlock name{nullptr};
    MapPlace::Coordinate place;
    std::int64_t accuracy = 0;
};

// The map with the people on it. MapGround says where everything lies; what reaches it from the
// pointer and the keyboard is here.
class DrawnMap final : public PeopleMap, public std::enable_shared_from_this<DrawnMap> {
public:
    DrawnMap(std::shared_ptr<LocationMapModel> model, std::function<void(const std::string&)> pick)
        : model_(std::move(model)), ground_(model_->ground()), pick_(std::move(pick)) {}
    ~DrawnMap() override {
        // It belongs to the window, which can outlive this.
        if (const auto root = shownRoot_.get()) root.Changed(scaleChanged_);
    }

    void build();
    xaml::UIElement element() const override { return root_; }
    void setPicked(const std::string& accountId) override;
    bool focus() override {
        return ground_.isPlaced() && root_.Focus(xaml::FocusState::Programmatic);
    }

private:
    struct Tile {
        std::shared_ptr<const MapImage> image;
        controls::Image shown;
    };

    void buildButtons();
    void buildCredit();
    void buildScale();
    void followPointer();
    void followTouch();
    void followKeys();
    void followScale();
    void render();
    void renderFailing();
    void syncPeople();
    Mark makeMark(const std::string& accountId);
    void draw();
    void place();
    // A place that lies on a whole pixel of the screen, where nothing is blurred.
    double snapped(double at) const { return std::round(at * scale_) / scale_; }

    std::shared_ptr<LocationMapModel> model_;
    MapGround& ground_;
    const std::function<void(const std::string&)> pick_;
    controls::UserControl root_;
    controls::Grid frame_;
    controls::Grid map_;
    controls::Canvas pictures_;
    controls::Canvas people_;
    std::map<MapPicture, Tile> tiles_;
    std::map<std::string, Mark> marks_;
    std::string pickedId_;
    // How accurate the picked person's position is.
    shapes::Ellipse circle_;
    controls::Border failing_;
    controls::Button closer_;
    controls::Button farther_;
    controls::Button everyone_;
    controls::TextBlock scaleText_{nullptr};
    controls::Border scaleBar_;
    controls::TextBlock empty_{nullptr};
    controls::ProgressRing loading_{nullptr};
    winrt::weak_ref<xaml::XamlRoot> shownRoot_;
    winrt::event_token scaleChanged_;
    // Pixels of the screen for each of the view's.
    double scale_ = 1;
    Connection changed_;
    Connection peopleChanged_;
    Connection placeChanged_;
    Connection drawnChanged_;
    Connection picturesChanged_;
};

void DrawnMap::build() {
    map_.Style(style(L"KannuMapStyle"));
    map_.Children().Append(pictures_);
    circle_.Style(style(L"KannuMapCircleStyle"));
    circle_.Visibility(visible(false));
    people_.Children().Append(circle_);
    map_.Children().Append(people_);
    failing_.Style(style(L"KannuMapPaperStyle"));
    failing_.Padding(xaml::ThicknessHelper::FromUniformLength(6));
    failing_.Margin(xaml::ThicknessHelper::FromLengths(8, 8, 60, 8));
    failing_.HorizontalAlignment(xaml::HorizontalAlignment::Left);
    failing_.VerticalAlignment(xaml::VerticalAlignment::Top);
    auto problem = label(L"The map did not load. Kannu goes on trying.");
    problem.TextWrapping(xaml::TextWrapping::Wrap);
    failing_.Child(problem);
    map_.Children().Append(failing_);
    buildButtons();
    buildScale();
    buildCredit();
    frame_.Children().Append(map_);

    empty_ = label(L"");
    empty_.TextWrapping(xaml::TextWrapping::Wrap);
    empty_.TextAlignment(xaml::TextAlignment::Center);
    empty_.HorizontalAlignment(xaml::HorizontalAlignment::Center);
    empty_.VerticalAlignment(xaml::VerticalAlignment::Center);
    empty_.Margin(xaml::ThicknessHelper::FromUniformLength(12));
    frame_.Children().Append(empty_);
    loading_ = ring();
    loading_.HorizontalAlignment(xaml::HorizontalAlignment::Center);
    loading_.VerticalAlignment(xaml::VerticalAlignment::Center);
    frame_.Children().Append(loading_);

    root_.Content(frame_);
    root_.UseSystemFocusVisuals(true);
    root_.HorizontalContentAlignment(xaml::HorizontalAlignment::Stretch);
    root_.VerticalContentAlignment(xaml::VerticalAlignment::Stretch);
    Automation::SetName(root_, L"Map");
    Automation::SetHelpText(
        root_, L"Plus and minus zoom, the arrow keys move the map and 0 shows everyone.");
    frame_.SizeChanged([weak = weak_from_this()](auto&&, xaml::SizeChangedEventArgs const& args) {
        const auto self = weak.lock();
        if (!self) return;
        // The pictures at the edge reach past the view.
        xaml::Media::RectangleGeometry clip;
        clip.Rect({0, 0, args.NewSize().Width, args.NewSize().Height});
        self->frame_.Clip(clip);
        self->ground_.setViewSize({args.NewSize().Width, args.NewSize().Height});
        self->place();
    });
    followPointer();
    followTouch();
    followKeys();
    followScale();

    changed_ = Connection(model_, model_->changed,
                          weakly(*this, [](DrawnMap& self) { self.render(); }));
    peopleChanged_ = Connection(model_, model_->people().changed,
                                [weak = weak_from_this()](const RowChange&) {
                                    if (const auto self = weak.lock()) self->syncPeople();
                                });
    placeChanged_ = Connection(model_, ground_.placeChanged,
                               weakly(*this, [](DrawnMap& self) { self.place(); }));
    drawnChanged_ = Connection(model_, ground_.drawnChanged,
                               weakly(*this, [](DrawnMap& self) { self.draw(); }));
    if (const auto& pictures = ground_.pictures())
        picturesChanged_ = Connection(pictures, pictures->changed,
                                      weakly(*this, [](DrawnMap& self) { self.renderFailing(); }));
    syncPeople();
    render();
    renderFailing();
    draw();
}

void DrawnMap::buildButtons() {
    controls::Border plate;
    plate.Style(style(L"KannuOnScreenStyle"));
    plate.HorizontalAlignment(xaml::HorizontalAlignment::Right);
    plate.VerticalAlignment(xaml::VerticalAlignment::Top);
    plate.Margin(xaml::ThicknessHelper::FromUniformLength(8));
    plate.SizeChanged([weak = weak_from_this()](auto&&, xaml::SizeChangedEventArgs const& args) {
        if (const auto self = weak.lock()) self->ground_.setButtonsWidth(args.NewSize().Width + 8);
    });
    controls::StackPanel buttons;
    buttons.Spacing(4);
    const auto add = [&](const controls::Button& button, const wchar_t* glyph,
                         const wchar_t* name, void (MapGround::*act)()) {
        showIcon(button, glyph, false, name);
        button.Click(weakly(*this, [act](DrawnMap& self) { (self.ground_.*act)(); }));
        buttons.Children().Append(button);
    };
    add(closer_, L"\xE8A3", L"Closer", &MapGround::zoomIn);
    add(farther_, L"\xE71F", L"Farther", &MapGround::zoomOut);
    add(everyone_, L"\xE9A6", L"Show everyone", &MapGround::fit);
    plate.Child(buttons);
    // Two quick presses of a button are no double tap on the map.
    plate.DoubleTapped([](auto&&, xinput::DoubleTappedRoutedEventArgs const& args) {
        args.Handled(true);
    });
    map_.Children().Append(plate);
}

// OpenStreetMap asks for its name on the map, always in sight.
void DrawnMap::buildCredit() {
    controls::Border plate;
    plate.Style(style(L"KannuMapPaperStyle"));
    plate.HorizontalAlignment(xaml::HorizontalAlignment::Right);
    plate.VerticalAlignment(xaml::VerticalAlignment::Bottom);
    controls::StackPanel links;
    const auto add = [&](const wchar_t* text, const wchar_t* address) {
        auto shown = label(L"", L"CaptionTextBlockStyle");
        shown.TextWrapping(xaml::TextWrapping::Wrap);
        xaml::Documents::Hyperlink link;
        link.NavigateUri(winrt::Windows::Foundation::Uri(address));
        xaml::Documents::Run run;
        run.Text(text);
        link.Inlines().Append(run);
        shown.Inlines().Append(link);
        links.Children().Append(shown);
    };
    add(L"\u00A9 OpenStreetMap contributors", L"https://www.openstreetmap.org/copyright");
    add(L"Report a map issue", L"https://www.openstreetmap.org/fixthemap");
    plate.Child(links);
    map_.Children().Append(plate);
}

void DrawnMap::buildScale() {
    controls::StackPanel plate;
    plate.Spacing(2);
    plate.HorizontalAlignment(xaml::HorizontalAlignment::Left);
    plate.VerticalAlignment(xaml::VerticalAlignment::Bottom);
    plate.Margin(xaml::ThicknessHelper::FromUniformLength(8));
    controls::Border paper;
    paper.Style(style(L"KannuMapPaperStyle"));
    paper.HorizontalAlignment(xaml::HorizontalAlignment::Left);
    scaleText_ = label(L"", L"CaptionTextBlockStyle");
    paper.Child(scaleText_);
    plate.Children().Append(paper);
    scaleBar_.Style(style(L"KannuMapScaleStyle"));
    scaleBar_.Height(4);
    scaleBar_.HorizontalAlignment(xaml::HorizontalAlignment::Left);
    plate.Children().Append(scaleBar_);
    map_.Children().Append(plate);
}

void DrawnMap::followPointer() {
    root_.PointerPressed([weak = weak_from_this()](auto&&,
                                                   xinput::PointerRoutedEventArgs const& args) {
        const auto self = weak.lock();
        if (!self || !self->ground_.isPlaced()) return;
        self->root_.Focus(xaml::FocusState::Pointer);
        // Or the window's own scroll view takes the keyboard as the button goes up.
        args.Handled(true);
    });
    root_.DoubleTapped(
        [weak = weak_from_this()](auto&&, xinput::DoubleTappedRoutedEventArgs const& args) {
            const auto self = weak.lock();
            if (!self) return;
            const auto at = args.GetPosition(self->frame_);
            self->ground_.zoomBy(2, {at.X, at.Y});
        });
    root_.PointerWheelChanged([weak = weak_from_this()](
                                  auto&&, xinput::PointerRoutedEventArgs const& args) {
        using winrt::Windows::System::VirtualKeyModifiers;
        const auto self = weak.lock();
        if (!self || !self->ground_.isPlaced()) return;
        const auto point = args.GetCurrentPoint(self->frame_);
        const auto properties = point.Properties();
        const double turned = properties.MouseWheelDelta();
        const bool isControlDown = (args.KeyModifiers() & VirtualKeyModifiers::Control) !=
                                   VirtualKeyModifiers::None;
        const bool isTouchpad =
            args.Pointer().PointerDeviceType() == input::PointerDeviceType::Touchpad;
        // Windows tells of a pinch on a touchpad as of a wheel turned with Ctrl held.
        if (properties.IsHorizontalMouseWheel())
            self->ground_.moveBy({-turned, 0});
        else if (isControlDown || !isTouchpad)
            self->ground_.turnWheel(turned, {point.Position().X, point.Position().Y});
        else
            self->ground_.moveBy({0, turned});
        args.Handled(true);
    });
}

// Fingers on the screen, and a drag with the mouse.
void DrawnMap::followTouch() {
    using Modes = xinput::ManipulationModes;
    root_.ManipulationMode(Modes::Scale | Modes::TranslateX | Modes::TranslateY);
    root_.ManipulationDelta(
        [weak = weak_from_this()](auto&&, xinput::ManipulationDeltaRoutedEventArgs const& args) {
            const auto self = weak.lock();
            if (!self) return;
            const auto position = args.Position();
            const auto delta = args.Delta();
            if (delta.Scale != 1) self->ground_.zoomBy(delta.Scale, {position.X, position.Y});
            self->ground_.moveBy({delta.Translation.X, delta.Translation.Y});
            args.Handled(true);
        });
}

void DrawnMap::followKeys() {
    root_.KeyDown([weak = weak_from_this()](auto&&, xinput::KeyRoutedEventArgs const& args) {
        using winrt::Windows::System::VirtualKey;
        const auto self = weak.lock();
        if (!self || !self->ground_.isPlaced()) return;
        switch (args.Key()) {
        case VirtualKey::Left:
            self->ground_.step(-1, 0);
            break;
        case VirtualKey::Right:
            self->ground_.step(1, 0);
            break;
        case VirtualKey::Up:
            self->ground_.step(0, -1);
            break;
        case VirtualKey::Down:
            self->ground_.step(0, 1);
            break;
        default:
            return;
        }
        args.Handled(true);
    });
    // By what is written, since the keys for it differ from one layout to the next.
    root_.CharacterReceived([weak = weak_from_this()](
                                auto&&, xinput::CharacterReceivedRoutedEventArgs const& args) {
        const auto self = weak.lock();
        if (!self || !self->ground_.isPlaced()) return;
        switch (args.Character()) {
        case L'+':
        case L'=':
            self->ground_.zoomIn();
            break;
        case L'-':
            self->ground_.zoomOut();
            break;
        case L'0':
            self->ground_.fit();
            break;
        default:
            return;
        }
        args.Handled(true);
    });
}

// The display's scale, which changes as the window goes to another display.
void DrawnMap::followScale() {
    root_.Loaded(weakly(*this, [](DrawnMap& self) {
        const auto root = self.root_.XamlRoot();
        if (!root) return;
        const auto take = [](DrawnMap& map) {
            const auto shown = map.root_.XamlRoot();
            if (!shown || map.scale_ == shown.RasterizationScale()) return;
            map.scale_ = shown.RasterizationScale();
            map.place();
            map.draw();
        };
        if (!self.shownRoot_.get()) {
            self.shownRoot_ = root;
            self.scaleChanged_ = root.Changed(weakly(self, take));
        }
        take(self);
    }));
}

void DrawnMap::render() {
    const bool isPlaced = ground_.isPlaced();
    map_.Visibility(visible(isPlaced));
    root_.IsTabStop(isPlaced);
    loading_.Visibility(visible(!model_->isLoaded()));
    empty_.Visibility(visible(model_->isLoaded() && !isPlaced));
    empty_.Text(model_->sharingCount() == 0 ? L"Nobody shares their location with this chat now. "
                                              L"Sharing starts on a phone."
                                            : L"No position has come yet.");
}

void DrawnMap::renderFailing() {
    const auto& pictures = ground_.pictures();
    failing_.Visibility(visible(pictures && pictures->isFailing()));
}

Mark DrawnMap::makeMark(const std::string& accountId) {
    Mark mark;
    mark.root.Width(maxNameWidth);
    controls::Border reach;
    reach.Width(markReach);
    reach.Height(markReach);
    reach.HorizontalAlignment(xaml::HorizontalAlignment::Center);
    reach.VerticalAlignment(xaml::VerticalAlignment::Top);
    // Without a ground of its own the pointer would go through it.
    reach.Background(xaml::Media::SolidColorBrush(winrt::Microsoft::UI::Colors::Transparent()));
    shapes::Ellipse dot;
    dot.Style(style(L"KannuMapMarkStyle"));
    dot.Width(markSide);
    dot.Height(markSide);
    reach.Child(dot);
    mark.root.Children().Append(reach);

    controls::Border paper;
    paper.Style(style(L"KannuMapPaperStyle"));
    paper.HorizontalAlignment(xaml::HorizontalAlignment::Center);
    paper.VerticalAlignment(xaml::VerticalAlignment::Top);
    paper.Margin(xaml::ThicknessHelper::FromLengths(0, (markReach + markSide) / 2 + 2, 0, 0));
    mark.name = label(L"");
    mark.name.TextWrapping(xaml::TextWrapping::NoWrap);
    mark.name.TextTrimming(xaml::TextTrimming::CharacterEllipsis);
    // The list below says the same to a screen reader.
    Automation::SetAccessibilityView(mark.name, xaml::Automation::Peers::AccessibilityView::Raw);
    paper.Child(mark.name);
    mark.root.Children().Append(paper);
    for (const auto& part : {reach, paper})
        part.Tapped(weakly(*this, [accountId](DrawnMap& self) { self.pick_(accountId); }));
    return mark;
}

void DrawnMap::syncPeople() {
    std::set<std::string> shown;
    for (const auto& person : model_->people().rows()) {
        if (!person.position) continue;
        shown.insert(person.accountId);
        auto found = marks_.find(person.accountId);
        if (found == marks_.end()) {
            found = marks_.emplace(person.accountId, makeMark(person.accountId)).first;
            people_.Children().Append(found->second.root);
        }
        auto& mark = found->second;
        mark.name.Text(texts::onTheMap(person));
        mark.place = {person.position->latitude, person.position->longitude};
        mark.accuracy = person.position->accuracy;
    }
    for (auto each = marks_.begin(); each != marks_.end();) {
        if (shown.contains(each->first)) {
            ++each;
            continue;
        }
        uint32_t index = 0;
        if (people_.Children().IndexOf(each->second.root, index))
            people_.Children().RemoveAt(index);
        each = marks_.erase(each);
    }
    setPicked(pickedId_);
}

void DrawnMap::setPicked(const std::string& accountId) {
    pickedId_ = accountId;
    for (const auto& [id, mark] : marks_) {
        const bool isPicked = id == pickedId_;
        mark.name.Style(style(isPicked ? L"BodyStrongTextBlockStyle" : L"BodyTextBlockStyle"));
        controls::Canvas::SetZIndex(mark.root, isPicked ? 1 : 0);
    }
    place();
}

void DrawnMap::place() {
    if (map_.Visibility() != visible(ground_.isPlaced())) render();
    if (!ground_.isPlaced()) return;
    for (const auto& [id, mark] : marks_) {
        const auto at = ground_.at(mark.place);
        controls::Canvas::SetLeft(mark.root, snapped(at.x - maxNameWidth / 2));
        controls::Canvas::SetTop(mark.root, snapped(at.y - markReach / 2));
    }
    const auto picked = marks_.find(pickedId_);
    const double radius =
        picked == marks_.end() || picked->second.accuracy <= 0
            ? 0
            : ground_.length(double(picked->second.accuracy), picked->second.place.latitude);
    circle_.Visibility(visible(radius > 0));
    if (radius > 0) {
        const auto at = ground_.at(picked->second.place);
        circle_.Width(2 * radius);
        circle_.Height(2 * radius);
        controls::Canvas::SetLeft(circle_, at.x - radius);
        controls::Canvas::SetTop(circle_, at.y - radius);
    }
    closer_.IsEnabled(ground_.canZoomIn());
    farther_.IsEnabled(ground_.canZoomOut());
    everyone_.IsEnabled(ground_.isMoved());
    const auto scale = ground_.scale();
    scaleText_.Text(texts::distance(scale.metres));
    scaleBar_.Width(scale.width);
}

void DrawnMap::draw() {
    std::set<MapPicture> drawn;
    int order = 0;
    for (const auto& [picture, rect, image] : ground_.drawn()) {
        drawn.insert(picture);
        auto found = tiles_.find(picture);
        if (found == tiles_.end() || found->second.image != image) {
            xaml::Media::Imaging::WriteableBitmap bitmap(image->width, image->height);
            const auto buffer = bitmap.PixelBuffer();
            std::memcpy(buffer.data(), image->pixels.data(),
                        std::min<std::size_t>(image->pixels.size(), buffer.Capacity()));
            bitmap.Invalidate();
            if (found == tiles_.end()) {
                found = tiles_.emplace(picture, Tile{}).first;
                found->second.shown.Stretch(xaml::Media::Stretch::Fill);
                Automation::SetAccessibilityView(found->second.shown,
                                                 xaml::Automation::Peers::AccessibilityView::Raw);
                pictures_.Children().Append(found->second.shown);
            }
            found->second.image = image;
            found->second.shown.Source(bitmap);
        }
        const auto& shown = found->second.shown;
        // Each side by itself, so that two pictures beside each other leave no gap.
        const double left = snapped(rect.x);
        const double top = snapped(rect.y);
        controls::Canvas::SetLeft(shown, left);
        controls::Canvas::SetTop(shown, top);
        shown.Width(snapped(rect.x + rect.width) - left);
        shown.Height(snapped(rect.y + rect.height) - top);
        controls::Canvas::SetZIndex(shown, order++);
    }
    for (auto each = tiles_.begin(); each != tiles_.end();) {
        if (drawn.contains(each->first)) {
            ++each;
            continue;
        }
        uint32_t index = 0;
        if (pictures_.Children().IndexOf(each->second.shown, index))
            pictures_.Children().RemoveAt(index);
        each = tiles_.erase(each);
    }
}

}  // namespace

std::shared_ptr<PeopleMap> peopleMap(std::shared_ptr<LocationMapModel> model,
                                     std::function<void(const std::string&)> pick) {
    auto view = std::make_shared<DrawnMap>(std::move(model), std::move(pick));
    view->build();
    return view;
}

}  // namespace kannu::app
