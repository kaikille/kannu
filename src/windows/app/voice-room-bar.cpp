#include "pch.h"

#include "texts.h"
#include "ui.h"
#include "views.h"

namespace kannu::app {

namespace {

using kannu::win::GuestRoomsModel;
using kannu::win::VoiceRoomModel;

class VoiceRoomControls final : public View,
                                public std::enable_shared_from_this<VoiceRoomControls> {
public:
    explicit VoiceRoomControls(std::shared_ptr<VoiceRoomModel> voice) : voice_(std::move(voice)) {}

    void build();
    xaml::UIElement element() const override { return root_; }

private:
    void render();

    std::shared_ptr<VoiceRoomModel> voice_;
    controls::StackPanel root_;
    controls::Button mute_;
    Connection changed_;
};

void VoiceRoomControls::build() {
    root_.Orientation(controls::Orientation::Horizontal);
    root_.Spacing(8);
    root_.VerticalAlignment(xaml::VerticalAlignment::Center);
    mute_.Click(weakly(*this, [](VoiceRoomControls& self) {
        self.voice_->setMuted(!self.voice_->isMuted());
    }));
    root_.Children().Append(mute_);
    auto leave = button(L"Leave");
    leave.Click(weakly(*this, [](VoiceRoomControls& self) { self.voice_->leave(); }));
    root_.Children().Append(leave);
    changed_ = Connection(voice_, voice_->changed,
                          weakly(*this, [](VoiceRoomControls& self) { self.render(); }));
    render();
}

void VoiceRoomControls::render() { showMicrophone(mute_, voice_->isMuted()); }

// The group's voice room, above its messages, as VoiceRoomBar.qml on Linux.
class VoiceRoomBar final : public RoomBar, public std::enable_shared_from_this<VoiceRoomBar> {
public:
    VoiceRoomBar(std::shared_ptr<VoiceRoomModel> voice, std::shared_ptr<GuestRoomsModel> guests,
                 std::string groupId)
        : voice_(std::move(voice)), guests_(std::move(guests)), groupId_(std::move(groupId)) {}

    void build();
    xaml::UIElement element() const override { return root_; }
    void setCanJoinRoom(bool canJoinRoom) override {
        if (std::exchange(canJoinRoom_, canJoinRoom) != canJoinRoom) render();
    }

private:
    bool isHere() const { return voice_->joinedGroupId() == groupId_; }
    void render();
    void renderParticipants();

    std::shared_ptr<VoiceRoomModel> voice_;
    std::shared_ptr<GuestRoomsModel> guests_;
    std::string groupId_;
    bool canJoinRoom_ = false;
    controls::Border root_;
    controls::InfoBar error_{nullptr};
    std::shared_ptr<View> controls_;
    controls::Button join_{nullptr};
    controls::TextBlock alone_{nullptr};
    controls::StackPanel participants_;
    controls::TextBlock seen_{nullptr};
    controls::TextBlock elsewhere_{nullptr};
    Connection changed_;
    Connection participantsChanged_;
    Connection guestsChanged_;
};

void VoiceRoomBar::build() {
    root_.Style(style(L"KannuDividerStyle"));
    root_.BorderThickness(xaml::ThicknessHelper::FromLengths(0, 1, 0, 1));
    root_.Padding(xaml::ThicknessHelper::FromLengths(16, 8, 16, 8));

    controls::StackPanel panel;
    panel.Spacing(4);
    controls::Grid top;
    top.ColumnSpacing(8);
    top.ColumnDefinitions().Append(
        column(xaml::GridLengthHelper::FromValueAndType(1, xaml::GridUnitType::Star)));
    top.ColumnDefinitions().Append(column(xaml::GridLengthHelper::Auto()));
    auto title = label(L"Voice room", L"BodyStrongTextBlockStyle");
    title.TextWrapping(xaml::TextWrapping::NoWrap);
    title.TextTrimming(xaml::TextTrimming::CharacterEllipsis);
    title.VerticalAlignment(xaml::VerticalAlignment::Center);
    top.Children().Append(title);
    controls_ = voiceRoomControls(voice_);
    const auto inRoom = controls_->element().as<xaml::FrameworkElement>();
    controls::Grid::SetColumn(inRoom, 1);
    top.Children().Append(inRoom);
    join_ = button(L"Join", true);
    xaml::Automation::AutomationProperties::SetName(join_, L"Join the voice room");
    join_.Click(weakly(*this, [](VoiceRoomBar& self) {
        leavingGuestRoom(self.root_.XamlRoot(), self.guests_, L"End the room and join",
                         [voice = self.voice_, groupId = self.groupId_] { voice->join(groupId); });
    }));
    controls::Grid::SetColumn(join_, 1);
    top.Children().Append(join_);
    panel.Children().Append(top);

    error_ = errorBar(std::weak_ptr<kannu::win::ViewModel>(voice_));
    panel.Children().Append(error_);
    alone_ = caption(L"Nobody else is here yet.");
    panel.Children().Append(alone_);
    participants_.Spacing(2);
    panel.Children().Append(participants_);
    seen_ = caption(L"");
    seen_.TextWrapping(xaml::TextWrapping::Wrap);
    panel.Children().Append(seen_);
    elsewhere_ = caption(L"");
    elsewhere_.TextWrapping(xaml::TextWrapping::Wrap);
    panel.Children().Append(elsewhere_);
    root_.Child(panel);

    changed_ = Connection(voice_, voice_->changed,
                          weakly(*this, [](VoiceRoomBar& self) { self.render(); }));
    participantsChanged_ =
        Connection(voice_, voice_->participants().changed,
                   weakly(*this, [](VoiceRoomBar& self) { self.renderParticipants(); }));
    if (guests_)
        guestsChanged_ = Connection(guests_, guests_->changed,
                                    weakly(*this, [](VoiceRoomBar& self) { self.render(); }));
    render();
}

void VoiceRoomBar::render() {
    showError(error_, *voice_, voice_->errorGroupId() == groupId_);
    const bool here = isHere();
    controls_->element().Visibility(visible(here));
    join_.Visibility(visible(!here));
    join_.IsEnabled(canJoinRoom_ && !voice_->isOpeningRoom());
    const auto seen = voice_->seen(groupId_);
    seen_.Visibility(visible(!here && !seen.empty()));
    if (!seen.empty()) seen_.Text(texts::inTheRoom(seen));
    const bool inVoice = !voice_->joinedGroupId().empty();
    const bool inGuests = guests_ && !guests_->joinedGroupId().empty();
    elsewhere_.Visibility(visible(!here && (inVoice || inGuests)));
    elsewhere_.Text(inVoice ? L"Joining here leaves the voice room you are in."
                            : L"Joining here leaves the guest room you are in.");
    renderParticipants();
}

void VoiceRoomBar::renderParticipants() {
    const bool here = isHere();
    const auto& rows = voice_->participants().rows();
    alone_.Visibility(visible(here && rows.empty()));
    participants_.Children().Clear();
    participants_.Visibility(visible(here && !rows.empty()));
    if (!here) return;
    for (const auto& participant : rows) {
        controls::Grid line;
        line.ColumnSpacing(8);
        line.ColumnDefinitions().Append(
            column(xaml::GridLengthHelper::FromValueAndType(1, xaml::GridUnitType::Star)));
        line.ColumnDefinitions().Append(column(xaml::GridLengthHelper::Auto()));
        line.ColumnDefinitions().Append(column(xaml::GridLengthHelper::Auto()));
        auto name = label(texts::participant(participant));
        name.TextWrapping(xaml::TextWrapping::NoWrap);
        name.MaxLines(1);
        name.TextTrimming(xaml::TextTrimming::CharacterEllipsis);
        line.Children().Append(name);
        if (participant.isSharingScreen) {
            auto sharing = caption(L"Sharing a screen");
            sharing.VerticalAlignment(xaml::VerticalAlignment::Center);
            controls::Grid::SetColumn(sharing, 1);
            line.Children().Append(sharing);
        }
        if (participant.link) {
            auto link = caption(texts::link(*participant.link));
            link.VerticalAlignment(xaml::VerticalAlignment::Center);
            if (*participant.link == CallLinkState::failed)
                link.Style(style(L"KannuWarningCaptionStyle"));
            controls::Grid::SetColumn(link, 2);
            line.Children().Append(link);
        }
        participants_.Children().Append(line);
    }
}

}  // namespace

std::shared_ptr<View> voiceRoomControls(std::shared_ptr<kannu::win::VoiceRoomModel> voice) {
    auto view = std::make_shared<VoiceRoomControls>(std::move(voice));
    view->build();
    return view;
}

std::shared_ptr<RoomBar> voiceRoomBar(std::shared_ptr<kannu::win::VoiceRoomModel> voice,
                                      std::shared_ptr<kannu::win::GuestRoomsModel> guests,
                                      std::string groupId) {
    auto view = std::make_shared<VoiceRoomBar>(std::move(voice), std::move(guests),
                                               std::move(groupId));
    view->build();
    return view;
}

}  // namespace kannu::app
