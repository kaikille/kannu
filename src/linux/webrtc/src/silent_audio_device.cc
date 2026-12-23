#include "silent_audio_device.h"

#include <chrono>
#include <cstdint>
#include <cstdio>

namespace kannu_webrtc {

namespace {

constexpr uint32_t sampleRate = 48000;
constexpr size_t samplesPerTick = sampleRate / 100;

int32_t describe(uint16_t index, int16_t count, char* name, char* guid) {
    if (index >= count) return -1;
    const int number = index - firstDevice + 1;
    std::snprintf(name, webrtc::kAdmMaxDeviceNameSize, "Silent device %d", number);
    std::snprintf(guid, webrtc::kAdmMaxGuidSize, "silent-%d", number);
    return 0;
}

}  // namespace

SilentAudioDevice::~SilentAudioDevice() {
    playing_ = false;
    recording_ = false;
    stopTickingIfIdle();
}

int32_t SilentAudioDevice::RegisterAudioCallback(webrtc::AudioTransport* transport) {
    std::lock_guard lock(mutex_);
    transport_ = transport;
    return 0;
}

int32_t SilentAudioDevice::Terminate() {
    playing_ = false;
    recording_ = false;
    playoutReady_ = false;
    recordingReady_ = false;
    stopTickingIfIdle();
    return 0;
}

int32_t SilentAudioDevice::PlayoutDeviceName(uint16_t index, char* name, char* guid) {
    return describe(index, deviceCount, name, guid);
}

int32_t SilentAudioDevice::RecordingDeviceName(uint16_t index, char* name, char* guid) {
    return describe(index, deviceCount, name, guid);
}

int32_t SilentAudioDevice::SetPlayoutDevice(uint16_t index) {
    return playoutReady_ || index >= deviceCount ? -1 : 0;
}

int32_t SilentAudioDevice::SetPlayoutDevice(webrtc::AudioDeviceModule::WindowsDeviceType) {
    return playoutReady_ ? -1 : 0;
}

int32_t SilentAudioDevice::SetRecordingDevice(uint16_t index) {
    return recordingReady_ || index >= deviceCount ? -1 : 0;
}

int32_t SilentAudioDevice::SetRecordingDevice(webrtc::AudioDeviceModule::WindowsDeviceType) {
    return recordingReady_ ? -1 : 0;
}

int32_t SilentAudioDevice::PlayoutIsAvailable(bool* available) {
    *available = true;
    return 0;
}

int32_t SilentAudioDevice::RecordingIsAvailable(bool* available) {
    *available = true;
    return 0;
}

int32_t SilentAudioDevice::InitPlayout() {
    playoutReady_ = true;
    return 0;
}

int32_t SilentAudioDevice::InitRecording() {
    recordingReady_ = true;
    return 0;
}

int32_t SilentAudioDevice::StartPlayout() {
    if (!playoutReady_) return -1;
    playing_ = true;
    startTicking();
    return 0;
}

int32_t SilentAudioDevice::StopPlayout() {
    playoutReady_ = false;
    playing_ = false;
    stopTickingIfIdle();
    return 0;
}

int32_t SilentAudioDevice::StartRecording() {
    if (!recordingReady_) return -1;
    recording_ = true;
    startTicking();
    return 0;
}

int32_t SilentAudioDevice::StopRecording() {
    recordingReady_ = false;
    recording_ = false;
    stopTickingIfIdle();
    return 0;
}

void SilentAudioDevice::startTicking() {
    if (ticking_.exchange(true)) return;
    if (thread_.joinable()) thread_.join();
    thread_ = std::thread([this] { tick(); });
}

void SilentAudioDevice::stopTickingIfIdle() {
    if (playing_ || recording_) return;
    ticking_ = false;
    if (thread_.joinable() && thread_.get_id() != std::this_thread::get_id()) thread_.join();
}

void SilentAudioDevice::tick() {
    // 200 Hz, whole periods in each tick.
    int16_t hum[samplesPerTick];
    for (size_t i = 0; i < samplesPerTick; ++i) hum[i] = i / 120 % 2 == 0 ? 1000 : -1000;
    int16_t played[samplesPerTick];
    auto next = std::chrono::steady_clock::now();
    while (ticking_) {
        {
            std::lock_guard lock(mutex_);
            if (transport_ && recording_) {
                uint32_t level = 0;
                transport_->RecordedDataIsAvailable(hum, samplesPerTick, sizeof(int16_t), 1,
                                                    sampleRate, 0, 0, 0, false, level);
            }
            if (transport_ && playing_) {
                size_t out = 0;
                int64_t elapsed = 0;
                int64_t ntp = 0;
                transport_->NeedMorePlayData(samplesPerTick, sizeof(int16_t), 1, sampleRate,
                                             played, out, &elapsed, &ntp);
            }
        }
        next += std::chrono::milliseconds(10);
        std::this_thread::sleep_until(next);
    }
}

}  // namespace kannu_webrtc
