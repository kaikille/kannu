#include "pch.h"

#include "room-people.h"

#include "texts.h"

namespace kannu::app {

RoomPeople::RoomPeople() {
    panel_.Margin(xaml::ThicknessHelper::FromLengths(12, 2, 0, 0));
    panel_.Visibility(visible(false));
}

void RoomPeople::show(const kannu::win::VoiceRoomModel& voice, const std::string& groupId) {
    struct Person {
        winrt::hstring name;
        bool isSpeaking = false;
        bool isMuted = false;
        bool isDeafened = false;
    };
    std::vector<Person> people;
    if (voice.joinedGroupId() == groupId) {
        const auto& others = voice.participants().rows();
        people.push_back({L"You", voice.isSpeaking(), voice.isMuted(), voice.isDeafened()});
        for (const auto& each : others)
            people.push_back(
                {texts::participant(each), each.isSpeaking, each.isMuted, each.isDeafened});
        spoken_ = texts::inTheRoomWithYou(others);
    } else {
        const auto seen = voice.seen(groupId);
        for (const auto& each : seen) people.push_back({texts::participant(each)});
        spoken_ = seen.empty() ? winrt::hstring() : texts::inTheRoom(seen);
    }
    while (lines_.size() > people.size()) {
        lines_.pop_back();
        panel_.Children().RemoveAtEnd();
    }
    while (lines_.size() < people.size()) addLine();
    for (std::size_t i = 0; i < people.size(); ++i) {
        const auto& person = people[i];
        lines_[i].name.Text(person.name);
        lines_[i].speaking.show(person.isSpeaking);
        lines_[i].state.Text(person.isDeafened ? L"Deafened" : person.isMuted ? L"Muted" : L"");
    }
    panel_.Visibility(visible(!people.empty()));
}

void RoomPeople::addLine() {
    Line line;
    line.name = label(L"", L"CaptionTextBlockStyle");
    line.state = caption(L"");
    line.state.Margin(xaml::ThicknessHelper::FromLengths(8, 0, 0, 0));
    controls::Grid row;
    row.ColumnDefinitions().Append(
        column(xaml::GridLengthHelper::FromValueAndType(1, xaml::GridUnitType::Star)));
    row.ColumnDefinitions().Append(column(xaml::GridLengthHelper::Auto()));
    row.Children().Append(nameWithMark(line.name, line.speaking));
    controls::Grid::SetColumn(line.state, 1);
    row.Children().Append(line.state);
    panel_.Children().Append(row);
    lines_.push_back(std::move(line));
}

}  // namespace kannu::app
