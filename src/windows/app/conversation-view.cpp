#include "pch.h"

#include "kannu/message_text.h"
#include "texts.h"
#include "ui.h"
#include "views.h"

namespace kannu::app {

namespace {

using winrt::box_value;
using winrt::Windows::Foundation::IInspectable;
using winrt::Windows::Foundation::Collections::IObservableVector;
using kannu::win::ConversationModel;
using kannu::win::RowChange;
using kannu::win::SessionModel;

controls::ColumnDefinition column(double stars) {
    controls::ColumnDefinition definition;
    definition.Width(xaml::GridLengthHelper::FromValueAndType(stars, xaml::GridUnitType::Star));
    return definition;
}

controls::ColumnDefinition autoColumn() {
    controls::ColumnDefinition definition;
    definition.Width(xaml::GridLengthHelper::Auto());
    return definition;
}

controls::RowDefinition row(xaml::GridLength height) {
    controls::RowDefinition definition;
    definition.Height(height);
    return definition;
}

controls::ScrollViewer scrollerIn(const xaml::DependencyObject& element) {
    using xaml::Media::VisualTreeHelper;
    for (int32_t i = 0; i < VisualTreeHelper::GetChildrenCount(element); ++i) {
        const auto child = VisualTreeHelper::GetChild(element, i);
        if (const auto scroller = child.try_as<controls::ScrollViewer>()) return scroller;
        if (const auto scroller = scrollerIn(child)) return scroller;
    }
    return nullptr;
}

template <typename T>
T fromXaml(const wchar_t* markup) {
    return xaml::Markup::XamlReader::Load(markup).as<T>();
}

// A message's text with its addresses as links, which open in the browser.
void showText(const controls::TextBlock& block, const std::string& text) {
    namespace documents = xaml::Documents;
    block.Inlines().Clear();
    for (const auto& part : messageParts(text)) {
        documents::Run run;
        run.Text(winrt::to_hstring(part.text));
        documents::Inline shown = run;
        if (!part.address.empty()) {
            // Windows takes some addresses for none, and those stay text.
            try {
                const winrt::Windows::Foundation::Uri address(winrt::to_hstring(part.address));
                documents::Hyperlink link;
                link.NavigateUri(address);
                link.Inlines().Append(run);
                shown = link;
            } catch (const winrt::hresult_error&) {
            }
        }
        block.Inlines().Append(shown);
    }
}

// One chat's messages and the field to write in, as ConversationView.qml on Linux.
class ConversationView final : public ChatView,
                               public std::enable_shared_from_this<ConversationView> {
public:
    ConversationView(std::shared_ptr<SessionModel> session,
                     std::shared_ptr<ConversationModel> model,
                     std::shared_ptr<WindowSight> window, std::function<void()> switchMap)
        : session_(std::move(session)), model_(std::move(model)), window_(std::move(window)),
          switchMap_(std::move(switchMap)) {}

    void build();
    xaml::UIElement element() const override { return root_; }
    void setMap(bool isOpen, bool isAlone) override;

private:
    void buildList();
    void render();
    void renderMapButton();
    void renderScreen();
    void sizeScreen();
    void syncMessages(const RowChange& change);
    std::vector<std::string> rowsInSight() const;
    void fillRow(const controls::Grid& grid, const MessageRow& message);
    controls::MenuFlyout notSentMenu(const ChatMessage& message);
    void scrollToEnd();
    void scrolled();
    bool isEndInSight() const;
    bool isStartInSight() const;
    void look();
    void send();

    std::shared_ptr<SessionModel> session_;
    std::shared_ptr<ConversationModel> model_;
    std::shared_ptr<WindowSight> window_;
    const std::function<void()> switchMap_;
    controls::Grid root_;
    controls::InfoBar error_{nullptr};
    controls::TextBlock noConnection_{nullptr};
    controls::TextBlock copyProblem_{nullptr};
    controls::TextBlock title_{nullptr};
    controls::Primitives::ToggleButton map_;
    bool isMapOpen_ = false;
    // Whether the map has taken the chat's place, where nobody reads the messages.
    bool isCovered_ = false;
    controls::Button invite_{nullptr};
    controls::ListView messages_;
    // The one inside messages_, once that is on screen.
    controls::ScrollViewer scroller_{nullptr};
    // Whether the list stays at its end as messages come: until the person scrolls up, and again
    // once they are back or send one.
    bool follows_ = true;
    bool isMoving_ = false;
    double offset_ = 0;
    IObservableVector<IInspectable> items_{
        winrt::single_threaded_observable_vector<IInspectable>()};
    controls::ProgressRing loading_{nullptr};
    controls::TextBox draft_;
    TypedText typed_{draft_};
    controls::Button send_{nullptr};
    controls::ScrollViewer bars_;
    controls::Border voiceHost_;
    std::shared_ptr<RoomBar> voiceBar_;
    // The screen the person watches, while it is shown in the room.
    controls::Border screenHost_;
    std::shared_ptr<View> screen_;
    Connection screenChanged_;
    controls::Border guestHost_;
    std::shared_ptr<RoomBar> guestBar_;
    Connection changed_;
    Connection connectionChanged_;
    Connection messagesChanged_;
    Connection windowChanged_;
    Connection locationsChanged_;
};

void ConversationView::build() {
    root_.RowDefinitions().Append(row(xaml::GridLengthHelper::Auto()));
    root_.RowDefinitions().Append(row(xaml::GridLengthHelper::Auto()));
    root_.RowDefinitions().Append(row(xaml::GridLengthHelper::FromValueAndType(1, xaml::GridUnitType::Star)));
    root_.RowDefinitions().Append(row(xaml::GridLengthHelper::Auto()));

    controls::Grid header;
    header.Padding(xaml::ThicknessHelper::FromLengths(16, 12, 16, 8));
    header.ColumnSpacing(8);
    header.ColumnDefinitions().Append(column(1));
    header.ColumnDefinitions().Append(autoColumn());
    header.ColumnDefinitions().Append(autoColumn());
    title_ = label(L"", L"SubtitleTextBlockStyle");
    title_.TextWrapping(xaml::TextWrapping::NoWrap);
    title_.TextTrimming(xaml::TextTrimming::CharacterEllipsis);
    title_.VerticalAlignment(xaml::VerticalAlignment::Center);
    header.Children().Append(title_);
    // Not by its click, which a screen reader that turns the button over never makes.
    const auto turned = weakly(*this, [](ConversationView& self) {
        if (self.map_.IsChecked().Value() != self.isMapOpen_) self.switchMap_();
    });
    map_.Checked(turned);
    map_.Unchecked(turned);
    controls::Grid::SetColumn(map_, 1);
    header.Children().Append(map_);
    invite_ = button(L"Invite");
    invite_.Click(weakly(*this, [](ConversationView& self) {
        showInvite(self.root_.XamlRoot(), self.session_->invite(self.model_->groupId()));
    }));
    controls::Grid::SetColumn(invite_, 2);
    header.Children().Append(invite_);
    root_.Children().Append(header);

    error_ = errorBar(std::weak_ptr<kannu::win::ViewModel>(model_));
    error_.Margin(xaml::ThicknessHelper::FromLengths(16, 0, 16, 8));
    controls::StackPanel bars;
    noConnection_ = caption(texts::noConnection());
    noConnection_.TextWrapping(xaml::TextWrapping::Wrap);
    noConnection_.Margin(xaml::ThicknessHelper::FromLengths(16, 0, 16, 8));
    bars.Children().Append(noConnection_);
    bars.Children().Append(error_);
    copyProblem_ = note(L"");
    copyProblem_.Margin(xaml::ThicknessHelper::FromLengths(16, 0, 16, 8));
    copyProblem_.Visibility(visible(false));
    bars.Children().Append(copyProblem_);
    bars.Children().Append(voiceHost_);
    screenHost_.Visibility(visible(false));
    bars.Children().Append(screenHost_);
    bars.Children().Append(guestHost_);
    for (const auto& host : {voiceHost_, guestHost_})
        host.SizeChanged(weakly(*this, [](ConversationView& self) { self.sizeScreen(); }));
    bars_.Content(bars);
    bars_.VerticalScrollBarVisibility(controls::ScrollBarVisibility::Auto);
    controls::Grid::SetRow(bars_, 1);
    root_.Children().Append(bars_);

    buildList();

    loading_ = ring();
    loading_.HorizontalAlignment(xaml::HorizontalAlignment::Center);
    loading_.VerticalAlignment(xaml::VerticalAlignment::Center);
    controls::Grid::SetRow(loading_, 2);
    root_.Children().Append(loading_);

    controls::Grid composer;
    composer.Padding(xaml::ThicknessHelper::FromLengths(16, 8, 16, 16));
    composer.ColumnSpacing(8);
    composer.ColumnDefinitions().Append(column(1));
    composer.ColumnDefinitions().Append(autoColumn());
    draft_.PlaceholderText(L"Message");
    // A text that was not sent comes back as lines of its own, which a field of one line may cut.
    draft_.AcceptsReturn(true);
    draft_.TextWrapping(xaml::TextWrapping::Wrap);
    draft_.MaxHeight(120);
    draft_.TextChanged(weakly(*this, [](ConversationView& self) {
        self.model_->setDraft(self.typed_.take());
    }));
    draft_.PreviewKeyDown(
        [weak = weak_from_this()](auto&&, xaml::Input::KeyRoutedEventArgs const& args) {
            if (args.Key() != winrt::Windows::System::VirtualKey::Enter) return;
            if (const auto self = weak.lock()) {
                args.Handled(true);
                self->send();
            }
        });
    composer.Children().Append(draft_);
    send_ = button(L"Send", true);
    send_.Click(weakly(*this, [](ConversationView& self) { self.send(); }));
    controls::Grid::SetColumn(send_, 1);
    composer.Children().Append(send_);
    controls::Grid::SetRow(composer, 3);
    root_.Children().Append(composer);

    // In a low window the rooms scroll, so that the messages keep two lines and the field to
    // write in stays in view.
    root_.SizeChanged([weak = weak_from_this(), header, composer](
                          auto&&, xaml::SizeChangedEventArgs const& args) {
        const auto self = weak.lock();
        if (!self) return;
        self->bars_.MaxHeight(std::max(
            0.0, args.NewSize().Height - header.ActualHeight() - composer.ActualHeight() - 80));
        self->sizeScreen();
    });

    changed_ = Connection(model_, model_->changed,
                          weakly(*this, [](ConversationView& self) { self.render(); }));
    if (const auto& connection = session_->connection())
        connectionChanged_ =
            Connection(connection, connection->changed,
                       weakly(*this, [](ConversationView& self) { self.render(); }));
    messagesChanged_ = Connection(model_, model_->messages().changed,
                                  [weak = weak_from_this()](const RowChange& change) {
                                      if (const auto self = weak.lock()) self->syncMessages(change);
                                  });
    if (const auto& locations = session_->locations()) {
        locationsChanged_ =
            Connection(locations, locations->changed,
                       weakly(*this, [](ConversationView& self) { self.renderMapButton(); }));
        locations->follow(model_->groupId());
    }
    windowChanged_ = Connection(window_, window_->changed,
                                weakly(*this, [](ConversationView& self) { self.look(); }));
    syncMessages({true});
    render();
    model_->observe();
}

void ConversationView::buildList() {
    messages_.ItemsSource(items_);
    messages_.ItemTemplate(gridTemplate());
    messages_.SelectionMode(controls::ListViewSelectionMode::None);
    messages_.IsItemClickEnabled(false);
    xaml::Automation::AutomationProperties::SetLabeledBy(messages_, title_);
    messages_.ItemsPanel(fromXaml<controls::ItemsPanelTemplate>(
        L"<ItemsPanelTemplate xmlns=\"http://schemas.microsoft.com/winfx/2006/xaml/presentation\">"
        L"<ItemsStackPanel ItemsUpdatingScrollMode=\"KeepLastItemInView\"/></ItemsPanelTemplate>"));
    messages_.ItemContainerStyle(fromXaml<xaml::Style>(
        L"<Style xmlns=\"http://schemas.microsoft.com/winfx/2006/xaml/presentation\" "
        L"TargetType=\"ListViewItem\">"
        L"<Setter Property=\"HorizontalContentAlignment\" Value=\"Stretch\"/>"
        L"<Setter Property=\"Padding\" Value=\"16,4,16,4\"/></Style>"));
    for (const auto* key : {L"ListViewItemBackgroundPointerOver", L"ListViewItemBackgroundPressed"})
        messages_.Resources().Insert(box_value(key),
                                     xaml::Media::SolidColorBrush(winrt::Microsoft::UI::Colors::Transparent()));
    messages_.ContainerContentChanging(
        [weak = weak_from_this()](controls::ListViewBase const&,
                                  controls::ContainerContentChangingEventArgs const& args) {
            if (args.InRecycleQueue()) return;
            const auto self = weak.lock();
            if (!self) return;
            const auto& rows = self->model_->messages().rows();
            const auto index = static_cast<std::size_t>(args.ItemIndex());
            if (index >= rows.size()) return;
            const auto& message = rows[index];
            if (const auto grid = args.ItemContainer().ContentTemplateRoot().try_as<controls::Grid>())
                self->fillRow(grid, message);
            // The same choices as its button has, for the keyboard's menu key on the row.
            const bool isNotSent =
                message.delivery == Delivery::failed || message.delivery == Delivery::lost;
            args.ItemContainer().ContextFlyout(isNotSent ? self->notSentMenu(message) : nullptr);
            if (std::holds_alternative<SystemEvent>(message.content))
                nameRow(args.ItemContainer(), {texts::content(message.content)});
            else
                nameRow(args.ItemContainer(),
                        {message.startsDay ? texts::date(message.sentAt) : winrt::hstring(),
                         message.isOwn ? winrt::hstring() : winrt::to_hstring(message.senderName),
                         texts::content(message.content), texts::time(message.sentAt),
                         message.delivery ? texts::delivery(*message.delivery) : winrt::hstring()});
            args.Handled(true);
        });
    messages_.Loaded(weakly(*this, [](ConversationView& self) {
        if (self.scroller_ || !(self.scroller_ = scrollerIn(self.messages_))) return;
        self.scroller_.ViewChanged(
            [weak = self.weak_from_this()](
                auto&&, controls::ScrollViewerViewChangedEventArgs const& args) {
                const auto self = weak.lock();
                if (!self) return;
                self->isMoving_ = args.IsIntermediate();
                self->scrolled();
            });
        self.scrollToEnd();
    }));
    messages_.SizeChanged(weakly(*this, [](ConversationView& self) {
        if (!self.follows_) return;
        self.messages_.DispatcherQueue().TryEnqueue(
            weakly(self, [](ConversationView& self) { self.scrollToEnd(); }));
    }));
    messages_.LayoutUpdated(weakly(*this, [](ConversationView& self) { self.look(); }));
    controls::Grid::SetRow(messages_, 2);
    root_.Children().Append(messages_);
}

void ConversationView::render() {
    const auto& connection = session_->connection();
    noConnection_.Visibility(visible(connection && connection->isLost()));
    showError(error_, *model_);
    const bool loaded = model_->isLoaded();
    title_.Text(loaded ? texts::title(model_->title()) : winrt::hstring());
    renderMapButton();
    invite_.IsEnabled(model_->canInvite());
    loading_.Visibility(visible(!loaded));
    draft_.IsEnabled(loaded && !model_->isInvitation());
    typed_.show(model_->draft());
    send_.IsEnabled(model_->canSend());
    const auto& voice = session_->voiceRoom();
    const auto& guests = session_->guestRooms();
    if (voice && loaded && !voiceBar_) {
        voiceBar_ = voiceRoomBar(voice, guests, session_->audioDevices(),
                                 session_->callChoices(), model_->groupId());
        voiceHost_.Child(voiceBar_->element());
        screenChanged_ =
            Connection(voice, voice->changed,
                       weakly(*this, [](ConversationView& self) { self.renderScreen(); }));
        renderScreen();
    }
    if (guests && loaded && !guestBar_) {
        guestBar_ = guestRoomBar(guests, voice, session_->audioDevices(),
                                 session_->callChoices(), model_->groupId());
        guestHost_.Child(guestBar_->element());
    }
    if (voiceBar_) voiceBar_->setCanJoinRoom(model_->canJoinRoom());
    if (guestBar_) guestBar_->setCanJoinRoom(model_->canJoinRoom());
}

void ConversationView::renderMapButton() {
    const auto& locations = session_->locations();
    map_.Visibility(visible(locations && model_->isLoaded() && !model_->isInvitation()));
    if (!locations) return;
    const auto found = locations->counts().find(model_->groupId());
    const int sharing = found == locations->counts().end() ? 0 : found->second;
    map_.Content(winrt::box_value(texts::mapButton(sharing)));
    xaml::Automation::AutomationProperties::SetName(map_, texts::mapButtonName(sharing));
    map_.IsChecked(isMapOpen_);
}

void ConversationView::setMap(bool isOpen, bool isAlone) {
    const bool wasOpen = std::exchange(isMapOpen_, isOpen);
    const bool wasCovered = std::exchange(isCovered_, isOpen && isAlone);
    renderMapButton();
    // What had the keyboard went with the map.
    if (wasOpen && !isOpen) map_.Focus(xaml::FocusState::Programmatic);
    if (wasCovered != isCovered_) look();
}

void ConversationView::renderScreen() {
    const auto& voice = session_->voiceRoom();
    const bool isHere = voice && voice->watched() &&
                        voice->screenPlace() == ScreenPlace::Place::room &&
                        voice->joinedGroupId() == model_->groupId();
    if (isHere == (screen_ != nullptr)) return;
    screen_ = isHere ? sharedScreen(voice) : nullptr;
    screenHost_.Child(isHere ? screen_->element() : nullptr);
    screenHost_.Visibility(visible(isHere));
    sizeScreen();
}

// As high as a picture of 16 by 9, unless that would fill the chat or the bars leave less.
void ConversationView::sizeScreen() {
    if (!screen_) return;
    const double left =
        bars_.MaxHeight() - voiceHost_.ActualHeight() - guestHost_.ActualHeight();
    screenHost_.Height(
        std::min({root_.ActualWidth() * 9 / 16, 360.0, std::max(140.0, left)}));
}

void ConversationView::syncMessages(const RowChange& change) {
    const auto& rows = model_->messages().rows();
    const auto id = [&](std::size_t index) {
        return box_value(winrt::to_hstring(rows[index].id));
    };
    const bool follows = follows_ || items_.Size() == 0;
    const auto inSight = follows ? std::vector<std::string>() : rowsInSight();
    if (change.reset) {
        // The list finds its place again by the object of a row, not by what the object says.
        std::map<std::string, IInspectable> shown;
        for (const auto& item : items_)
            shown.emplace(winrt::to_string(winrt::unbox_value<winrt::hstring>(item)), item);
        std::vector<IInspectable> ids;
        for (std::size_t i = 0; i < rows.size(); ++i) {
            const auto stays = shown.find(rows[i].id);
            ids.push_back(stays == shown.end() ? id(i) : stays->second);
        }
        items_.ReplaceAll(ids);
    } else {
        for (std::size_t i = 0; i < change.dropped; ++i) items_.RemoveAt(0);
        for (std::size_t i = 0; i < change.prepended; ++i)
            items_.InsertAt(static_cast<uint32_t>(i), id(i));
        for (const auto index : change.changed)
            items_.SetAt(static_cast<uint32_t>(index), id(index));
        for (std::size_t i = rows.size() - change.appended; i < rows.size(); ++i)
            items_.Append(id(i));
    }
    if (follows) return scrollToEnd();
    // With none of the rows it showed left, the list would go to its end.
    const bool staysInSight = std::ranges::any_of(rows, [&](const ChatMessage& message) {
        return std::ranges::find(inSight, message.id) != inSight.end();
    });
    if (!inSight.empty() && !staysInSight && items_.Size() > 0)
        messages_.ScrollIntoView(items_.GetAt(0), controls::ScrollIntoViewAlignment::Leading);
}

std::vector<std::string> ConversationView::rowsInSight() const {
    std::vector<std::string> ids;
    const auto panel = messages_.ItemsPanelRoot().try_as<controls::ItemsStackPanel>();
    if (!panel || panel.FirstVisibleIndex() < 0) return ids;
    const auto end = std::min(static_cast<uint32_t>(panel.LastVisibleIndex() + 1), items_.Size());
    for (auto i = static_cast<uint32_t>(panel.FirstVisibleIndex()); i < end; ++i)
        ids.push_back(winrt::to_string(winrt::unbox_value<winrt::hstring>(items_.GetAt(i))));
    return ids;
}

void ConversationView::fillRow(const controls::Grid& grid, const MessageRow& message) {
    grid.Children().Clear();
    grid.ColumnDefinitions().Clear();
    grid.RowDefinitions().Clear();

    if (std::holds_alternative<SystemEvent>(message.content)) {
        auto line = caption(texts::content(message.content));
        line.TextWrapping(xaml::TextWrapping::Wrap);
        line.TextAlignment(xaml::TextAlignment::Center);
        line.HorizontalAlignment(xaml::HorizontalAlignment::Center);
        grid.Children().Append(line);
        return;
    }

    grid.ColumnDefinitions().Append(column(message.isOwn ? 1 : 3));
    grid.ColumnDefinitions().Append(column(message.isOwn ? 3 : 1));
    const int32_t side = message.isOwn ? 1 : 0;
    const auto alignment =
        message.isOwn ? xaml::HorizontalAlignment::Right : xaml::HorizontalAlignment::Left;

    grid.RowDefinitions().Append(row(xaml::GridLengthHelper::Auto()));
    grid.RowDefinitions().Append(row(xaml::GridLengthHelper::Auto()));
    if (message.startsDay) {
        auto date = caption(texts::date(message.sentAt));
        date.FontWeight(winrt::Microsoft::UI::Text::FontWeights::SemiBold());
        date.TextWrapping(xaml::TextWrapping::Wrap);
        date.TextAlignment(xaml::TextAlignment::Center);
        date.HorizontalAlignment(xaml::HorizontalAlignment::Center);
        date.Margin(xaml::ThicknessHelper::FromLengths(0, 4, 0, 8));
        xaml::Automation::AutomationProperties::SetHeadingLevel(
            date, xaml::Automation::Peers::AutomationHeadingLevel::Level2);
        controls::Grid::SetColumnSpan(date, 2);
        grid.Children().Append(date);
    }

    controls::StackPanel bubble;
    bubble.Spacing(2);
    bubble.HorizontalAlignment(alignment);
    controls::Grid::SetColumn(bubble, side);
    controls::Grid::SetRow(bubble, 1);
    if (!message.isOwn) {
        auto sender = label(winrt::to_hstring(message.senderName), L"CaptionTextBlockStyle");
        sender.FontWeight(winrt::Microsoft::UI::Text::FontWeights::SemiBold());
        bubble.Children().Append(sender);
    }

    controls::Border body;
    body.HorizontalAlignment(alignment);
    body.Style(style(message.isOwn ? L"KannuOwnMessageStyle" : L"KannuMessageStyle"));
    auto text = label(texts::content(message.content));
    text.TextWrapping(xaml::TextWrapping::Wrap);
    text.IsTextSelectionEnabled(true);
    if (const auto* written = std::get_if<std::string>(&message.content))
        showText(text, *written);
    if (std::holds_alternative<DeletedMessage>(message.content))
        text.FontStyle(winrt::Windows::UI::Text::FontStyle::Italic);
    body.Child(text);
    bubble.Children().Append(body);

    controls::StackPanel footer;
    footer.Orientation(controls::Orientation::Horizontal);
    footer.Spacing(6);
    footer.HorizontalAlignment(alignment);
    footer.Children().Append(caption(texts::time(message.sentAt)));
    if (message.delivery) {
        auto delivery = caption(texts::delivery(*message.delivery));
        if (*message.delivery == Delivery::failed || *message.delivery == Delivery::lost) {
            delivery.Style(style(L"KannuWarningCaptionStyle"));
            controls::Button choices;
            choices.Style(style(L"TextBlockButtonStyle"));
            choices.Content(delivery);
            choices.Padding(xaml::ThicknessHelper::FromUniformLength(0));
            choices.Flyout(notSentMenu(message));
            xaml::Automation::AutomationProperties::SetName(choices, delivery.Text());
            footer.Children().Append(choices);
        } else {
            footer.Children().Append(delivery);
        }
    }
    bubble.Children().Append(footer);
    grid.Children().Append(bubble);
}

controls::MenuFlyout ConversationView::notSentMenu(const ChatMessage& message) {
    controls::MenuFlyout menu;
    controls::MenuFlyoutItem again;
    again.Text(L"Send again");
    again.Icon(controls::SymbolIcon(controls::Symbol::Refresh));
    again.Click(weakly(*this, [id = message.id](ConversationView& self) {
        self.scrollToEnd();
        self.model_->sendAgain(id);
    }));
    menu.Items().Append(again);
    if (const auto* text = std::get_if<std::string>(&message.content)) {
        controls::MenuFlyoutItem copy;
        copy.Text(L"Copy");
        copy.Icon(controls::SymbolIcon(controls::Symbol::Copy));
        copy.Click(weakly(*this, [text = winrt::to_hstring(*text)](ConversationView& self) {
            kannu::app::copy(text.c_str(), CopiedText::shared, self.copyProblem_);
        }));
        menu.Items().Append(copy);
    }
    controls::MenuFlyoutItem remove{nullptr};
    if (message.delivery == Delivery::failed) {
        remove = controls::MenuFlyoutItem();
        remove.Text(L"Delete");
        remove.Icon(controls::SymbolIcon(controls::Symbol::Delete));
        remove.Click(weakly(*this, [id = message.id](ConversationView& self) {
            self.model_->discard(id);
        }));
        menu.Items().Append(remove);
    }
    menu.Opening(weakly(*this, [again, remove, id = message.id](ConversationView& self) {
        again.IsEnabled(self.model_->canSendAgain(id));
        if (remove) remove.IsEnabled(self.model_->canDiscard(id));
    }));
    return menu;
}

void ConversationView::scrollToEnd() {
    follows_ = true;
    if (items_.Size() == 0) return;
    messages_.UpdateLayout();
    messages_.ScrollIntoView(items_.GetAt(items_.Size() - 1));
    if (!scroller_) return;
    // The list shows the top of a message taller than itself.
    messages_.UpdateLayout();
    // Until here rows that went, and that top, may have moved the list up, which scrolled() takes
    // for the person. From here on only the person does.
    follows_ = true;
    offset_ = scroller_.VerticalOffset();
    scroller_.ChangeView(nullptr, scroller_.ScrollableHeight(), nullptr, true);
}

void ConversationView::scrolled() {
    const auto offset = scroller_.VerticalOffset();
    // On its way to the end the list only goes down.
    if (offset < offset_) follows_ = false;
    offset_ = offset;
    look();
}

// However tall the last message is, its end has to be on screen.
bool ConversationView::isEndInSight() const {
    if (!scroller_ || items_.Size() == 0) return false;
    const auto row = messages_.ContainerFromIndex(static_cast<int32_t>(items_.Size() - 1))
                         .try_as<xaml::FrameworkElement>();
    if (!row || !row.IsLoaded()) return false;
    const auto end = row.TransformToVisual(scroller_)
                         .TransformPoint({0, static_cast<float>(row.ActualHeight())})
                         .Y;
    // A list at its end can be off by a rounded pixel.
    return end > 0 && end <= scroller_.ViewportHeight() + 1;
}

bool ConversationView::isStartInSight() const {
    if (!scroller_ || items_.Size() == 0) return false;
    // By where the row stands, since the panel's first visible index stays 0 after rows came above
    // it, until the list has laid them out.
    const auto row = messages_.ContainerFromIndex(0).try_as<xaml::FrameworkElement>();
    if (!row || !row.IsLoaded()) return false;
    const auto start = row.TransformToVisual(scroller_).TransformPoint({0, 0}).Y;
    return start < scroller_.ViewportHeight() && start + row.ActualHeight() > 0;
}

void ConversationView::look() {
    kannu::win::ChatSight sight{.lastRow = {},
                                .isWindowShown = window_->isShown() && !isCovered_,
                                .firstRow = {}, .isMoving = isMoving_};
    const bool isAtEnd = isEndInSight();
    // A list that follows and is not at its end yet is on its way there, from the start when it
    // opens.
    if (isStartInSight() && (isAtEnd || !follows_))
        sight.firstRow = winrt::to_string(winrt::unbox_value<winrt::hstring>(items_.GetAt(0)));
    if (isAtEnd) {
        // Here and not in scrolled(), since a list that jumped has not laid out its last row yet.
        follows_ = true;
        sight.lastRow = winrt::to_string(
            winrt::unbox_value<winrt::hstring>(items_.GetAt(items_.Size() - 1)));
    }
    model_->see(sight);
}

void ConversationView::send() {
    model_->setDraft(typed_.take());
    if (!model_->canSend()) return;
    scrollToEnd();
    model_->send();
}

}  // namespace

std::shared_ptr<ChatView> conversationView(std::shared_ptr<kannu::win::SessionModel> session,
                                           std::shared_ptr<kannu::win::ConversationModel> model,
                                           std::shared_ptr<WindowSight> window,
                                           std::function<void()> switchMap) {
    auto view = std::make_shared<ConversationView>(std::move(session), std::move(model),
                                                   std::move(window), std::move(switchMap));
    view->build();
    return view;
}

}  // namespace kannu::app
