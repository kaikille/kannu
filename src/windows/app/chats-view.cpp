#include "pch.h"

#include <limits>

#include "room-people.h"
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

constexpr double listWidth = 320;
constexpr double mapWidth = 320;
// What is left to a chat beside its map. In a window with less room the map takes its place.
constexpr double leastChatWidth = 280;

controls::RowDefinition autoRow() {
    controls::RowDefinition definition;
    definition.Height(xaml::GridLengthHelper::Auto());
    return definition;
}

// The chat list beside the open chat, as ChatsView.qml and ChatListView.qml on Linux.
class ChatsView final : public View, public std::enable_shared_from_this<ChatsView> {
public:
    ChatsView(std::shared_ptr<SessionModel> session, std::shared_ptr<WindowSight> window)
        : session_(std::move(session)), window_(std::move(window)), list_(session_->chatList()) {}

    void build();
    xaml::UIElement element() const override { return root_; }
    // In a room, and in a chat, whose voice room can be joined.
    bool showsMute() const override {
        return session_->voiceRoom() && (!openId_.empty() || !roomGroupId().empty());
    }

private:
    xaml::UIElement buildList();
    void render();
    void renderInvitations();
    void syncChats(const RowChange& change);
    std::string focusedId() const;
    controls::Primitives::SelectorItem itemOf(std::size_t chat) const;
    void showRow(const controls::Primitives::SelectorItem& item, const Chat& chat);
    void fillRow(const controls::Grid& grid, const Chat& chat);
    void renderPeople(const std::string& groupId = {});
    void showPeople(const controls::Primitives::SelectorItem& item, const Chat& chat);
    void open(const std::string& groupId);
    // Whether the window has too little room for a chat and its map beside each other.
    bool isMapAlone() const {
        return root_.ActualWidth() < listWidth + leastChatWidth + mapWidth;
    }
    void switchMap();
    void placeMap();
    void selectOpen();
    std::string roomGroupId() const;
    void renderRoom();
    void renderTalking();

    std::shared_ptr<SessionModel> session_;
    std::shared_ptr<WindowSight> window_;
    std::shared_ptr<ChatListModel> list_;
    controls::Grid root_;
    controls::InfoBar error_{nullptr};
    controls::TextBlock noConnection_{nullptr};
    controls::TextBlock setup_{nullptr};
    controls::StackPanel invitations_;
    std::string shownAnswering_;
    controls::ListView chats_;
    IObservableVector<IInspectable> items_{
        winrt::single_threaded_observable_vector<IInspectable>()};
    // The chat of each of them.
    std::vector<std::string> shownIds_;
    // By the row's grid, which the list hands from chat to chat.
    std::map<void*, RoomPeople> people_;
    controls::ProgressRing loading_{nullptr};
    controls::StackPanel empty_;
    controls::Grid chat_;
    controls::Border conversationHost_;
    controls::TextBlock pick_{nullptr};
    std::string openId_;
    std::shared_ptr<ChatView> conversation_;
    controls::Border mapHost_;
    std::shared_ptr<MapPanel> map_;
    bool selecting_ = false;
    controls::Border roomBar_;
    controls::Button openRoom_;
    controls::TextBlock roomTitle_{nullptr};
    controls::TextBlock roomState_{nullptr};
    std::shared_ptr<View> voiceControls_;
    std::shared_ptr<View> guestControls_;
    TalkingLine talking_;
    Connection sessionChanged_;
    Connection connectionChanged_;
    Connection listChanged_;
    Connection chatsChanged_;
    Connection invitationsChanged_;
    Connection voiceChanged_;
    Connection participantsChanged_;
    Connection speakingChanged_;
    Connection guestsChanged_;
    Connection voiceTalkingChanged_;
    Connection guestsTalkingChanged_;
    Connection choicesChanged_;
};

void ChatsView::build() {
    root_.ColumnDefinitions().Append(column(xaml::GridLengthHelper::FromPixels(listWidth)));
    root_.ColumnDefinitions().Append(column(xaml::GridLengthHelper::FromValueAndType(1, xaml::GridUnitType::Star)));
    root_.ColumnDefinitions().Append(column(xaml::GridLengthHelper::Auto()));

    controls::Border side;
    side.Style(style(L"KannuDividerStyle"));
    side.BorderThickness(xaml::ThicknessHelper::FromLengths(0, 0, 1, 0));
    side.Child(buildList());
    root_.Children().Append(side);

    controls::Grid::SetColumn(chat_, 1);
    pick_ = note(L"Pick a chat");
    pick_.HorizontalAlignment(xaml::HorizontalAlignment::Center);
    pick_.VerticalAlignment(xaml::VerticalAlignment::Center);
    chat_.Children().Append(pick_);
    chat_.Children().Append(conversationHost_);
    root_.Children().Append(chat_);
    mapHost_.Style(style(L"KannuDividerStyle"));
    root_.Children().Append(mapHost_);
    root_.SizeChanged(weakly(*this, [](ChatsView& self) { self.placeMap(); }));

    sessionChanged_ = Connection(session_, session_->changed,
                                 weakly(*this, [](ChatsView& self) { self.render(); }));
    if (const auto& connection = session_->connection())
        connectionChanged_ = Connection(connection, connection->changed,
                                        weakly(*this, [](ChatsView& self) { self.render(); }));
    listChanged_ = Connection(list_, list_->changed, weakly(*this, [](ChatsView& self) {
                                  self.render();
                                  if (self.shownAnswering_ != self.list_->answering())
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
    if (const auto& voice = session_->voiceRoom()) {
        voiceChanged_ = Connection(voice, voice->changed, weakly(*this, [](ChatsView& self) {
                                       self.renderRoom();
                                       self.renderPeople();
                                   }));
        const auto people = weakly(*this, [](ChatsView& self) {
            self.renderPeople(self.session_->voiceRoom()->joinedGroupId());
        });
        participantsChanged_ = Connection(voice, voice->participants().changed, people);
        speakingChanged_ = Connection(voice, voice->speakingChanged, people);
    }
    if (const auto& guests = session_->guestRooms())
        guestsChanged_ = Connection(guests, guests->changed,
                                    weakly(*this, [](ChatsView& self) { self.renderRoom(); }));
    const auto talking = weakly(*this, [](ChatsView& self) { self.renderTalking(); });
    if (const auto& voice = session_->voiceRoom())
        voiceTalkingChanged_ = Connection(voice, voice->talkingChanged, talking);
    if (const auto& guests = session_->guestRooms())
        guestsTalkingChanged_ = Connection(guests, guests->talkingChanged, talking);
    if (const auto& choices = session_->callChoices())
        choicesChanged_ = Connection(choices, choices->changed, talking);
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

    controls::StackPanel notices;
    noConnection_ = caption(texts::noConnection());
    setup_ = caption(L"");
    for (const auto& notice : {noConnection_, setup_}) {
        notice.TextWrapping(xaml::TextWrapping::Wrap);
        notice.Margin(xaml::ThicknessHelper::FromLengths(16, 0, 16, 8));
        notices.Children().Append(notice);
    }
    controls::Grid::SetRow(notices, 2);
    pane.Children().Append(notices);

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
            self->showRow(args.ItemContainer(), rows[index]);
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
    roomBar_.Style(style(L"KannuDividerStyle"));
    roomBar_.BorderThickness(xaml::ThicknessHelper::FromLengths(0, 1, 0, 0));
    roomBar_.Padding(xaml::ThicknessHelper::FromLengths(8, 8, 8, 8));
    controls::StackPanel room;
    room.Spacing(8);
    openRoom_.HorizontalAlignment(xaml::HorizontalAlignment::Stretch);
    openRoom_.HorizontalContentAlignment(xaml::HorizontalAlignment::Left);
    roomTitle_ = label(L"");
    roomTitle_.TextWrapping(xaml::TextWrapping::NoWrap);
    roomTitle_.TextTrimming(xaml::TextTrimming::CharacterEllipsis);
    roomState_ = caption(L"");
    roomState_.TextTrimming(xaml::TextTrimming::CharacterEllipsis);
    controls::StackPanel named;
    named.Children().Append(roomTitle_);
    named.Children().Append(roomState_);
    openRoom_.Content(named);
    openRoom_.Click(weakly(*this, [](ChatsView& self) { self.open(self.roomGroupId()); }));
    room.Children().Append(openRoom_);
    if (const auto& voice = session_->voiceRoom()) voiceControls_ = voiceRoomControls(voice);
    if (const auto& guests = session_->guestRooms()) guestControls_ = guestRoomControls(guests);
    for (const auto& each : {voiceControls_, guestControls_}) {
        if (!each) continue;
        const auto inRoom = each->element().as<xaml::FrameworkElement>();
        inRoom.HorizontalAlignment(xaml::HorizontalAlignment::Right);
        room.Children().Append(inRoom);
    }
    room.Children().Append(talking_.element());
    roomBar_.Child(room);
    controls::Grid::SetRow(roomBar_, 5);
    pane.Children().Append(roomBar_);
    return pane;
}

void ChatsView::render() {
    showError(error_, *list_);
    const auto& connection = session_->connection();
    noConnection_.Visibility(visible(connection && connection->isLost()));
    const auto& setup = session_->pendingSetup();
    setup_.Visibility(visible(setup.has_value()));
    if (setup) setup_.Text(texts::setup(*setup));
    loading_.Visibility(visible(!list_->isLoaded()));
    empty_.Visibility(visible(list_->isLoaded() && list_->chats().size() == 0 &&
                              list_->invitations().size() == 0));
}

// Makes the buttons anew, so it runs only when what they show has changed: a click under way and
// the keyboard's focus are lost with them.
void ChatsView::renderInvitations() {
    shownAnswering_ = list_->answering();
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

// The group whose voice or guest room this device is in. It is in one at a time.
std::string ChatsView::roomGroupId() const {
    const auto& voice = session_->voiceRoom();
    if (voice && !voice->joinedGroupId().empty()) return voice->joinedGroupId();
    const auto& guests = session_->guestRooms();
    return guests ? guests->joinedGroupId() : std::string();
}

void ChatsView::renderRoom() {
    const std::string groupId = roomGroupId();
    roomBar_.Visibility(visible(!groupId.empty()));
    if (groupId.empty()) return;
    const auto& voice = session_->voiceRoom();
    const bool isVoice = voice && voice->joinedGroupId() == groupId;
    if (voiceControls_) voiceControls_->element().Visibility(visible(isVoice));
    if (guestControls_) guestControls_->element().Visibility(visible(!isVoice));
    const winrt::hstring kind = isVoice ? L"Voice room" : L"Guest room";
    const auto& titles = list_->titles();
    const auto found = titles.find(groupId);
    const auto title = found == titles.end() ? winrt::hstring() : texts::title(found->second);
    roomTitle_.Text(title);
    roomTitle_.Visibility(visible(!title.empty()));
    const auto connection =
        isVoice ? voice->connection() : session_->guestRooms()->connection();
    const auto state = texts::call(kind, connection);
    roomState_.Text(state);
    roomState_.Style(style(connection == RoomConnection::incomplete ? L"KannuWarningCaptionStyle"
                                                                    : L"KannuCaptionStyle"));
    controls::ToolTipService::SetToolTip(openRoom_, box_value(title.empty() ? kind : title));
    using Automation = xaml::Automation::AutomationProperties;
    Automation::SetName(openRoom_, title.empty() ? kind : title + L", " + kind);
    Automation::SetHelpText(openRoom_, state);
    renderTalking();
}

void ChatsView::renderTalking() {
    const auto show = [this](const auto& rooms) {
        const bool isHere = rooms && !rooms->joinedGroupId().empty();
        if (isHere)
            talking_.show(session_->callChoices().get(), isHere, rooms->talking(),
                          rooms->isMuted(), rooms->isDeafened());
        return isHere;
    };
    // Outside both, the whole bar is hidden.
    if (!show(session_->voiceRoom())) show(session_->guestRooms());
}

// Takes out and puts in only the chats that moved, came or went, and fills the others where they
// stand, so that the keyboard stays on its chat and not on a place in the list.
void ChatsView::syncChats(const RowChange& change) {
    const auto& rows = list_->chats().rows();
    std::vector<std::string> ids;
    for (const auto& chat : rows) ids.push_back(chat.id);
    const auto focused = focusedId();
    selecting_ = true;
    for (const auto& step :
         kannu::win::rowSteps(shownIds_, ids, focused.empty() ? openId_ : focused)) {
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
    selectOpen();
    render();
    if (focused.empty() || focusedId() == focused) return;
    // WinUI moves the keyboard to the selected chat as the rows change.
    chats_.UpdateLayout();
    const auto row = std::ranges::find(shownIds_, focused);
    if (row == shownIds_.end()) return;
    if (const auto item = itemOf(static_cast<std::size_t>(row - shownIds_.begin())))
        item.Focus(xaml::FocusState::Programmatic);
}

// Null for a chat out of sight, which is filled when it gets one.
controls::Primitives::SelectorItem ChatsView::itemOf(std::size_t chat) const {
    return chats_.ContainerFromIndex(static_cast<int32_t>(chat))
        .try_as<controls::Primitives::SelectorItem>();
}

// The chat that the keyboard is on, if it is on one.
std::string ChatsView::focusedId() const {
    if (!root_.XamlRoot()) return {};
    const auto item = xaml::Input::FocusManager::GetFocusedElement(root_.XamlRoot())
                          .try_as<controls::ListViewItem>();
    const int32_t index = item ? chats_.IndexFromContainer(item) : -1;
    if (index < 0 || static_cast<std::size_t>(index) >= shownIds_.size()) return {};
    return shownIds_[static_cast<std::size_t>(index)];
}

void ChatsView::showRow(const controls::Primitives::SelectorItem& item, const Chat& chat) {
    if (const auto grid = item.ContentTemplateRoot().try_as<controls::Grid>()) fillRow(grid, chat);
    showPeople(item, chat);
}

// Who is in the voice rooms, under every chat or under one group's.
void ChatsView::renderPeople(const std::string& groupId) {
    const auto& rows = list_->chats().rows();
    for (std::size_t i = 0; i < rows.size(); ++i) {
        if (!groupId.empty() && rows[i].id != groupId) continue;
        if (const auto item = itemOf(i)) showPeople(item, rows[i]);
    }
}

// The people in a chat's voice room, under it, and the row's name, which has them last.
void ChatsView::showPeople(const controls::Primitives::SelectorItem& item, const Chat& chat) {
    winrt::hstring inRoom;
    const auto grid = item.ContentTemplateRoot().try_as<controls::Grid>();
    if (const auto& voice = session_->voiceRoom(); voice && grid) {
        auto& people = people_[winrt::get_abi(grid)];
        people.show(*voice, chat.id);
        inRoom = people.spoken();
    }
    nameRow(item, {texts::title(chat.title),
                   chat.preview ? texts::day(chat.preview->sentAt) : winrt::hstring(),
                   texts::lastLine(chat),
                   chat.unreadCount > 0 ? texts::unread(chat.unreadCount) : winrt::hstring(),
                   inRoom});
}

void ChatsView::fillRow(const controls::Grid& grid, const Chat& chat) {
    grid.Children().Clear();
    grid.RowDefinitions().Clear();
    grid.ColumnDefinitions().Clear();
    grid.Padding(xaml::ThicknessHelper::FromLengths(0, 8, 0, 8));
    grid.ColumnSpacing(8);
    for (int i = 0; i < 3; ++i) grid.RowDefinitions().Append(autoRow());
    grid.ColumnDefinitions().Append(column(xaml::GridLengthHelper::FromValueAndType(1, xaml::GridUnitType::Star)));
    grid.ColumnDefinitions().Append(column(xaml::GridLengthHelper::Auto()));

    auto title = label(texts::title(chat.title),
                       chat.unreadCount > 0 ? L"BodyStrongTextBlockStyle" : L"BodyTextBlockStyle");
    title.TextWrapping(xaml::TextWrapping::NoWrap);
    title.TextTrimming(xaml::TextTrimming::CharacterEllipsis);
    grid.Children().Append(title);

    if (chat.preview) {
        auto day = caption(texts::day(chat.preview->sentAt));
        day.VerticalAlignment(xaml::VerticalAlignment::Center);
        controls::Grid::SetColumn(day, 1);
        grid.Children().Append(day);
    }
    if (const auto line = texts::lastLine(chat); !line.empty()) {
        auto preview = note(line);
        preview.TextWrapping(xaml::TextWrapping::NoWrap);
        preview.TextTrimming(xaml::TextTrimming::CharacterEllipsis);
        preview.MaxLines(1);
        // Not the grid's spacing, which stays above a row that is empty.
        preview.Margin(xaml::ThicknessHelper::FromLengths(0, 2, 0, 0));
        controls::Grid::SetRow(preview, 1);
        grid.Children().Append(preview);
    }
    if (chat.unreadCount > 0) {
        controls::Border badge;
        badge.Style(style(L"KannuBadgeStyle"));
        badge.VerticalAlignment(xaml::VerticalAlignment::Center);
        badge.Margin(xaml::ThicknessHelper::FromLengths(0, 2, 0, 0));
        badge.Child(label(winrt::to_hstring(chat.unreadCount), L"KannuBadgeTextStyle"));
        controls::Grid::SetRow(badge, 1);
        controls::Grid::SetColumn(badge, 1);
        grid.Children().Append(badge);
    }
    const auto people = people_[winrt::get_abi(grid)].element();
    controls::Grid::SetRow(people, 2);
    controls::Grid::SetColumnSpan(people, 2);
    grid.Children().Append(people);
}

void ChatsView::open(const std::string& groupId) {
    if (groupId == openId_ && conversation_) return;
    auto model = session_->conversation(groupId);
    if (!model) return;
    if (map_) switchMap();
    openId_ = groupId;
    conversation_ = conversationView(session_, std::move(model), window_,
                                     weakly(*this, [](ChatsView& self) { self.switchMap(); }));
    conversationHost_.Child(conversation_->element());
    pick_.Visibility(xaml::Visibility::Collapsed);
    selectOpen();
}

// Opens the open chat's map, or closes it.
void ChatsView::switchMap() {
    if (map_) {
        mapHost_.Child(nullptr);
        map_.reset();
    } else if (auto model = session_->map(openId_)) {
        map_ = mapPanel(std::move(model), isMapAlone(),
                        weakly(*this, [](ChatsView& self) { self.switchMap(); }));
        mapHost_.Child(map_->element());
    }
    placeMap();
}

void ChatsView::placeMap() {
    if (!conversation_) return;
    const bool isAlone = isMapAlone();
    const bool isOpen = map_ != nullptr;
    mapHost_.Visibility(visible(isOpen));
    controls::Grid::SetColumn(mapHost_, isAlone ? 1 : 2);
    mapHost_.Width(isAlone ? std::numeric_limits<double>::quiet_NaN() : mapWidth);
    mapHost_.BorderThickness(xaml::ThicknessHelper::FromLengths(isAlone ? 0 : 1, 0, 0, 0));
    if (map_) map_->setAlone(isAlone);
    chat_.Visibility(visible(!isOpen || !isAlone));
    conversation_->setMap(isOpen, isAlone);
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

std::shared_ptr<View> chatsView(std::shared_ptr<kannu::win::SessionModel> session,
                                std::shared_ptr<WindowSight> window) {
    auto view = std::make_shared<ChatsView>(std::move(session), std::move(window));
    view->build();
    return view;
}

}  // namespace kannu::app
