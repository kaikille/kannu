#include "pch.h"

#include "texts.h"
#include "ui.h"
#include "views.h"

namespace kannu::app {

namespace {

using winrt::box_value;
using winrt::Windows::Foundation::IInspectable;
using winrt::Windows::Foundation::Collections::IObservableVector;
using kannu::win::ChatListModel;
using kannu::win::RowChange;
using kannu::win::SessionModel;

controls::ColumnDefinition column(xaml::GridLength width) {
    controls::ColumnDefinition definition;
    definition.Width(width);
    return definition;
}

controls::RowDefinition autoRow() {
    controls::RowDefinition definition;
    definition.Height(xaml::GridLengthHelper::Auto());
    return definition;
}

// The chat list beside the open chat, as ChatsView.qml and ChatListView.qml on Linux.
class ChatsView final : public View, public std::enable_shared_from_this<ChatsView> {
public:
    explicit ChatsView(std::shared_ptr<SessionModel> session)
        : session_(std::move(session)), list_(session_->chatList()) {}

    void build();
    xaml::UIElement element() const override { return root_; }

private:
    xaml::UIElement buildList();
    void render();
    void renderInvitations();
    void syncChats(const RowChange& change);
    void fillRow(const controls::Grid& grid, const Chat& chat) const;
    void open(const std::string& groupId);
    void selectOpen();
    void renderRoom();

    std::shared_ptr<SessionModel> session_;
    std::shared_ptr<ChatListModel> list_;
    controls::Grid root_;
    controls::InfoBar error_{nullptr};
    controls::TextBlock setup_{nullptr};
    controls::StackPanel invitations_;
    controls::ListView chats_;
    IObservableVector<IInspectable> items_{
        winrt::single_threaded_observable_vector<IInspectable>()};
    controls::ProgressRing loading_{nullptr};
    controls::StackPanel empty_;
    controls::Border conversationHost_;
    controls::TextBlock pick_{nullptr};
    std::string openId_;
    std::shared_ptr<View> conversation_;
    bool selecting_ = false;
    controls::Border roomBar_;
    controls::TextBlock roomTitle_{nullptr};
    std::shared_ptr<View> roomControls_;
    Connection sessionChanged_;
    Connection listChanged_;
    Connection chatsChanged_;
    Connection invitationsChanged_;
    Connection voiceChanged_;
};

void ChatsView::build() {
    root_.ColumnDefinitions().Append(column(xaml::GridLengthHelper::FromPixels(320)));
    root_.ColumnDefinitions().Append(column(xaml::GridLengthHelper::FromValueAndType(1, xaml::GridUnitType::Star)));

    controls::Border side;
    side.BorderBrush(brush(L"DividerStrokeColorDefaultBrush"));
    side.BorderThickness(xaml::ThicknessHelper::FromLengths(0, 0, 1, 0));
    side.Child(buildList());
    root_.Children().Append(side);

    controls::Grid chat;
    controls::Grid::SetColumn(chat, 1);
    pick_ = note(L"Pick a chat");
    pick_.HorizontalAlignment(xaml::HorizontalAlignment::Center);
    pick_.VerticalAlignment(xaml::VerticalAlignment::Center);
    chat.Children().Append(pick_);
    chat.Children().Append(conversationHost_);
    root_.Children().Append(chat);

    sessionChanged_ = Connection(session_, session_->changed,
                                 weakly(*this, [](ChatsView& self) { self.render(); }));
    listChanged_ = Connection(list_, list_->changed, weakly(*this, [](ChatsView& self) {
                                  self.render();
                                  self.renderInvitations();
                                  self.renderRoom();
                              }));
    chatsChanged_ = Connection(list_, list_->chats().changed,
                               [weak = weak_from_this()](const RowChange& change) {
                                   if (const auto self = weak.lock()) self->syncChats(change);
                               });
    invitationsChanged_ =
        Connection(list_, list_->invitations().changed,
                   weakly(*this, [](ChatsView& self) { self.renderInvitations(); }));
    if (const auto& voice = session_->voiceRoom())
        voiceChanged_ = Connection(voice, voice->changed,
                                   weakly(*this, [](ChatsView& self) { self.renderRoom(); }));
    syncChats({true});
    renderInvitations();
    renderRoom();
    render();
    list_->observe();
}

xaml::UIElement ChatsView::buildList() {
    controls::Grid pane;
    for (int i = 0; i < 4; ++i) pane.RowDefinitions().Append(autoRow());
    pane.RowDefinitions().Append(controls::RowDefinition());
    pane.RowDefinitions().Append(autoRow());

    controls::Grid header;
    header.Padding(xaml::ThicknessHelper::FromLengths(16, 12, 8, 8));
    header.ColumnSpacing(4);
    header.ColumnDefinitions().Append(column(xaml::GridLengthHelper::FromValueAndType(1, xaml::GridUnitType::Star)));
    header.ColumnDefinitions().Append(column(xaml::GridLengthHelper::Auto()));
    header.ColumnDefinitions().Append(column(xaml::GridLengthHelper::Auto()));
    auto title = label(L"Chats", L"SubtitleTextBlockStyle");
    title.VerticalAlignment(xaml::VerticalAlignment::Center);
    header.Children().Append(title);
    auto profile = button(L"Your key");
    profile.Click(weakly(*this, [](ChatsView& self) {
        showProfile(self.root_.XamlRoot(), self.session_);
    }));
    controls::Grid::SetColumn(profile, 1);
    header.Children().Append(profile);
    auto newGroup = button(L"New group");
    newGroup.Click(weakly(*this, [](ChatsView& self) {
        showNewGroup(self.root_.XamlRoot(), self.session_->newGroup(),
                     [weak = self.weak_from_this()](const std::string& groupId) {
                         if (const auto view = weak.lock()) view->open(groupId);
                     });
    }));
    controls::Grid::SetColumn(newGroup, 2);
    header.Children().Append(newGroup);
    pane.Children().Append(header);

    error_ = errorBar(std::weak_ptr<kannu::win::ViewModel>(list_));
    error_.Margin(xaml::ThicknessHelper::FromLengths(8, 0, 8, 8));
    controls::Grid::SetRow(error_, 1);
    pane.Children().Append(error_);

    setup_ = note(L"");
    setup_.Style(style(L"CaptionTextBlockStyle"));
    setup_.Foreground(brush(L"TextFillColorSecondaryBrush"));
    setup_.TextWrapping(xaml::TextWrapping::Wrap);
    setup_.Margin(xaml::ThicknessHelper::FromLengths(16, 0, 16, 8));
    controls::Grid::SetRow(setup_, 2);
    pane.Children().Append(setup_);

    invitations_.Spacing(8);
    invitations_.Padding(xaml::ThicknessHelper::FromLengths(16, 0, 16, 8));
    controls::Grid::SetRow(invitations_, 3);
    pane.Children().Append(invitations_);

    chats_.ItemsSource(items_);
    chats_.ItemTemplate(gridTemplate());
    chats_.SelectionMode(controls::ListViewSelectionMode::Single);
    xaml::Automation::AutomationProperties::SetLabeledBy(chats_, title);
    chats_.ContainerContentChanging(
        [weak = weak_from_this()](controls::ListViewBase const&,
                                  controls::ContainerContentChangingEventArgs const& args) {
            if (args.InRecycleQueue()) return;
            const auto self = weak.lock();
            if (!self) return;
            const auto& rows = self->list_->chats().rows();
            const auto index = static_cast<std::size_t>(args.ItemIndex());
            if (index >= rows.size()) return;
            const auto& chat = rows[index];
            if (const auto grid = args.ItemContainer().ContentTemplateRoot().try_as<controls::Grid>())
                self->fillRow(grid, chat);
            nameRow(args.ItemContainer(),
                    {texts::title(chat.title),
                     chat.preview ? texts::day(chat.preview->sentAt) : winrt::hstring(),
                     chat.preview ? texts::preview(*chat.preview) : winrt::hstring(),
                     chat.unreadCount > 0 ? texts::unread(chat.unreadCount) : winrt::hstring()});
            args.Handled(true);
        });
    chats_.SelectionChanged(weakly(*this, [](ChatsView& self) {
        if (self.selecting_) return;
        const auto& rows = self.list_->chats().rows();
        const auto index = self.chats_.SelectedIndex();
        if (index >= 0 && static_cast<std::size_t>(index) < rows.size())
            self.open(rows[static_cast<std::size_t>(index)].id);
    }));
    controls::Grid::SetRow(chats_, 4);
    pane.Children().Append(chats_);

    loading_ = ring();
    loading_.HorizontalAlignment(xaml::HorizontalAlignment::Center);
    loading_.VerticalAlignment(xaml::VerticalAlignment::Center);
    controls::Grid::SetRow(loading_, 4);
    pane.Children().Append(loading_);

    empty_.Spacing(8);
    empty_.MaxWidth(300);
    empty_.Padding(xaml::ThicknessHelper::FromUniformLength(16));
    empty_.VerticalAlignment(xaml::VerticalAlignment::Center);
    auto none = heading(L"No chats yet");
    none.HorizontalAlignment(xaml::HorizontalAlignment::Center);
    empty_.Children().Append(none);
    auto hint = note(L"Create a group, or give someone your public key so they can invite you.");
    hint.TextAlignment(xaml::TextAlignment::Center);
    empty_.Children().Append(hint);
    controls::Grid::SetRow(empty_, 4);
    pane.Children().Append(empty_);

    // The room this device is in, whichever chat is open.
    roomBar_.BorderBrush(brush(L"DividerStrokeColorDefaultBrush"));
    roomBar_.BorderThickness(xaml::ThicknessHelper::FromLengths(0, 1, 0, 0));
    roomBar_.Padding(xaml::ThicknessHelper::FromLengths(8, 8, 8, 8));
    controls::Grid room;
    room.ColumnSpacing(8);
    room.ColumnDefinitions().Append(column(xaml::GridLengthHelper::FromValueAndType(1, xaml::GridUnitType::Star)));
    room.ColumnDefinitions().Append(column(xaml::GridLengthHelper::Auto()));
    controls::Button openRoom;
    openRoom.HorizontalAlignment(xaml::HorizontalAlignment::Stretch);
    openRoom.HorizontalContentAlignment(xaml::HorizontalAlignment::Left);
    roomTitle_ = label(L"");
    roomTitle_.TextWrapping(xaml::TextWrapping::NoWrap);
    roomTitle_.TextTrimming(xaml::TextTrimming::CharacterEllipsis);
    openRoom.Content(roomTitle_);
    openRoom.Click(weakly(*this, [](ChatsView& self) {
        if (const auto& voice = self.session_->voiceRoom()) self.open(voice->joinedGroupId());
    }));
    room.Children().Append(openRoom);
    if (const auto& voice = session_->voiceRoom()) {
        roomControls_ = voiceRoomControls(voice);
        const auto inRoom = roomControls_->element().as<xaml::FrameworkElement>();
        controls::Grid::SetColumn(inRoom, 1);
        room.Children().Append(inRoom);
    }
    roomBar_.Child(room);
    controls::Grid::SetRow(roomBar_, 5);
    pane.Children().Append(roomBar_);
    return pane;
}

void ChatsView::render() {
    showError(error_, *list_);
    const auto& setup = session_->pendingSetup();
    setup_.Visibility(visible(setup.has_value()));
    if (setup) setup_.Text(texts::setup(*setup));
    loading_.Visibility(visible(!list_->isLoaded()));
    empty_.Visibility(visible(list_->isLoaded() && list_->chats().size() == 0 &&
                              list_->invitations().size() == 0));
}

void ChatsView::renderInvitations() {
    const auto& invitations = list_->invitations().rows();
    invitations_.Children().Clear();
    invitations_.Visibility(visible(!invitations.empty()));
    if (invitations.empty()) return;
    invitations_.Children().Append(heading(L"Invitations"));
    const auto& answering = list_->answering();
    for (const auto& invitation : invitations) {
        controls::StackPanel item;
        item.Spacing(6);
        auto title = heading(texts::title(invitation.title));
        title.TextWrapping(xaml::TextWrapping::NoWrap);
        title.TextTrimming(xaml::TextTrimming::CharacterEllipsis);
        item.Children().Append(title);
        controls::StackPanel answers;
        answers.Orientation(controls::Orientation::Horizontal);
        answers.Spacing(8);
        auto accept = button(L"Accept", true);
        accept.IsEnabled(answering.empty());
        accept.Click(weakly(*this, [id = invitation.id](ChatsView& self) { self.list_->accept(id); }));
        answers.Children().Append(accept);
        auto decline = button(L"Decline");
        decline.IsEnabled(answering.empty());
        decline.Click(weakly(*this, [id = invitation.id](ChatsView& self) { self.list_->decline(id); }));
        answers.Children().Append(decline);
        if (answering == invitation.id) answers.Children().Append(ring(24));
        item.Children().Append(answers);
        invitations_.Children().Append(card(item));
    }
}

void ChatsView::renderRoom() {
    const auto& voice = session_->voiceRoom();
    const std::string groupId = voice ? voice->joinedGroupId() : std::string();
    roomBar_.Visibility(visible(!groupId.empty()));
    if (groupId.empty()) return;
    const auto& titles = list_->titles();
    const auto title = titles.find(groupId);
    roomTitle_.Text(title == titles.end() ? winrt::hstring(L"Voice room") : texts::title(title->second));
}

void ChatsView::syncChats(const RowChange& change) {
    const auto& rows = list_->chats().rows();
    const auto id = [&](std::size_t index) {
        return box_value(winrt::to_hstring(rows[index].id));
    };
    if (change.reset) {
        std::vector<IInspectable> ids;
        for (std::size_t i = 0; i < rows.size(); ++i) ids.push_back(id(i));
        items_.ReplaceAll(ids);
    } else {
        for (const auto index : change.changed)
            items_.SetAt(static_cast<uint32_t>(index), id(index));
        for (std::size_t i = rows.size() - change.appended; i < rows.size(); ++i)
            items_.Append(id(i));
    }
    selectOpen();
    render();
}

void ChatsView::fillRow(const controls::Grid& grid, const Chat& chat) const {
    grid.Children().Clear();
    grid.RowDefinitions().Clear();
    grid.ColumnDefinitions().Clear();
    grid.Padding(xaml::ThicknessHelper::FromLengths(0, 8, 0, 8));
    grid.RowSpacing(2);
    grid.ColumnSpacing(8);
    grid.RowDefinitions().Append(autoRow());
    grid.RowDefinitions().Append(autoRow());
    grid.ColumnDefinitions().Append(column(xaml::GridLengthHelper::FromValueAndType(1, xaml::GridUnitType::Star)));
    grid.ColumnDefinitions().Append(column(xaml::GridLengthHelper::Auto()));

    auto title = label(texts::title(chat.title),
                       chat.unreadCount > 0 ? L"BodyStrongTextBlockStyle" : L"BodyTextBlockStyle");
    title.TextWrapping(xaml::TextWrapping::NoWrap);
    title.TextTrimming(xaml::TextTrimming::CharacterEllipsis);
    grid.Children().Append(title);

    if (chat.preview) {
        auto day = label(texts::day(chat.preview->sentAt), L"CaptionTextBlockStyle");
        day.Foreground(brush(L"TextFillColorSecondaryBrush"));
        day.VerticalAlignment(xaml::VerticalAlignment::Center);
        controls::Grid::SetColumn(day, 1);
        grid.Children().Append(day);

        auto preview = label(texts::preview(*chat.preview));
        preview.Foreground(brush(L"TextFillColorSecondaryBrush"));
        preview.TextWrapping(xaml::TextWrapping::NoWrap);
        preview.TextTrimming(xaml::TextTrimming::CharacterEllipsis);
        preview.MaxLines(1);
        controls::Grid::SetRow(preview, 1);
        grid.Children().Append(preview);
    }
    if (chat.unreadCount > 0) {
        controls::Border badge;
        badge.Background(brush(L"AccentFillColorDefaultBrush"));
        badge.CornerRadius(xaml::CornerRadiusHelper::FromUniformRadius(10));
        badge.Padding(xaml::ThicknessHelper::FromLengths(6, 0, 6, 1));
        badge.VerticalAlignment(xaml::VerticalAlignment::Center);
        auto count = label(winrt::to_hstring(chat.unreadCount), L"CaptionTextBlockStyle");
        count.Foreground(brush(L"TextOnAccentFillColorPrimaryBrush"));
        count.FontWeight(winrt::Microsoft::UI::Text::FontWeights::SemiBold());
        badge.Child(count);
        controls::Grid::SetRow(badge, 1);
        controls::Grid::SetColumn(badge, 1);
        grid.Children().Append(badge);
    }
}

void ChatsView::open(const std::string& groupId) {
    if (groupId == openId_ && conversation_) return;
    auto model = session_->conversation(groupId);
    if (!model) return;
    openId_ = groupId;
    conversation_ = conversationView(session_, std::move(model));
    conversationHost_.Child(conversation_->element());
    pick_.Visibility(xaml::Visibility::Collapsed);
    selectOpen();
}

void ChatsView::selectOpen() {
    const auto& rows = list_->chats().rows();
    int32_t index = -1;
    for (std::size_t i = 0; i < rows.size(); ++i)
        if (rows[i].id == openId_) index = static_cast<int32_t>(i);
    if (chats_.SelectedIndex() == index) return;
    selecting_ = true;
    chats_.SelectedIndex(index);
    selecting_ = false;
}

}  // namespace

std::shared_ptr<View> chatsView(std::shared_ptr<kannu::win::SessionModel> session) {
    auto view = std::make_shared<ChatsView>(std::move(session));
    view->build();
    return view;
}

}  // namespace kannu::app
