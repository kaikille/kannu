#include "pch.h"

#include "texts.h"
#include "ui.h"
#include "views.h"

namespace kannu::app {

namespace {

using winrt::box_value;
using winrt::Windows::Foundation::IInspectable;
using winrt::Windows::Foundation::Collections::IObservableVector;
using kannu::win::LocationMapModel;
using kannu::win::RowChange;

// What the list leaves to the map.
constexpr double leastMapHeight = 120;

controls::RowDefinition row(xaml::GridLength height) {
    controls::RowDefinition definition;
    definition.Height(height);
    return definition;
}

// A sentence with the button that answers it.
controls::Grid sentence(const winrt::hstring& text, const controls::Button& answer) {
    controls::Grid grid;
    grid.Padding(xaml::ThicknessHelper::FromLengths(16, 8, 8, 8));
    grid.ColumnSpacing(8);
    grid.ColumnDefinitions().Append(
        column(xaml::GridLengthHelper::FromValueAndType(1, xaml::GridUnitType::Star)));
    grid.ColumnDefinitions().Append(column(xaml::GridLengthHelper::Auto()));
    auto said = label(text);
    said.TextWrapping(xaml::TextWrapping::Wrap);
    said.VerticalAlignment(xaml::VerticalAlignment::Center);
    grid.Children().Append(said);
    answer.VerticalAlignment(xaml::VerticalAlignment::Center);
    controls::Grid::SetColumn(answer, 1);
    grid.Children().Append(answer);
    return grid;
}

// Who shares their location with a chat, on the map and in a list. This PC shares none.
class ChatMap final : public MapPanel, public std::enable_shared_from_this<ChatMap> {
public:
    ChatMap(std::shared_ptr<LocationMapModel> model, bool isAlone, std::function<void()> close)
        : model_(std::move(model)), isAlone_(isAlone), close_(std::move(close)) {}
    ~ChatMap() override { model_->close(); }

    void build();
    xaml::UIElement element() const override { return root_; }
    void setAlone(bool isAlone) override;

private:
    void buildHeader();
    void buildList();
    void render();
    void renderExplained();
    void sizeList();
    void syncPeople(const RowChange& change);
    controls::Primitives::SelectorItem itemOf(std::size_t person) const;
    void showRow(const controls::Primitives::SelectorItem& item, const MapPerson& person);
    std::string focusedId() const;
    void choose(std::size_t person);
    void pick(const std::string& accountId);
    void selectPicked();

    std::shared_ptr<LocationMapModel> model_;
    bool isAlone_;
    const std::function<void()> close_;
    controls::Grid root_;
    controls::Button back_{nullptr};
    controls::Button closeButton_;
    xaml::Input::KeyboardAccelerator escape_;
    controls::InfoBar error_{nullptr};
    controls::Grid explained_{nullptr};
    std::shared_ptr<PeopleMap> map_;
    controls::Grid sharing_{nullptr};
    controls::TextBlock stopped_{nullptr};
    controls::ListView people_;
    IObservableVector<IInspectable> items_{
        winrt::single_threaded_observable_vector<IInspectable>()};
    // The account of each of them.
    std::vector<std::string> shownIds_;
    std::string pickedId_;
    bool selecting_ = false;
    Connection changed_;
    Connection peopleChanged_;
    Connection picturesChanged_;
};

void ChatMap::build() {
    for (int i = 0; i < 3; ++i) root_.RowDefinitions().Append(row(xaml::GridLengthHelper::Auto()));
    auto map = row(xaml::GridLengthHelper::FromValueAndType(1, xaml::GridUnitType::Star));
    map.MinHeight(leastMapHeight);
    root_.RowDefinitions().Append(map);
    for (int i = 0; i < 3; ++i) root_.RowDefinitions().Append(row(xaml::GridLengthHelper::Auto()));
    const auto add = [this](const xaml::FrameworkElement& part, int32_t at) {
        controls::Grid::SetRow(part, at);
        root_.Children().Append(part);
    };

    buildHeader();
    error_ = errorBar(std::weak_ptr<kannu::win::ViewModel>(model_));
    error_.Margin(xaml::ThicknessHelper::FromLengths(8, 0, 8, 8));
    add(error_, 1);

    auto read = button(L"OK");
    read.Click(weakly(*this, [](ChatMap& self) {
        // The button hides, and the keyboard would go with it.
        self.map_->focus();
        self.model_->ground().pictures()->explain();
    }));
    explained_ = sentence(
        L"The map comes from OpenStreetMap's server, which sees the area you look at.", read);
    add(explained_, 2);

    map_ = peopleMap(model_, [weak = weak_from_this()](const std::string& accountId) {
        const auto self = weak.lock();
        if (!self) return;
        self->pick(accountId);
        const auto found = std::ranges::find(self->shownIds_, accountId);
        if (found != self->shownIds_.end())
            self->people_.ScrollIntoView(
                self->items_.GetAt(static_cast<uint32_t>(found - self->shownIds_.begin())));
    });
    add(map_->element().as<xaml::FrameworkElement>(), 3);

    auto stop = button(L"Stop");
    stop.Click(weakly(*this, [](ChatMap& self) {
        self.map_->focus();
        self.model_->stop();
    }));
    sharing_ = sentence(L"Your phone shares your location with this chat.", stop);
    add(sharing_, 4);
    stopped_ = note(L"");
    stopped_.Margin(xaml::ThicknessHelper::FromLengths(16, 8, 16, 8));
    add(stopped_, 5);
    buildList();
    add(people_, 6);

    root_.SizeChanged(weakly(*this, [](ChatMap& self) { self.sizeList(); }));
    // The map can take the keyboard only once it has people on it.
    root_.Loaded(weakly(*this, [](ChatMap& self) {
        if (self.isAlone_ && !self.map_->focus())
            self.back_.Focus(xaml::FocusState::Programmatic);
    }));

    changed_ = Connection(model_, model_->changed,
                          weakly(*this, [](ChatMap& self) { self.render(); }));
    peopleChanged_ = Connection(model_, model_->people().changed,
                                [weak = weak_from_this()](const RowChange& change) {
                                    if (const auto self = weak.lock()) self->syncPeople(change);
                                });
    if (const auto& pictures = model_->ground().pictures())
        picturesChanged_ =
            Connection(pictures, pictures->changed,
                       weakly(*this, [](ChatMap& self) { self.renderExplained(); }));
    syncPeople({true});
    setAlone(isAlone_);
    renderExplained();
    render();
}

void ChatMap::buildHeader() {
    controls::Grid header;
    header.Padding(xaml::ThicknessHelper::FromLengths(16, 12, 8, 8));
    header.ColumnDefinitions().Append(column(xaml::GridLengthHelper::Auto()));
    header.ColumnDefinitions().Append(
        column(xaml::GridLengthHelper::FromValueAndType(1, xaml::GridUnitType::Star)));
    header.ColumnDefinitions().Append(column(xaml::GridLengthHelper::Auto()));
    back_ = button(L"Back");
    back_.Margin(xaml::ThicknessHelper::FromLengths(0, 0, 8, 0));
    back_.Click(weakly(*this, [](ChatMap& self) { self.close_(); }));
    header.Children().Append(back_);
    auto title = label(L"Map", L"SubtitleTextBlockStyle");
    title.VerticalAlignment(xaml::VerticalAlignment::Center);
    controls::Grid::SetColumn(title, 1);
    header.Children().Append(title);
    showIcon(closeButton_, L"\xE711", false, L"Close the map");
    closeButton_.Click(weakly(*this, [](ChatMap& self) { self.close_(); }));
    controls::Grid::SetColumn(closeButton_, 2);
    header.Children().Append(closeButton_);
    root_.Children().Append(header);

    escape_.Key(winrt::Windows::System::VirtualKey::Escape);
    escape_.Invoked([weak = weak_from_this()](
                        auto&&, xaml::Input::KeyboardAcceleratorInvokedEventArgs const& args) {
        args.Handled(true);
        if (const auto self = weak.lock()) self->close_();
    });
    root_.KeyboardAccelerators().Append(escape_);
    root_.KeyboardAcceleratorPlacementMode(
        xaml::Input::KeyboardAcceleratorPlacementMode::Hidden);
}

void ChatMap::buildList() {
    people_.ItemsSource(items_);
    people_.ItemTemplate(gridTemplate());
    people_.SelectionMode(controls::ListViewSelectionMode::Single);
    // The arrow keys go from row to row, and Space or Enter picks one.
    people_.SingleSelectionFollowsFocus(false);
    people_.IsItemClickEnabled(true);
    xaml::Automation::AutomationProperties::SetName(people_, L"People in the chat");
    people_.ContainerContentChanging(
        [weak = weak_from_this()](controls::ListViewBase const&,
                                  controls::ContainerContentChangingEventArgs const& args) {
            if (args.InRecycleQueue()) return;
            const auto self = weak.lock();
            if (!self) return;
            const auto& rows = self->model_->people().rows();
            const auto index = static_cast<std::size_t>(args.ItemIndex());
            if (index >= rows.size()) return;
            self->showRow(args.ItemContainer(), rows[index]);
            args.Handled(true);
        });
    // Also for the row that is picked already, whose place the map may have left.
    people_.ItemClick([weak = weak_from_this()](auto&&,
                                                controls::ItemClickEventArgs const& args) {
        const auto self = weak.lock();
        uint32_t index = 0;
        if (self && self->items_.IndexOf(args.ClickedItem(), index)) self->choose(index);
    });
    people_.SelectionChanged(weakly(*this, [](ChatMap& self) {
        if (self.selecting_) return;
        if (const auto index = self.people_.SelectedIndex(); index >= 0)
            self.choose(static_cast<std::size_t>(index));
        // Once the list is done with this, since a row without a position is not picked.
        self.root_.DispatcherQueue().TryEnqueue(
            weakly(self, [](ChatMap& later) { later.selectPicked(); }));
    }));
}

void ChatMap::setAlone(bool isAlone) {
    isAlone_ = isAlone;
    back_.Visibility(visible(isAlone));
    closeButton_.Visibility(visible(!isAlone));
    escape_.IsEnabled(isAlone);
}

void ChatMap::render() {
    showError(error_, *model_);
    sharing_.Visibility(visible(model_->isOwnSharing()));
    const auto said = texts::stoppedShare(model_->stopped());
    stopped_.Visibility(visible(!said.empty()));
    if (stopped_.Text() != said) {
        stopped_.Text(said);
        if (!said.empty()) announce(stopped_);
    }
}

void ChatMap::renderExplained() {
    const auto& pictures = model_->ground().pictures();
    explained_.Visibility(visible(pictures && !pictures->isExplained()));
}

// The list takes what its rows need, up to a good third of the panel.
void ChatMap::sizeList() { people_.MaxHeight(root_.ActualHeight() * 0.4); }

// Takes out and puts in only the people who moved, came or went, as ChatsView does with chats.
void ChatMap::syncPeople(const RowChange& change) {
    const auto& rows = model_->people().rows();
    std::vector<std::string> ids;
    for (const auto& person : rows) ids.push_back(person.accountId);
    const auto focused = focusedId();
    selecting_ = true;
    for (const auto& step :
         kannu::win::rowSteps(shownIds_, ids, focused.empty() ? pickedId_ : focused)) {
        const auto index = static_cast<uint32_t>(step.index);
        if (step.id) items_.InsertAt(index, box_value(winrt::to_hstring(*step.id)));
        else items_.RemoveAt(index);
    }
    selecting_ = false;
    shownIds_ = std::move(ids);
    for (std::size_t i = 0; i < rows.size(); ++i) {
        if (!change.reset && std::ranges::find(change.changed, i) == change.changed.end()) continue;
        if (const auto item = itemOf(i)) showRow(item, rows[i]);
    }
    selectPicked();
}

// Null for a person out of sight, whose row is filled when it gets one.
controls::Primitives::SelectorItem ChatMap::itemOf(std::size_t person) const {
    return people_.ContainerFromIndex(static_cast<int32_t>(person))
        .try_as<controls::Primitives::SelectorItem>();
}

// The person whose row the keyboard is on, if it is on one.
std::string ChatMap::focusedId() const {
    if (!root_.XamlRoot()) return {};
    const auto item = xaml::Input::FocusManager::GetFocusedElement(root_.XamlRoot())
                          .try_as<controls::ListViewItem>();
    const int32_t index = item ? people_.IndexFromContainer(item) : -1;
    if (index < 0 || static_cast<std::size_t>(index) >= shownIds_.size()) return {};
    return shownIds_[static_cast<std::size_t>(index)];
}

void ChatMap::showRow(const controls::Primitives::SelectorItem& item, const MapPerson& person) {
    const auto grid = item.ContentTemplateRoot().try_as<controls::Grid>();
    if (!grid) return;
    grid.Children().Clear();
    grid.Padding(xaml::ThicknessHelper::FromLengths(0, 6, 0, 6));
    const auto shared = texts::sharedLocation(person);
    controls::StackPanel lines;
    auto name = person.isSharing ? label(texts::onTheMap(person)) : note(texts::onTheMap(person));
    auto state = caption(shared);
    for (const auto& line : {name, state}) {
        line.TextWrapping(xaml::TextWrapping::NoWrap);
        line.TextTrimming(xaml::TextTrimming::CharacterEllipsis);
        lines.Children().Append(line);
    }
    grid.Children().Append(lines);
    nameRow(item, {texts::onTheMap(person), shared});
}

// From the list, which takes the map there too.
void ChatMap::choose(std::size_t person) {
    const auto& rows = model_->people().rows();
    if (person >= rows.size() || !rows[person].position) return;
    const auto position = *rows[person].position;
    pick(rows[person].accountId);
    model_->ground().show({position.latitude, position.longitude});
}

void ChatMap::pick(const std::string& accountId) {
    pickedId_ = accountId;
    map_->setPicked(accountId);
    selectPicked();
}

void ChatMap::selectPicked() {
    const auto& rows = model_->people().rows();
    int32_t index = -1;
    for (std::size_t i = 0; i < rows.size(); ++i)
        if (rows[i].accountId == pickedId_ && rows[i].position) index = static_cast<int32_t>(i);
    if (people_.SelectedIndex() == index) return;
    selecting_ = true;
    people_.SelectedIndex(index);
    selecting_ = false;
}

}  // namespace

std::shared_ptr<MapPanel> mapPanel(std::shared_ptr<LocationMapModel> model, bool isAlone,
                                   std::function<void()> close) {
    auto view = std::make_shared<ChatMap>(std::move(model), isAlone, std::move(close));
    view->build();
    return view;
}

}  // namespace kannu::app
