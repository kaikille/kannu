#pragma once

#include <mutex>
#include <optional>
#include <utility>

#include "kannu/audio_devices.h"

namespace kannu::test {

// Lists the devices a test plugs in, so nothing asks the sound system.
class FakeAudioDeviceSource final : public AudioDeviceSource {
public:
    explicit FakeAudioDeviceSource(AudioDeviceList list = {}) : list_(std::move(list)) {}

    AudioDeviceList devices() override {
        std::lock_guard lock(mutex_);
        ++readings_;
        if (!list_) throw Error(Error::Code::other, "no sound system answered");
        return *list_;
    }

    // Empty for a sound system that does not answer.
    void plug(std::optional<AudioDeviceList> list) {
        std::lock_guard lock(mutex_);
        list_ = std::move(list);
    }

    int readings() {
        std::lock_guard lock(mutex_);
        return readings_;
    }

private:
    std::mutex mutex_;
    std::optional<AudioDeviceList> list_;
    int readings_ = 0;
};

}  // namespace kannu::test
