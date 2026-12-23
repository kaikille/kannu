#pragma once

#include <cstdint>
#include <optional>
#include <utility>

#include "api/audio/audio_device.h"

namespace kannu_webrtc {

// An audio device module that hands every call on to another, for a class that changes a few.
class ForwardingAudioDevice : public webrtc::AudioDeviceModule {
public:
    explicit ForwardingAudioDevice(webrtc::scoped_refptr<webrtc::AudioDeviceModule> module)
        : module_(std::move(module)) {}

    int32_t ActiveAudioLayer(AudioLayer* layer) const override {
        return module_->ActiveAudioLayer(layer);
    }
    int32_t RegisterAudioCallback(webrtc::AudioTransport* transport) override {
        return module_->RegisterAudioCallback(transport);
    }
    int32_t Init() override { return module_->Init(); }
    int32_t Terminate() override { return module_->Terminate(); }
    bool Initialized() const override { return module_->Initialized(); }

    int16_t PlayoutDevices() override { return module_->PlayoutDevices(); }
    int16_t RecordingDevices() override { return module_->RecordingDevices(); }
    int32_t PlayoutDeviceName(uint16_t index, char name[webrtc::kAdmMaxDeviceNameSize],
                              char guid[webrtc::kAdmMaxGuidSize]) override {
        return module_->PlayoutDeviceName(index, name, guid);
    }
    int32_t RecordingDeviceName(uint16_t index, char name[webrtc::kAdmMaxDeviceNameSize],
                                char guid[webrtc::kAdmMaxGuidSize]) override {
        return module_->RecordingDeviceName(index, name, guid);
    }
    int32_t SetPlayoutDevice(uint16_t index) override { return module_->SetPlayoutDevice(index); }
    int32_t SetPlayoutDevice(WindowsDeviceType device) override {
        return module_->SetPlayoutDevice(device);
    }
    int32_t SetRecordingDevice(uint16_t index) override {
        return module_->SetRecordingDevice(index);
    }
    int32_t SetRecordingDevice(WindowsDeviceType device) override {
        return module_->SetRecordingDevice(device);
    }

    int32_t PlayoutIsAvailable(bool* available) override {
        return module_->PlayoutIsAvailable(available);
    }
    int32_t InitPlayout() override { return module_->InitPlayout(); }
    bool PlayoutIsInitialized() const override { return module_->PlayoutIsInitialized(); }
    int32_t RecordingIsAvailable(bool* available) override {
        return module_->RecordingIsAvailable(available);
    }
    int32_t InitRecording() override { return module_->InitRecording(); }
    bool RecordingIsInitialized() const override { return module_->RecordingIsInitialized(); }
    int32_t StartPlayout() override { return module_->StartPlayout(); }
    int32_t StopPlayout() override { return module_->StopPlayout(); }
    bool Playing() const override { return module_->Playing(); }
    int32_t StartRecording() override { return module_->StartRecording(); }
    int32_t StopRecording() override { return module_->StopRecording(); }
    bool Recording() const override { return module_->Recording(); }

    int32_t InitSpeaker() override { return module_->InitSpeaker(); }
    bool SpeakerIsInitialized() const override { return module_->SpeakerIsInitialized(); }
    int32_t InitMicrophone() override { return module_->InitMicrophone(); }
    bool MicrophoneIsInitialized() const override { return module_->MicrophoneIsInitialized(); }

    int32_t SpeakerVolumeIsAvailable(bool* available) override {
        return module_->SpeakerVolumeIsAvailable(available);
    }
    int32_t SetSpeakerVolume(uint32_t volume) override { return module_->SetSpeakerVolume(volume); }
    int32_t SpeakerVolume(uint32_t* volume) const override {
        return module_->SpeakerVolume(volume);
    }
    int32_t MaxSpeakerVolume(uint32_t* volume) const override {
        return module_->MaxSpeakerVolume(volume);
    }
    int32_t MinSpeakerVolume(uint32_t* volume) const override {
        return module_->MinSpeakerVolume(volume);
    }
    int32_t MicrophoneVolumeIsAvailable(bool* available) override {
        return module_->MicrophoneVolumeIsAvailable(available);
    }
    int32_t SetMicrophoneVolume(uint32_t volume) override {
        return module_->SetMicrophoneVolume(volume);
    }
    int32_t MicrophoneVolume(uint32_t* volume) const override {
        return module_->MicrophoneVolume(volume);
    }
    int32_t MaxMicrophoneVolume(uint32_t* volume) const override {
        return module_->MaxMicrophoneVolume(volume);
    }
    int32_t MinMicrophoneVolume(uint32_t* volume) const override {
        return module_->MinMicrophoneVolume(volume);
    }

    int32_t SpeakerMuteIsAvailable(bool* available) override {
        return module_->SpeakerMuteIsAvailable(available);
    }
    int32_t SetSpeakerMute(bool enable) override { return module_->SetSpeakerMute(enable); }
    int32_t SpeakerMute(bool* enabled) const override { return module_->SpeakerMute(enabled); }
    int32_t MicrophoneMuteIsAvailable(bool* available) override {
        return module_->MicrophoneMuteIsAvailable(available);
    }
    int32_t SetMicrophoneMute(bool enable) override { return module_->SetMicrophoneMute(enable); }
    int32_t MicrophoneMute(bool* enabled) const override {
        return module_->MicrophoneMute(enabled);
    }

    int32_t StereoPlayoutIsAvailable(bool* available) const override {
        return module_->StereoPlayoutIsAvailable(available);
    }
    int32_t SetStereoPlayout(bool enable) override { return module_->SetStereoPlayout(enable); }
    int32_t StereoPlayout(bool* enabled) const override { return module_->StereoPlayout(enabled); }
    int32_t StereoRecordingIsAvailable(bool* available) const override {
        return module_->StereoRecordingIsAvailable(available);
    }
    int32_t SetStereoRecording(bool enable) override {
        return module_->SetStereoRecording(enable);
    }
    int32_t StereoRecording(bool* enabled) const override {
        return module_->StereoRecording(enabled);
    }
    int32_t PlayoutDelay(uint16_t* delay) const override { return module_->PlayoutDelay(delay); }

    bool BuiltInAECIsAvailable() const override { return module_->BuiltInAECIsAvailable(); }
    bool BuiltInAGCIsAvailable() const override { return module_->BuiltInAGCIsAvailable(); }
    bool BuiltInNSIsAvailable() const override { return module_->BuiltInNSIsAvailable(); }
    PlatformAudioProcessingTopology GetPlatformAudioProcessingTopology() const override {
        return module_->GetPlatformAudioProcessingTopology();
    }
    bool PlatformVoiceProcessingPathIsAvailable() const override {
        return module_->PlatformVoiceProcessingPathIsAvailable();
    }
    int32_t EnablePlatformVoiceProcessingPath(bool enable) override {
        return module_->EnablePlatformVoiceProcessingPath(enable);
    }
    PlatformAudioProcessingState GetPlatformAudioProcessingState() const override {
        return module_->GetPlatformAudioProcessingState();
    }
    int32_t EnableBuiltInAEC(bool enable) override { return module_->EnableBuiltInAEC(enable); }
    int32_t EnableBuiltInAGC(bool enable) override { return module_->EnableBuiltInAGC(enable); }
    int32_t EnableBuiltInNS(bool enable) override { return module_->EnableBuiltInNS(enable); }

    int32_t GetPlayoutUnderrunCount() const override { return module_->GetPlayoutUnderrunCount(); }
    std::optional<Stats> GetStats() const override { return module_->GetStats(); }
    bool IsStopOnMuteModeEnabled() const override { return module_->IsStopOnMuteModeEnabled(); }
    int32_t SetObserver(webrtc::AudioDeviceObserver* observer) override {
        return module_->SetObserver(observer);
    }
    int32_t GetPlayoutDevice() const override { return module_->GetPlayoutDevice(); }
    int32_t GetRecordingDevice() const override { return module_->GetRecordingDevice(); }

protected:
    ~ForwardingAudioDevice() override = default;

    webrtc::AudioDeviceModule& module() const { return *module_; }

private:
    const webrtc::scoped_refptr<webrtc::AudioDeviceModule> module_;
};

}  // namespace kannu_webrtc
