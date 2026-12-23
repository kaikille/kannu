#pragma once

#include <algorithm>
#include <functional>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "kannu/chat_service.h"
#include "kannu/listeners.h"

namespace kannu {

// A microphone or a speaker of the system.
struct AudioDevice {
    // The sound system's own stable name for it. Empty stands for the system's default.
    std::string id;
    // What the sound system calls it for people.
    std::string name;

    bool operator==(const AudioDevice&) const = default;
};

struct AudioDeviceList {
    std::vector<AudioDevice> microphones;
    std::vector<AudioDevice> speakers;

    bool operator==(const AudioDeviceList&) const = default;
};

// Lists the system's devices without opening any. WebRTCAudioDeviceSource is the real one, tests
// use a fake. Blocks, and throws Error where no sound system answers.
class AudioDeviceSource {
public:
    virtual ~AudioDeviceSource() = default;

    virtual AudioDeviceList devices() = 0;
};

// The microphone and the speaker the person picked, for every call of the app. While a picked
// device is gone the system's default stands in for it, and the pick returns with the device.
class AudioDevices {
public:
    enum class Kind { microphone, speaker };

    struct Side {
        // The devices there are, the system's default left out.
        std::vector<AudioDevice> present;
        // The pick, with an empty id for the system's default.
        AudioDevice chosen;
        // Whether the pick is gone, and whether there is no device at all and a call goes without
        // one. False until the devices were first read.
        bool isMissing = false;
        bool hasNone = false;
        // Whether a call runs the system's default although the pick is there: it did not open.
        bool isRefused = false;

        // The id of the device for a call to use, empty for the system's default.
        std::string used() const { return isMissing ? std::string() : chosen.id; }

        bool operator==(const Side&) const = default;
    };

    struct State {
        Side microphone;
        Side speaker;

        bool operator==(const State&) const = default;
    };

    // The ids of the devices a call runs, empty for the system's default. Nothing where none does.
    struct Used {
        std::optional<std::string> microphone;
        std::optional<std::string> speaker;

        bool operator==(const Used&) const = default;
    };

    explicit AudioDevices(std::shared_ptr<AudioDeviceSource> source, AudioDevice microphone = {},
                          AudioDevice speaker = {})
        : source_(std::move(source)) {
        state_.microphone.chosen = std::move(microphone);
        state_.speaker.chosen = std::move(speaker);
    }

    State state() {
        std::lock_guard lock(mutex_);
        return state_;
    }

    void choose(Kind kind, AudioDevice device) {
        {
            std::lock_guard lock(mutex_);
            auto& side = kind == Kind::microphone ? state_.microphone : state_.speaker;
            side.chosen = std::move(device);
            side.isRefused = false;
            if (hasRead_) settle(side);
        }
        listeners_->deliver(state());
    }

    // For the engine of a call, with the state it followed and what it runs since, and once the
    // call ended.
    void report(const State& followed, const Used& used) {
        {
            std::lock_guard lock(mutex_);
            const State before = state_;
            const auto isRefused = [](const Side& side, const Side& followed,
                                      const std::optional<std::string>& runs) {
                return runs && runs->empty() && !side.used().empty() &&
                       side.used() == followed.used();
            };
            state_.microphone.isRefused =
                isRefused(state_.microphone, followed.microphone, used.microphone);
            state_.speaker.isRefused = isRefused(state_.speaker, followed.speaker, used.speaker);
            if (state_ == before) return;
        }
        listeners_->deliver(state());
    }

    // Reads which devices there are. Blocks, and throws Error with the state left as it was.
    void refresh() {
        auto list = source_->devices();
        {
            std::lock_guard lock(mutex_);
            hasRead_ = true;
            state_.microphone.present = std::move(list.microphones);
            state_.speaker.present = std::move(list.speakers);
            settle(state_.microphone);
            settle(state_.speaker);
        }
        listeners_->deliver(state());
    }

    // Hears of every choice and every reading, one that changed nothing too, and of a report that
    // changed something, on the thread that made it.
    std::unique_ptr<Subscription> changes(std::function<void(const State&)> onChange) {
        return listeners_->add(std::move(onChange));
    }

private:
    static void settle(Side& side) {
        const auto found =
            std::find_if(side.present.begin(), side.present.end(),
                         [&](const AudioDevice& device) { return device.id == side.chosen.id; });
        side.isMissing = !side.chosen.id.empty() && found == side.present.end();
        side.hasNone = side.present.empty();
        if (side.isMissing) side.isRefused = false;
        if (found != side.present.end()) side.chosen.name = found->name;
    }

    const std::shared_ptr<AudioDeviceSource> source_;
    const std::shared_ptr<Listeners<State>> listeners_ = std::make_shared<Listeners<State>>();
    std::mutex mutex_;
    State state_;
    bool hasRead_ = false;
};

}  // namespace kannu
