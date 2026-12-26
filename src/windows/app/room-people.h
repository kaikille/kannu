#pragma once

#include "kannu/win/voice_room_model.h"
#include "ui.h"

namespace kannu::app {

// The people in a group's voice room, a line each, under the group in the chat list, as
// RoomPeople.qml on Linux. In the room this device is in, with what they do there.
class RoomPeople {
public:
    RoomPeople();

    const controls::StackPanel& element() const { return panel_; }
    // For a screen reader, which reads a row of the list by one name. Empty without people.
    const winrt::hstring& spoken() const { return spoken_; }
    void show(const kannu::win::VoiceRoomModel& voice, const std::string& groupId);

private:
    struct Line {
        controls::TextBlock name{nullptr};
        SpeakingMark speaking{L"Speaking"};
        controls::TextBlock state{nullptr};
    };

    void addLine();

    controls::StackPanel panel_;
    std::vector<Line> lines_;
    winrt::hstring spoken_;
};

}  // namespace kannu::app
