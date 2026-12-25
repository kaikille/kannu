#include "pch.h"

#include "texts.h"
#include "ui.h"
#include "views.h"

namespace kannu::app {

namespace {

using kannu::win::AudioDevicesModel;
using kannu::win::CallChoicesModel;
using kannu::win::GuestRoomsModel;
using kannu::win::VoiceRoomModel;
using Automation = xaml::Automation::AutomationProperties;

class GuestRoomControls final : public View,
                                public std::enable_shared_from_this<GuestRoomControls> {
public:
    explicit GuestRoomControls(std::shared_ptr<GuestRoomsModel> guests)
        : guests_(std::move(guests)) {}

    void build(std::shared_ptr<AudioDevicesModel> devices,
               std::shared_ptr<CallChoicesModel> choices);
    xaml::UIElement element() const override { return root_; }

private:
    void render() { showMicrophone(mute_, guests_->isMuted()); }

    std::shared_ptr<GuestRoomsModel> guests_;
    controls::StackPanel root_;
    controls::Button mute_;
    std::shared_ptr<View> devices_;
    Connection changed_;
};

void GuestRoomControls::build(std::shared_ptr<AudioDevicesModel> devices,
                              std::shared_ptr<CallChoicesModel> choices) {
    root_.Orientation(controls::Orientation::Horizontal);
    root_.Spacing(8);
    root_.VerticalAlignment(xaml::VerticalAlignment::Center);
    mute_.Click(weakly(*this, [](GuestRoomControls& self) {
        self.guests_->setMuted(!self.guests_->isMuted());
    }));
    root_.Children().Append(mute_);
    if (devices) {
        devices_ = audioDevicesButton(std::move(devices), std::move(choices));
        root_.Children().Append(devices_->element());
    }
    auto leave = button(L"Leave");
    leave.Click(weakly(*this, [](GuestRoomControls& self) {
        leavingGuestRoom(self.root_.XamlRoot(), self.guests_, L"End the room",
                         [guests = self.guests_] { guests->leave(); });
    }));
    root_.Children().Append(leave);
    auto end = button(L"End");
    const winrt::hstring ends = L"End the room for everyone";
    controls::ToolTipService::SetToolTip(end, winrt::box_value(ends));
    Automation::SetHelpText(end, ends);
    end.Click(weakly(*this, [](GuestRoomControls& self) { self.guests_->end(); }));
    root_.Children().Append(end);
    changed_ = Connection(guests_, guests_->changed,
                          weakly(*this, [](GuestRoomControls& self) { self.render(); }));
    render();
}

// The group's guest room, under its voice room, as GuestRoomBar.qml on Linux.
class GuestRoomBar final : public RoomBar, public std::enable_shared_from_this<GuestRoomBar> {
public:
    GuestRoomBar(std::shared_ptr<GuestRoomsModel> guests, std::shared_ptr<VoiceRoomModel> voice,
                 std::shared_ptr<AudioDevicesModel> devices,
                 std::shared_ptr<CallChoicesModel> choices, std::string groupId)
        : guests_(std::move(guests)),
          voice_(std::move(voice)),
          devices_(std::move(devices)),
          choices_(std::move(choices)),
          groupId_(std::move(groupId)) {}

    void build();
    xaml::UIElement element() const override { return root_; }
    void setCanJoinRoom(bool canJoinRoom) override {
        if (std::exchange(canJoinRoom_, canJoinRoom) != canJoinRoom) render();
    }

private:
    struct Row {
        std::string id;
        std::optional<GuestRoomCall::Participant> shown;
        controls::ListViewItem item;
        controls::TextBlock name{nullptr};
        controls::TextBlock member{nullptr};
        controls::TextBlock link{nullptr};
        controls::Button silence;
        controls::Button remove;
        std::optional<VolumeSlider> volume;
    };

    bool isHere() const { return guests_->joinedGroupId() == groupId_; }
    void buildLink();
    void render();
    void renderTalking();
    void renderParticipants();
    Row makeRow(const std::string& id);
    void fillRow(Row& row, const GuestRoomCall::Participant& participant);

    std::shared_ptr<GuestRoomsModel> guests_;
    std::shared_ptr<VoiceRoomModel> voice_;
    std::shared_ptr<AudioDevicesModel> devices_;
    std::shared_ptr<CallChoicesModel> choices_;
    std::string groupId_;
    bool canJoinRoom_ = false;
    controls::Border root_;
    controls::InfoBar error_{nullptr};
    std::shared_ptr<View> controls_;
    controls::Button join_{nullptr};
    controls::Button make_{nullptr};
    controls::TextBlock replaced_{nullptr};
    TalkingLine talking_;
    controls::Grid linkRow_;
    controls::TextBox link_{nullptr};
    controls::TextBlock notCopied_{nullptr};
    controls::TextBlock open_{nullptr};
    controls::TextBlock alone_{nullptr};
    controls::ListView participants_;
    std::vector<Row> rows_;
    controls::TextBlock elsewhere_{nullptr};
    Connection changed_;
    Connection participantsChanged_;
    Connection voiceChanged_;
    Connection devicesChanged_;
    Connection talkingChanged_;
    Connection choicesChanged_;
};

void GuestRoomBar::build() {
    root_.Style(style(L"KannuDividerStyle"));
    root_.BorderThickness(xaml::ThicknessHelper::FromLengths(0, 0, 0, 1));
    root_.Padding(xaml::ThicknessHelper::FromLengths(16, 8, 16, 8));
    const auto star = xaml::GridLengthHelper::FromValueAndType(1, xaml::GridUnitType::Star);
    const auto fit = xaml::GridLengthHelper::Auto();

    controls::StackPanel panel;
    panel.Spacing(4);
    controls::Grid top;
    top.ColumnSpacing(8);
    top.ColumnDefinitions().Append(column(star));
    top.ColumnDefinitions().Append(column(fit));
    auto title = label(L"Guest room", L"BodyStrongTextBlockStyle");
    title.TextWrapping(xaml::TextWrapping::NoWrap);
    title.TextTrimming(xaml::TextTrimming::CharacterEllipsis);
    title.VerticalAlignment(xaml::VerticalAlignment::Center);
    top.Children().Append(title);
    controls_ = guestRoomControls(guests_, devices_, choices_);
    join_ = button(L"Join", true);
    Automation::SetName(join_, L"Join the guest room");
    join_.Click(weakly(*this, [](GuestRoomBar& self) {
        leavingGuestRoom(
            self.root_.XamlRoot(), self.guests_, L"End the room and join",
            [guests = self.guests_, groupId = self.groupId_] { guests->join(groupId); });
    }));
    make_ = button(L"Make a guest room");
    make_.Click(weakly(*this, [](GuestRoomBar& self) {
        leavingGuestRoom(
            self.root_.XamlRoot(), self.guests_, L"End the room and make one",
            [guests = self.guests_, groupId = self.groupId_] { guests->make(groupId); });
    }));
    for (const auto& each :
         {controls_->element().as<xaml::FrameworkElement>(), join_.as<xaml::FrameworkElement>(),
          make_.as<xaml::FrameworkElement>()}) {
        controls::Grid::SetColumn(each, 1);
        top.Children().Append(each);
    }
    panel.Children().Append(top);

    error_ = errorBar(std::weak_ptr<kannu::win::ViewModel>(guests_));
    panel.Children().Append(error_);
    replaced_ = caption(L"");
    replaced_.TextWrapping(xaml::TextWrapping::Wrap);
    panel.Children().Append(replaced_);
    panel.Children().Append(talking_.element());

    panel.Children().Append(linkRow_);
    notCopied_ = warning(L"");
    notCopied_.Visibility(visible(false));
    panel.Children().Append(notCopied_);

    open_ = caption(L"Whoever has the link can join until the room is ended.");
    open_.TextWrapping(xaml::TextWrapping::Wrap);
    panel.Children().Append(open_);
    alone_ = caption(L"Nobody else is here yet.");
    panel.Children().Append(alone_);

    // Four rows and a half, so that a room of eight others leaves space for the messages.
    participants_.MaxHeight(180);
    participants_.SelectionMode(controls::ListViewSelectionMode::None);
    for (const auto* key : {L"ListViewItemBackgroundPointerOver", L"ListViewItemBackgroundPressed"})
        participants_.Resources().Insert(
            winrt::box_value(key),
            xaml::Media::SolidColorBrush(winrt::Microsoft::UI::Colors::Transparent()));
    Automation::SetName(participants_, L"In the guest room");
    panel.Children().Append(participants_);

    elsewhere_ = caption(L"");
    elsewhere_.TextWrapping(xaml::TextWrapping::Wrap);
    panel.Children().Append(elsewhere_);
    root_.Child(panel);

    changed_ = Connection(guests_, guests_->changed,
                          weakly(*this, [](GuestRoomBar& self) { self.render(); }));
    participantsChanged_ =
        Connection(guests_, guests_->participants().changed,
                   weakly(*this, [](GuestRoomBar& self) { self.renderParticipants(); }));
    if (voice_)
        voiceChanged_ = Connection(voice_, voice_->changed,
                                   weakly(*this, [](GuestRoomBar& self) { self.render(); }));
    if (devices_)
        devicesChanged_ = Connection(devices_, devices_->changed,
                                     weakly(*this, [](GuestRoomBar& self) { self.render(); }));
    talkingChanged_ =
        Connection(guests_, guests_->talkingChanged,
                   weakly(*this, [](GuestRoomBar& self) { self.renderTalking(); }));
    if (choices_)
        choicesChanged_ =
            Connection(choices_, choices_->changed,
                       weakly(*this, [](GuestRoomBar& self) { self.renderTalking(); }));
    render();
}

// Called once there is a link to show: the text of a field made earlier keeps the old colour when
// Windows' theme changes before the field first shows.
void GuestRoomBar::buildLink() {
    linkRow_.ColumnSpacing(8);
    linkRow_.ColumnDefinitions().Append(
        column(xaml::GridLengthHelper::FromValueAndType(1, xaml::GridUnitType::Star)));
    linkRow_.ColumnDefinitions().Append(column(xaml::GridLengthHelper::Auto()));
    link_ = controls::TextBox();
    link_.IsReadOnly(true);
    link_.FontFamily(xaml::Media::FontFamily(L"Cascadia Mono, Consolas"));
    Automation::SetName(link_, L"Link to the guest room");
    // The field's own copy would put the link into the clipboard's history.
    link_.CopyingToClipboard([weak = weak_from_this()](controls::TextBox const& field,
                                                       const auto& args) {
        args.Handled(true);
        const auto self = weak.lock();
        if (self && !field.SelectedText().empty())
            kannu::app::copy(field.SelectedText().c_str(), CopiedText::secret,
                             self->notCopied_);
    });
    linkRow_.Children().Append(link_);
    controls::Button copy;
    showIcon(copy, L"\xE8C8", false, L"Copy link");
    copy.VerticalAlignment(xaml::VerticalAlignment::Stretch);
    copy.Click(weakly(*this, [](GuestRoomBar& self) {
        kannu::app::copy(self.link_.Text().c_str(), CopiedText::secret, self.notCopied_);
    }));
    controls::Grid::SetColumn(copy, 1);
    linkRow_.Children().Append(copy);
}

void GuestRoomBar::render() {
    showError(error_, *guests_, guests_->errorGroupId() == groupId_);
    const bool here = isHere();
    const auto link = winrt::to_hstring(guests_->link(groupId_));
    controls_->element().Visibility(visible(here));
    showReplacedDevices(replaced_, devices_, here);
    join_.Visibility(visible(!here && !link.empty()));
    const bool isOpening = voice_ && voice_->isOpeningRoom();
    join_.IsEnabled(!isOpening);
    make_.Visibility(visible(!here && link.empty()));
    make_.IsEnabled(canJoinRoom_ && !isOpening);
    if (!link_ && !link.empty()) buildLink();
    linkRow_.Visibility(visible(!link.empty()));
    if (link_ && link_.Text() != link) {
        link_.Text(link);
        notCopied_.Visibility(visible(false));
    }
    open_.Visibility(visible(here));
    const bool inGuests = !guests_->joinedGroupId().empty();
    const bool inVoice = voice_ && !voice_->joinedGroupId().empty();
    elsewhere_.Visibility(visible(!here && (inGuests || inVoice)));
    elsewhere_.Text(inGuests ? L"Joining here leaves the guest room you are in."
                             : L"Joining here leaves the voice room you are in.");
    renderTalking();
    renderParticipants();
}

void GuestRoomBar::renderTalking() {
    talking_.show(choices_.get(), isHere(), guests_->talking(), guests_->isMuted());
}

// Leaves every row where it stands and puts newcomers last, so that the keyboard's focus, the
// scrolling and a click under way survive whoever comes, goes or takes another name.
void GuestRoomBar::renderParticipants() {
    static const std::vector<GuestRoomCall::Participant> nobody;
    const auto& present = isHere() ? guests_->participants().rows() : nobody;
    alone_.Visibility(visible(isHere() && present.empty()));
    std::optional<std::size_t> focused;
    for (std::size_t i = rows_.size(); i-- > 0;) {
        if (std::any_of(present.begin(), present.end(),
                        [&](const auto& participant) { return participant.id == rows_[i].id; }))
            continue;
        if (hasFocus(rows_[i].item)) focused = i;
        else if (focused) --*focused;
        rows_.erase(rows_.begin() + static_cast<std::ptrdiff_t>(i));
        participants_.Items().RemoveAt(static_cast<uint32_t>(i));
    }
    for (const auto& participant : present) {
        auto row = std::find_if(rows_.begin(), rows_.end(),
                                [&](const Row& each) { return each.id == participant.id; });
        if (row == rows_.end()) {
            rows_.push_back(makeRow(participant.id));
            row = std::prev(rows_.end());
            participants_.Items().Append(row->item);
        }
        fillRow(*row, participant);
    }
    // The row and not its button, so that a second press removes nobody else.
    if (focused && !rows_.empty())
        rows_[std::min(*focused, rows_.size() - 1)].item.Focus(xaml::FocusState::Programmatic);
    else if (focused && isHere() && link_)
        link_.Focus(xaml::FocusState::Programmatic);
    // Last, since hiding the list takes the keyboard out of it.
    participants_.Visibility(visible(!present.empty()));
}

GuestRoomBar::Row GuestRoomBar::makeRow(const std::string& id) {
    Row row;
    row.id = id;
    controls::Grid line;
    line.ColumnDefinitions().Append(
        column(xaml::GridLengthHelper::FromValueAndType(1, xaml::GridUnitType::Star)));
    for (int i = 0; i < 4; ++i)
        line.ColumnDefinitions().Append(column(xaml::GridLengthHelper::Auto()));
    row.name = label(L"");
    row.name.TextWrapping(xaml::TextWrapping::NoWrap);
    row.name.MaxLines(1);
    row.name.TextTrimming(xaml::TextTrimming::CharacterEllipsis);
    row.member = caption(L"Member of the group");
    row.link = caption(L"");
    row.silence.Click(weakly(*this, [id](GuestRoomBar& self) {
        for (const auto& participant : self.guests_->participants().rows())
            if (participant.id == id) return self.guests_->setSilenced(id, !participant.isSilenced);
    }));
    row.remove.Click(weakly(*this, [id](GuestRoomBar& self) { self.guests_->remove(id); }));
    int32_t place = 0;
    for (const auto& each : {row.name.as<xaml::FrameworkElement>(),
                             row.member.as<xaml::FrameworkElement>(),
                             row.link.as<xaml::FrameworkElement>(),
                             row.silence.as<xaml::FrameworkElement>(),
                             row.remove.as<xaml::FrameworkElement>()}) {
        each.VerticalAlignment(xaml::VerticalAlignment::Center);
        // Not the grid's spacing, which stays around a column whose control is hidden.
        each.Margin(xaml::ThicknessHelper::FromLengths(place == 0 ? 0 : 8, 0, 0, 0));
        controls::Grid::SetColumn(each, place++);
        line.Children().Append(each);
    }
    row.volume.emplace([guests = guests_, id](int percent) { guests->setVolume(id, percent); });
    row.volume->addTo(line, place);
    row.item.Content(line);
    row.item.Padding(xaml::ThicknessHelper::FromLengths(0, 2, 0, 2));
    row.item.HorizontalContentAlignment(xaml::HorizontalAlignment::Stretch);
    return row;
}

void GuestRoomBar::fillRow(Row& row, const GuestRoomCall::Participant& participant) {
    if (row.shown == participant) return;
    row.shown = participant;
    const auto name = texts::guest(participant);
    const auto link = texts::link(participant.link);
    row.name.Text(name);
    row.member.Visibility(visible(participant.isHost));
    row.link.Text(link);
    row.link.Style(style(participant.link == CallLinkState::failed ? L"KannuWarningCaptionStyle"
                                                                   : L"KannuCaptionStyle"));
    const bool silenced = participant.isSilenced;
    row.silence.Visibility(visible(!participant.isHost));
    row.remove.Visibility(visible(!participant.isHost));
    const winrt::hstring silences = silenced ? L"Unmute guest" : L"Mute guest";
    // The loudspeaker, crossed out while the guest is muted, and a circle with a line.
    showIcon(row.silence, silenced ? L"\xE74F" : L"\xE767", silenced, silences,
             silences + L" " + name);
    showIcon(row.remove, L"\xECC9", false, L"Remove guest", L"Remove guest " + name);
    row.volume->show(guests_->volume(participant.id), name);
    nameRow(row.item, {name, participant.isHost ? L"Member of the group" : L"", link,
                       silenced ? L"Muted" : L""});
}

}  // namespace

std::shared_ptr<View> guestRoomControls(
    std::shared_ptr<kannu::win::GuestRoomsModel> guests,
    std::shared_ptr<kannu::win::AudioDevicesModel> devices,
    std::shared_ptr<kannu::win::CallChoicesModel> choices) {
    auto view = std::make_shared<GuestRoomControls>(std::move(guests));
    view->build(std::move(devices), std::move(choices));
    return view;
}

std::shared_ptr<RoomBar> guestRoomBar(std::shared_ptr<kannu::win::GuestRoomsModel> guests,
                                      std::shared_ptr<kannu::win::VoiceRoomModel> voice,
                                      std::shared_ptr<kannu::win::AudioDevicesModel> devices,
                                      std::shared_ptr<kannu::win::CallChoicesModel> choices,
                                      std::string groupId) {
    auto view = std::make_shared<GuestRoomBar>(std::move(guests), std::move(voice),
                                               std::move(devices), std::move(choices),
                                               std::move(groupId));
    view->build();
    return view;
}

}  // namespace kannu::app
