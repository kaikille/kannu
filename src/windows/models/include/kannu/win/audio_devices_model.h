#pragma once

#include <array>
#include <chrono>
#include <filesystem>
#include <memory>
#include <string>
#include <vector>

#include "kannu/audio_devices.h"
#include "kannu/win/view_model.h"

namespace kannu::win {

// The microphones and the speakers to pick from and the picks, for every call of the app, kept
// between its runs. The rules are kannu_core's AudioDevices.
class AudioDevicesModel final : public ViewModel {
public:
    using Kind = AudioDevices::Kind;

    struct Option {
        // Empty for the system's default.
        std::string id;
        std::string name;
        // Whether it is the pick and gone.
        bool isMissing = false;

        bool operator==(const Option&) const = default;
    };

    // The picks are kept in file, or only for this run where that is empty. The devices are read
    // every readInterval while the lists are shown or a call goes on, and never otherwise.
    AudioDevicesModel(Dispatcher& dispatcher, std::shared_ptr<AudioDeviceSource> source,
                      std::filesystem::path file,
                      std::chrono::milliseconds readInterval = std::chrono::seconds(2));

    // For the engines, which follow the picks.
    const std::shared_ptr<AudioDevices>& devices() const { return devices_; }

    // Led by the system's default. A pick that is gone stays in the list.
    std::vector<Option> options(Kind kind) const;
    // The id of the pick, empty for the system's default.
    const std::string& chosen(Kind kind) const { return side(kind).chosen.id; }
    // The name of a pick that is gone, for which the system's default stands in. Empty otherwise.
    std::string missing(Kind kind) const { return nameIf(side(kind).isMissing, kind); }
    // The same for a pick that is there and did not open in the call that goes on.
    std::string refused(Kind kind) const { return nameIf(side(kind).isRefused, kind); }
    // Whether there is none at all, so that a call goes without one.
    bool hasNone(Kind kind) const { return side(kind).hasNone; }

    void choose(Kind kind, const std::string& id);
    // Call when the lists come on the screen, and let go of what it returns when they leave it.
    [[nodiscard]] std::shared_ptr<void> show();
    bool isInCall() const { return isInCall_; }
    void setInCall(bool isInCall);
    // Goes back to the system's devices and deletes the file: a headset is often named after its
    // owner.
    void forget();

private:
    // The microphone and the speaker.
    using Picks = std::array<AudioDevice, 2>;

    static Picks kept(const std::filesystem::path& file);
    void keep(Picks picks);
    const AudioDevices::Side& side(Kind kind) const {
        return kind == Kind::microphone ? state_.microphone : state_.speaker;
    }
    std::string nameIf(bool holds, Kind kind) const {
        return holds ? side(kind).chosen.name : std::string();
    }
    void install();
    bool isFollowed() const { return isInCall_ || !shown_.expired(); }
    void follow();
    void read();

    const std::filesystem::path file_;
    const std::chrono::milliseconds readInterval_;
    Picks kept_;
    const std::shared_ptr<AudioDevices> devices_;
    AudioDevices::State state_;
    std::weak_ptr<void> shown_;
    bool isInCall_ = false;
    bool isReading_ = false;
    // Counts the waits for the next reading, so that one that was replaced does nothing.
    int wait_ = 0;
    std::unique_ptr<Subscription> changes_;
};

}  // namespace kannu::win
