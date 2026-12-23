// The rules of ChosenDevices on a module made up here, which finds its device when it opens one,
// as WebRTC's own do. A program without GoogleTest, whose build uses another C++ library.
#include "chosen_devices.h"

#include <cstdio>
#include <set>
#include <string>
#include <vector>

#include "api/make_ref_counted.h"
#include "modules/audio_device/include/audio_device_default.h"

using namespace kannu_webrtc;

namespace {

int failures = 0;

void expect(bool holds, const char* what, int line) {
    if (holds) return;
    ++failures;
    std::printf("line %d: %s\n", line, what);
}
#define EXPECT(holds) expect(holds, #holds, __LINE__)

class ListedModule
    : public webrtc::webrtc_impl::AudioDeviceModuleDefault<webrtc::AudioDeviceModule> {
public:
    struct Side {
        std::vector<std::string> devices;
        std::set<std::string> refusesInit;
        std::set<std::string> refusesStart;
        int index = -1;
        bool isReady = false;
        bool isRunning = false;
        // The device that runs, "default" for the system's default.
        std::string running;
        std::string opened;
        int stops = 0;

        std::string at(int place) const {
            const int device = place - firstDevice;
            return device < 0 || device >= int(devices.size()) ? "default"
                                                               : devices[size_t(device)];
        }
        int32_t name(uint16_t place, char* name, char* guid) const {
            if (place >= firstDevice + devices.size()) return -1;
            std::snprintf(name, webrtc::kAdmMaxDeviceNameSize, "Device %s", at(place).c_str());
            std::snprintf(guid, webrtc::kAdmMaxGuidSize, "%s", at(place).c_str());
            return 0;
        }
        int32_t set(int place) {
            if (isReady || place >= int(firstDevice + devices.size())) return -1;
            index = place;
            return 0;
        }
        int32_t init() {
            if (isReady) return 0;
            opened = at(index);
            if (refusesInit.contains(opened)) return -1;
            isReady = true;
            return 0;
        }
        int32_t start() {
            if (!isReady || refusesStart.contains(opened)) return -1;
            isRunning = true;
            running = opened;
            return 0;
        }
        int32_t stop() {
            if (isRunning) ++stops;
            isReady = isRunning = false;
            running.clear();
            return 0;
        }
    };
    Side microphone, speaker;

    int16_t RecordingDevices() override { return count(microphone); }
    int16_t PlayoutDevices() override { return count(speaker); }
    int32_t RecordingDeviceName(uint16_t index, char name[webrtc::kAdmMaxDeviceNameSize],
                                char guid[webrtc::kAdmMaxGuidSize]) override {
        return microphone.name(index, name, guid);
    }
    int32_t PlayoutDeviceName(uint16_t index, char name[webrtc::kAdmMaxDeviceNameSize],
                              char guid[webrtc::kAdmMaxGuidSize]) override {
        return speaker.name(index, name, guid);
    }
    int32_t SetRecordingDevice(uint16_t index) override { return microphone.set(index); }
    int32_t SetRecordingDevice(WindowsDeviceType) override { return microphone.set(-1); }
    int32_t SetPlayoutDevice(uint16_t index) override { return speaker.set(index); }
    int32_t SetPlayoutDevice(WindowsDeviceType) override { return speaker.set(-1); }
    int32_t InitRecording() override { return microphone.init(); }
    int32_t InitPlayout() override { return speaker.init(); }
    bool RecordingIsInitialized() const override { return microphone.isReady; }
    bool PlayoutIsInitialized() const override { return speaker.isReady; }
    int32_t StartRecording() override { return microphone.start(); }
    int32_t StartPlayout() override { return speaker.start(); }
    int32_t StopRecording() override { return microphone.stop(); }
    int32_t StopPlayout() override { return speaker.stop(); }
    bool Recording() const override { return microphone.isRunning; }
    bool Playing() const override { return speaker.isRunning; }

private:
    static int16_t count(const Side& side) { return int16_t(firstDevice + side.devices.size()); }
};

struct Call {
    webrtc::scoped_refptr<ListedModule> module = webrtc::make_ref_counted<ListedModule>();
    std::shared_ptr<DevicePicks> picks = std::make_shared<DevicePicks>();
    webrtc::scoped_refptr<ChosenDevices> chosen =
        webrtc::make_ref_counted<ChosenDevices>(module, picks);
    ListedModule::Side& microphone = module->microphone;

    explicit Call(std::vector<std::string> devices) {
        microphone.devices = module->speaker.devices = std::move(devices);
    }

    void pick(const std::string& id) {
        picks->microphone.wanted = id;
        chosen->follow();
    }
    // What WebRTC does when the first link opens and when the last one closes.
    void link() {
        if (chosen->InitRecording() == 0) chosen->StartRecording();
        if (chosen->InitPlayout() == 0) chosen->StartPlayout();
    }
    void unlink() {
        chosen->StopRecording();
        chosen->StopPlayout();
    }
    const std::string& used() const { return picks->microphone.used; }
};

void aDeviceIsFoundWhereItStandsWhenItOpens() {
    Call call({"one", "two", "three"});
    call.pick("two");
    EXPECT(call.used() == "two");
    call.microphone.devices = {"two", "three"};
    call.chosen->follow();
    call.link();
    EXPECT(call.microphone.running == "two");
    EXPECT(call.used() == "two");

    call.unlink();
    call.microphone.devices = {"zero", "one", "two", "three"};
    call.link();
    EXPECT(call.microphone.running == "two");
}

void anOpenDeviceKeepsItsStreamWhenTheListMoves() {
    Call call({"one", "two"});
    call.pick("two");
    call.link();
    call.microphone.devices = {"two"};
    call.chosen->follow();
    EXPECT(call.microphone.running == "two");
    EXPECT(call.microphone.stops == 0);
}

void aRunningCallGoesOverToAnotherDevice() {
    Call call({"one", "two"});
    call.link();
    EXPECT(call.microphone.running == "default");
    call.pick("two");
    EXPECT(call.microphone.running == "two");
    EXPECT(call.used() == "two");
    EXPECT(call.module->speaker.stops == 0);
    call.pick("");
    EXPECT(call.microphone.running == "default");
    EXPECT(call.used().empty());
}

void aDeviceThatIsNotThereIsTheDefault() {
    Call call({"one"});
    call.pick("two");
    call.link();
    EXPECT(call.microphone.running == "default");
    EXPECT(call.used().empty());
    call.microphone.devices = {"one", "two"};
    call.chosen->follow();
    EXPECT(call.microphone.running == "two");
}

void aDeviceThatDoesNotOpenIsTriedOnceForEachList(bool failsAtStart) {
    Call call({"one", "two"});
    (failsAtStart ? call.microphone.refusesStart : call.microphone.refusesInit) = {"two"};
    call.link();
    call.pick("two");
    EXPECT(call.microphone.running == "default");
    EXPECT(call.used().empty());
    const int stops = call.microphone.stops;
    for (int reading = 0; reading < 3; ++reading) call.chosen->follow();
    EXPECT(call.microphone.stops == stops);

    call.microphone.devices = {"one", "two", "three"};
    call.chosen->follow();
    EXPECT(call.microphone.stops == stops + 1);
    EXPECT(call.microphone.running == "default");

    call.microphone.refusesStart.clear();
    call.microphone.refusesInit.clear();
    call.chosen->follow();
    EXPECT(call.microphone.running == "default");
    call.pick("one");
    call.pick("two");
    EXPECT(call.microphone.running == "two");
}

void aDeviceThatDoesNotOpenWithTheLinkIsTheDefault(bool failsAtStart) {
    Call call({"one", "two"});
    (failsAtStart ? call.microphone.refusesStart : call.microphone.refusesInit) = {"two"};
    call.pick("two");
    call.link();
    EXPECT(call.microphone.running == "default");
    EXPECT(call.used().empty());
}

}  // namespace

int main() {
    aDeviceIsFoundWhereItStandsWhenItOpens();
    anOpenDeviceKeepsItsStreamWhenTheListMoves();
    aRunningCallGoesOverToAnotherDevice();
    aDeviceThatIsNotThereIsTheDefault();
    for (const bool failsAtStart : {false, true}) {
        aDeviceThatDoesNotOpenIsTriedOnceForEachList(failsAtStart);
        aDeviceThatDoesNotOpenWithTheLinkIsTheDefault(failsAtStart);
    }
    std::printf("%d failed\n", failures);
    return failures == 0 ? 0 : 1;
}
