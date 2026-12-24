#include "kannu/win/audio_devices_model.h"

#include <algorithm>
#include <fstream>
#include <system_error>

namespace kannu::win {

AudioDevicesModel::AudioDevicesModel(Dispatcher& dispatcher,
                                     std::shared_ptr<AudioDeviceSource> source,
                                     std::filesystem::path file,
                                     std::chrono::milliseconds readInterval)
    : ViewModel(dispatcher),
      file_(std::move(file)),
      readInterval_(readInterval),
      kept_(kept(file_)),
      devices_(std::make_shared<AudioDevices>(std::move(source), kept_[0], kept_[1])),
      state_(devices_->state()),
      changes_(devices_->changes([this, post = poster()](const AudioDevices::State&) {
          post([this] { install(); });
      })) {}

// A line each for the microphone's id and name and the speaker's. One that was cut short counts
// as none.
AudioDevicesModel::Picks AudioDevicesModel::kept(const std::filesystem::path& file) {
    std::ifstream stream(file, std::ios::binary);
    Picks picks;
    for (auto& pick : picks) {
        std::getline(stream, pick.id);
        std::getline(stream, pick.name);
    }
    return stream ? picks : Picks();
}

void AudioDevicesModel::keep(Picks picks) {
    kept_ = std::move(picks);
    if (file_.empty()) return;
    if (kept_ == Picks()) {
        std::error_code error;
        std::filesystem::remove(file_, error);
        return;
    }
    std::ofstream stream(file_, std::ios::binary | std::ios::trunc);
    for (const auto& pick : kept_) stream << pick.id << '\n' << pick.name << '\n';
}

std::vector<AudioDevicesModel::Option> AudioDevicesModel::options(Kind kind) const {
    const auto& [present, chosen, isMissing, hasNone, isRefused] = side(kind);
    std::vector<Option> options{{}};
    for (const auto& device : present) options.push_back({device.id, device.name});
    // Before the first reading nothing is present, and nothing is known to be missing.
    if (std::ranges::find(options, chosen.id, &Option::id) == options.end())
        options.push_back({chosen.id, chosen.name, isMissing});
    return options;
}

void AudioDevicesModel::choose(Kind kind, const std::string& id) {
    if (id == chosen(kind)) return;
    const auto& present = side(kind).present;
    const auto found = std::ranges::find(present, id, &AudioDevice::id);
    devices_->choose(kind, found == present.end() ? AudioDevice{} : *found);
    install();
}

std::shared_ptr<void> AudioDevicesModel::show() {
    auto shown = shown_.lock();
    if (!shown) shown_ = shown = std::make_shared<char>();
    follow();
    return shown;
}

void AudioDevicesModel::setInCall(bool isInCall) {
    if (std::exchange(isInCall_, isInCall) == isInCall) return;
    follow();
    changed();
}

void AudioDevicesModel::forget() {
    choose(Kind::microphone, {});
    choose(Kind::speaker, {});
    keep({});
}

void AudioDevicesModel::install() {
    auto state = devices_->state();
    if (state == state_) return;
    state_ = std::move(state);
    if (Picks picks{state_.microphone.chosen, state_.speaker.chosen}; picks != kept_)
        keep(std::move(picks));
    changed();
}

void AudioDevicesModel::follow() {
    ++wait_;
    if (isFollowed()) read();
}

void AudioDevicesModel::read() {
    if (isReading_) return;
    isReading_ = true;
    const auto done = [this] {
        isReading_ = false;
        after(readInterval_, [this, wait = ++wait_] {
            if (wait == wait_ && isFollowed()) read();
        });
    };
    // A sound system that does not answer leaves the lists as they were.
    inBackground([devices = devices_] { devices->refresh(); }, done,
                 [done](const Error&) { done(); });
}

}  // namespace kannu::win
