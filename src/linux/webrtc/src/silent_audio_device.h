#pragma once

#include <atomic>
#include <cstdint>
#include <mutex>
#include <thread>

#include "api/audio/audio_device.h"
#include "devices.h"
#include "modules/audio_device/include/audio_device_default.h"

namespace kannu_webrtc {

// An audio device with no hardware behind it: every 10 ms it hands WebRTC 10 ms of silence as
// if recorded, and takes 10 ms of what WebRTC would play and drops it. So a link carries real
// audio packets in a test that may not open the microphone. WebRTC's own dummy device records
// nothing, and nothing is sent without a recording. It lists two devices of each kind, silent-1
// and silent-2, and takes another only while it is stopped, as WebRTC's real ones do.
class SilentAudioDevice
    : public webrtc::webrtc_impl::AudioDeviceModuleDefault<webrtc::AudioDeviceModule> {
public:
    ~SilentAudioDevice() override;

    int32_t RegisterAudioCallback(webrtc::AudioTransport* transport) override;
    int32_t Terminate() override;
    int16_t PlayoutDevices() override { return deviceCount; }
    int16_t RecordingDevices() override { return deviceCount; }
    int32_t PlayoutDeviceName(uint16_t index, char name[webrtc::kAdmMaxDeviceNameSize],
                              char guid[webrtc::kAdmMaxGuidSize]) override;
    int32_t RecordingDeviceName(uint16_t index, char name[webrtc::kAdmMaxDeviceNameSize],
                                char guid[webrtc::kAdmMaxGuidSize]) override;
    int32_t SetPlayoutDevice(uint16_t index) override;
    int32_t SetPlayoutDevice(webrtc::AudioDeviceModule::WindowsDeviceType) override;
    int32_t SetRecordingDevice(uint16_t index) override;
    int32_t SetRecordingDevice(webrtc::AudioDeviceModule::WindowsDeviceType) override;
    int32_t PlayoutIsAvailable(bool* available) override;
    int32_t RecordingIsAvailable(bool* available) override;
    int32_t InitPlayout() override;
    bool PlayoutIsInitialized() const override { return playoutReady_; }
    int32_t InitRecording() override;
    bool RecordingIsInitialized() const override { return recordingReady_; }
    int32_t StartPlayout() override;
    int32_t StopPlayout() override;
    bool Playing() const override { return playing_; }
    int32_t StartRecording() override;
    int32_t StopRecording() override;
    bool Recording() const override { return recording_; }

private:
    static constexpr int16_t deviceCount = firstDevice + 2;

    void startTicking();
    void stopTickingIfIdle();
    void tick();

    std::mutex mutex_;
    webrtc::AudioTransport* transport_ = nullptr;
    std::atomic<bool> playoutReady_{false};
    std::atomic<bool> recordingReady_{false};
    std::atomic<bool> playing_{false};
    std::atomic<bool> recording_{false};
    std::atomic<bool> ticking_{false};
    std::thread thread_;
};

}  // namespace kannu_webrtc
