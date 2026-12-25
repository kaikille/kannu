#include "pch.h"

#include "kannu/win/rows.h"
#include "texts.h"
#include "ui.h"
#include "views.h"

namespace kannu::app {

namespace {

using kannu::win::AudioDevicesModel;
using kannu::win::CallChoicesModel;
using kannu::win::GuestRoomsModel;
using kannu::win::VoiceRoomModel;

class VoiceRoomControls final : public View,
                                public std::enable_shared_from_this<VoiceRoomControls> {
public:
    explicit VoiceRoomControls(std::shared_ptr<VoiceRoomModel> voice) : voice_(std::move(voice)) {}

    void build(std::shared_ptr<AudioDevicesModel> devices,
               std::shared_ptr<CallChoicesModel> choices);
    xaml::UIElement element() const override { return root_; }

private:
    void render();

    std::shared_ptr<VoiceRoomModel> voice_;
    controls::StackPanel root_;
    SpeakingMark speaking_{L"You are speaking"};
    controls::Button mute_;
    std::shared_ptr<View> devices_;
    Connection changed_;
    Connection speakingChanged_;
};

void VoiceRoomControls::build(std::shared_ptr<AudioDevicesModel> devices,
                              std::shared_ptr<CallChoicesModel> choices) {
    root_.Orientation(controls::Orientation::Horizontal);
    root_.Spacing(8);
    root_.VerticalAlignment(xaml::VerticalAlignment::Center);
    root_.Children().Append(speaking_.element());
    mute_.Click(weakly(*this, [](VoiceRoomControls& self) {
        self.voice_->setMuted(!self.voice_->isMuted());
    }));
    root_.Children().Append(mute_);
    if (devices) {
        devices_ = audioDevicesButton(std::move(devices), std::move(choices));
        root_.Children().Append(devices_->element());
    }
    auto leave = button(L"Leave");
    leave.Click(weakly(*this, [](VoiceRoomControls& self) { self.voice_->leave(); }));
    root_.Children().Append(leave);
    changed_ = Connection(voice_, voice_->changed,
                          weakly(*this, [](VoiceRoomControls& self) { self.render(); }));
    // Without the rest, so that the tooltip under the mouse stays while the person speaks.
    speakingChanged_ = Connection(voice_, voice_->speakingChanged,
                                  weakly(*this, [](VoiceRoomControls& self) {
                                      self.speaking_.show(self.voice_->isSpeaking());
                                  }));
    speaking_.show(voice_->isSpeaking());
    render();
}

void VoiceRoomControls::render() { showMicrophone(mute_, voice_->isMuted()); }

// The group's voice room, above its messages, as VoiceRoomBar.qml on Linux.
class VoiceRoomBar final : public RoomBar, public std::enable_shared_from_this<VoiceRoomBar> {
public:
    VoiceRoomBar(std::shared_ptr<VoiceRoomModel> voice, std::shared_ptr<GuestRoomsModel> guests,
                 std::shared_ptr<AudioDevicesModel> devices,
                 std::shared_ptr<CallChoicesModel> choices, std::string groupId)
        : voice_(std::move(voice)),
          guests_(std::move(guests)),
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
        std::optional<VoiceRoom::Participant> shown;
        controls::Grid line;
        controls::TextBlock name{nullptr};
        SpeakingMark speaking{L"Speaking"};
        controls::TextBlock sharing{nullptr};
        controls::TextBlock link{nullptr};
        std::optional<VolumeSlider> volume;
    };

    bool isHere() const { return voice_->joinedGroupId() == groupId_; }
    void render();
    void renderTalking();
    void renderParticipants();
    Row makeRow(const std::string& id);
    void fillRow(Row& row, const VoiceRoom::Participant& participant);

    std::shared_ptr<VoiceRoomModel> voice_;
    std::shared_ptr<GuestRoomsModel> guests_;
    std::shared_ptr<AudioDevicesModel> devices_;
    std::shared_ptr<CallChoicesModel> choices_;
    std::string groupId_;
    bool canJoinRoom_ = false;
    controls::Border root_;
    controls::InfoBar error_{nullptr};
    std::shared_ptr<View> controls_;
    controls::Button join_{nullptr};
    controls::TextBlock replaced_{nullptr};
    TalkingLine talking_;
    controls::TextBlock alone_{nullptr};
    controls::StackPanel participants_;
    std::vector<Row> rows_;
    controls::TextBlock seen_{nullptr};
    controls::TextBlock elsewhere_{nullptr};
    Connection changed_;
    Connection participantsChanged_;
    Connection guestsChanged_;
    Connection devicesChanged_;
    Connection talkingChanged_;
    Connection choicesChanged_;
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
    controls_ = voiceRoomControls(voice_, devices_, choices_);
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
    replaced_ = caption(L"");
    replaced_.TextWrapping(xaml::TextWrapping::Wrap);
    panel.Children().Append(replaced_);
    panel.Children().Append(talking_.element());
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
    if (devices_)
        devicesChanged_ = Connection(devices_, devices_->changed,
                                     weakly(*this, [](VoiceRoomBar& self) { self.render(); }));
    talkingChanged_ =
        Connection(voice_, voice_->talkingChanged,
                   weakly(*this, [](VoiceRoomBar& self) { self.renderTalking(); }));
    if (choices_)
        choicesChanged_ =
            Connection(choices_, choices_->changed,
                       weakly(*this, [](VoiceRoomBar& self) { self.renderTalking(); }));
    render();
}

void VoiceRoomBar::render() {
    showError(error_, *voice_, voice_->errorGroupId() == groupId_);
    const bool here = isHere();
    controls_->element().Visibility(visible(here));
    join_.Visibility(visible(!here));
    join_.IsEnabled(canJoinRoom_ && !voice_->isOpeningRoom());
    showReplacedDevices(replaced_, devices_, here);
    const auto seen = voice_->seen(groupId_);
    seen_.Visibility(visible(!here && !seen.empty()));
    if (!seen.empty()) seen_.Text(texts::inTheRoom(seen));
    const bool inVoice = !voice_->joinedGroupId().empty();
    const bool inGuests = guests_ && !guests_->joinedGroupId().empty();
    elsewhere_.Visibility(visible(!here && (inVoice || inGuests)));
    elsewhere_.Text(inVoice ? L"Joining here leaves the voice room you are in."
                            : L"Joining here leaves the guest room you are in.");
    renderTalking();
    renderParticipants();
}

void VoiceRoomBar::renderTalking() {
    talking_.show(choices_.get(), isHere(), voice_->talking(), voice_->isMuted());
}

void VoiceRoomBar::renderParticipants() {
    static const std::vector<VoiceRoom::Participant> nobody;
    const auto& present = isHere() ? voice_->participants().rows() : nobody;
    alone_.Visibility(visible(isHere() && present.empty()));
    participants_.Visibility(visible(!present.empty()));
    std::vector<std::string> shown;
    // The order goes by the names, which come and change.
    std::string focused;
    for (const auto& row : rows_) {
        shown.push_back(row.id);
        if (hasFocus(row.line)) focused = row.id;
    }
    std::vector<std::string> ids;
    for (const auto& participant : present)
        ids.push_back(participant.id.accountId + ' ' + participant.id.sessionId);
    for (const auto& step : kannu::win::rowSteps(shown, ids, focused)) {
        const auto at = rows_.begin() + static_cast<std::ptrdiff_t>(step.index);
        const auto index = static_cast<uint32_t>(step.index);
        if (step.id) {
            participants_.Children().InsertAt(index, rows_.insert(at, makeRow(*step.id))->line);
        } else {
            rows_.erase(at);
            participants_.Children().RemoveAt(index);
        }
    }
    for (std::size_t i = 0; i < present.size(); ++i) fillRow(rows_[i], present[i]);
}

VoiceRoomBar::Row VoiceRoomBar::makeRow(const std::string& id) {
    Row row;
    row.id = id;
    row.line.ColumnDefinitions().Append(
        column(xaml::GridLengthHelper::FromValueAndType(1, xaml::GridUnitType::Star)));
    for (int i = 0; i < 2; ++i)
        row.line.ColumnDefinitions().Append(column(xaml::GridLengthHelper::Auto()));
    row.name = label(L"");
    row.name.TextWrapping(xaml::TextWrapping::NoWrap);
    row.name.MaxLines(1);
    row.name.TextTrimming(xaml::TextTrimming::CharacterEllipsis);
    row.name.VerticalAlignment(xaml::VerticalAlignment::Center);
    row.sharing = caption(L"Sharing a screen");
    row.link = caption(L"");
    // As wide as the name and the mark, so that the mark stands right after the name, and a long
    // name is cut off before it.
    controls::Grid person;
    person.HorizontalAlignment(xaml::HorizontalAlignment::Left);
    person.ColumnSpacing(8);
    person.ColumnDefinitions().Append(
        column(xaml::GridLengthHelper::FromValueAndType(1, xaml::GridUnitType::Star)));
    person.ColumnDefinitions().Append(column(xaml::GridLengthHelper::Auto()));
    person.Children().Append(row.name);
    controls::Grid::SetColumn(row.speaking.element(), 1);
    person.Children().Append(row.speaking.element());
    row.line.Children().Append(person);
    int32_t place = 1;
    for (const auto& each : {row.sharing, row.link}) {
        each.VerticalAlignment(xaml::VerticalAlignment::Center);
        // Not the grid's spacing, which stays around a column whose text is hidden.
        each.Margin(xaml::ThicknessHelper::FromLengths(8, 0, 0, 0));
        controls::Grid::SetColumn(each, place++);
        row.line.Children().Append(each);
    }
    if (choices_) {
        const auto accountId = id.substr(0, id.find(' '));
        row.volume.emplace([choices = choices_, accountId](int percent) {
            choices->setVolume(accountId, percent);
        });
        row.volume->addTo(row.line, place);
    }
    return row;
}

void VoiceRoomBar::fillRow(Row& row, const VoiceRoom::Participant& participant) {
    if (row.shown == participant) return;
    row.shown = participant;
    const auto name = texts::participant(participant);
    row.name.Text(name);
    if (row.volume) row.volume->show(choices_->volume(participant.id.accountId), name);
    row.speaking.show(participant.isSpeaking);
    row.sharing.Visibility(visible(participant.isSharingScreen));
    row.link.Visibility(visible(participant.link.has_value()));
    row.link.Text(texts::link(participant));
    row.link.Style(style(participant.link == CallLinkState::failed && !participant.isConnectingAgain
                             ? L"KannuWarningCaptionStyle"
                             : L"KannuCaptionStyle"));
}

}  // namespace

std::shared_ptr<View> voiceRoomControls(
    std::shared_ptr<kannu::win::VoiceRoomModel> voice,
    std::shared_ptr<kannu::win::AudioDevicesModel> devices,
    std::shared_ptr<kannu::win::CallChoicesModel> choices) {
    auto view = std::make_shared<VoiceRoomControls>(std::move(voice));
    view->build(std::move(devices), std::move(choices));
    return view;
}

std::shared_ptr<RoomBar> voiceRoomBar(std::shared_ptr<kannu::win::VoiceRoomModel> voice,
                                      std::shared_ptr<kannu::win::GuestRoomsModel> guests,
                                      std::shared_ptr<kannu::win::AudioDevicesModel> devices,
                                      std::shared_ptr<kannu::win::CallChoicesModel> choices,
                                      std::string groupId) {
    auto view = std::make_shared<VoiceRoomBar>(std::move(voice), std::move(guests),
                                               std::move(devices), std::move(choices),
                                               std::move(groupId));
    view->build();
    return view;
}

}  // namespace kannu::app
