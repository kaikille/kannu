// The rules of ChosenDevices on a module made up here, which finds its device when it opens one
// and again when it starts it, as WebRTC's own do. A program without GoogleTest, whose build uses
// another C++ library.
#include "chosen_devices.h"

#include <cstdio>
#include <functional>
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

// What the PulseAudio server says, in place of pulse_devices.cc.
PulseAnswer pulseAnswer = PulseAnswer::noServer;
PulseDevices pulse;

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
        int inits = 0;
        // Runs once, as the device starts.
        std::function<void()> beforeStart;

        std::string at(int place) const {
            const int device = place - firstDevice;
            return device < 0 || device >= int(devices.size()) ? "default"
                                                               : devices[size_t(device)];
        }
        int32_t name(uint16_t place, char* name, char* guid) const {
            if (place >= firstDevice + devices.size()) return -1;
            std::snprintf(name, webrtc::kAdmMaxDeviceNameSize, "Device %s", at(place).c_str());
            if (!isPulse) std::snprintf(guid, webrtc::kAdmMaxGuidSize, "%s", at(place).c_str());
            return 0;
        }
        int32_t set(int place) {
            if (isReady || place >= int(firstDevice + devices.size())) return -1;
            index = place;
            return 0;
        }
        int32_t init() {
            if (isReady) return 0;
            ++inits;
            opened = at(index);
            if (refusesInit.contains(opened)) return -1;
            isReady = true;
            return 0;
        }
        int32_t start() {
            if (isRunning) return 0;
            if (const auto before = std::exchange(beforeStart, {})) before();
            opened = at(index);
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
    // Whether the devices have no ids, as with PulseAudio, whose server is asked for them.
    static inline bool isPulse = false;

    int32_t ActiveAudioLayer(AudioLayer* layer) const override {
        *layer = isPulse ? kLinuxPulseAudio : kLinuxAlsaAudio;
        return 0;
    }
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
    // What each reading of the devices does.
    void plug(std::vector<std::string> devices) {
        microphone.devices = std::move(devices);
        chosen->follow();
    }
    // The device that records, "default" for the system's default and "none" for none.
    std::string used() const {
        const auto& id = picks->microphone.used;
        return !id ? "none" : id->empty() ? "default" : *id;
    }
};

void aDeviceIsFoundWhereItStandsWhenItOpens() {
    Call call({"one", "two", "three"});
    call.pick("two");
    EXPECT(call.used() == "none");
    EXPECT(call.microphone.inits == 0);
    call.plug({"two", "three"});
    call.link();
    EXPECT(call.microphone.running == "two");
    EXPECT(call.used() == "two");

    call.unlink();
    EXPECT(call.used() == "none");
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
    EXPECT(call.used() == "default");
}

void aDeviceThatIsNotThereIsTheDefault() {
    Call call({"one"});
    call.pick("two");
    call.link();
    EXPECT(call.microphone.running == "default");
    EXPECT(call.used() == "default");
    call.plug({"one", "two"});
    EXPECT(call.microphone.running == "two");
}

// With no device left the default does not open either.
void theOnlyDeviceReturnsToTheCall(const std::string& pick, bool failsAtStart) {
    Call call({"one"});
    auto& refuses = failsAtStart ? call.microphone.refusesStart : call.microphone.refusesInit;
    call.pick(pick);
    call.link();
    // The app no longer asks for a pick that is gone. The default's stream ends by itself.
    call.picks->microphone.wanted.clear();
    if (pick.empty()) call.microphone.stop();
    refuses = {"default"};
    call.plug({});
    EXPECT(call.used() == "none");
    EXPECT(call.microphone.running.empty());
    const int inits = call.microphone.inits;
    for (int reading = 0; reading < 3; ++reading) call.chosen->follow();
    EXPECT(call.microphone.inits == inits);

    refuses.clear();
    call.picks->microphone.wanted = pick;
    call.plug({"one"});
    EXPECT(call.microphone.running == (pick.empty() ? "default" : pick));
    EXPECT(call.used() == (pick.empty() ? "default" : pick));
    EXPECT(call.module->speaker.stops == 0);
}

void aMicrophonePluggedInDuringTheCallIsUsed(bool failsAtStart) {
    Call call({});
    auto& refuses = failsAtStart ? call.microphone.refusesStart : call.microphone.refusesInit;
    refuses = {"default"};
    call.link();
    EXPECT(call.used() == "none");
    call.chosen->follow();
    refuses.clear();
    call.plug({"one"});
    EXPECT(call.microphone.running == "default");
    EXPECT(call.used() == "default");
}

void anotherPickIsTriedWhereNothingOpened() {
    Call call({"one", "two"});
    call.microphone.refusesInit = {"default", "one"};
    call.pick("one");
    call.link();
    EXPECT(call.used() == "none");
    call.pick("two");
    EXPECT(call.microphone.running == "two");
}

void nothingOpensAfterTheLastLinkClosed() {
    Call call({"one"});
    call.microphone.refusesInit = {"default"};
    call.link();
    call.unlink();
    call.microphone.refusesInit.clear();
    call.plug({"one", "two"});
    EXPECT(call.microphone.running.empty());

    call.link();
    EXPECT(call.microphone.running == "default");
    call.chosen->Terminate();
    call.plug({"one"});
    EXPECT(call.microphone.running.empty());
    EXPECT(call.used() == "none");
}

void aDeviceThatMovesAsItStartsIsOpenedAgain() {
    Call call({"one", "two"});
    call.pick("two");
    call.microphone.beforeStart = [&] { call.microphone.devices = {"zero", "one", "two"}; };
    call.link();
    EXPECT(call.microphone.running == "two");
    EXPECT(call.used() == "two");

    // One that never stays where it was gives way to the default.
    call.unlink();
    std::function<void()> move = [&] {
        call.microphone.devices.insert(call.microphone.devices.begin(), "more");
        call.microphone.beforeStart = move;
    };
    call.microphone.beforeStart = move;
    call.link();
    EXPECT(call.microphone.running == "default");
    EXPECT(call.used() == "default");
}

std::vector<PulseDevice> pulseNames(const std::vector<std::string>& ids) {
    std::vector<PulseDevice> devices;
    for (const auto& id : ids) devices.push_back({"alsa." + id, "Device " + id + ", in full"});
    return devices;
}

void aPulseAudioDeviceIsFoundByTheNameItsServerGives() {
    ListedModule::isPulse = true;
    pulseAnswer = PulseAnswer::devices;
    pulse = {pulseNames({"one", "two"}), pulseNames({"one", "two"})};
    Call call({"one", "two"});
    call.pick("alsa.two");
    call.link();
    EXPECT(call.microphone.running == "two");
    EXPECT(call.used() == "alsa.two");

    // The server names other devices than WebRTC does: the pick's place is not known.
    call.unlink();
    pulse.sources = pulseNames({"two", "one"});
    call.link();
    EXPECT(call.microphone.running == "default");
    call.chosen->follow();
    EXPECT(call.microphone.running == "default");
    pulse.sources = pulseNames({"one", "two"});
    call.chosen->follow();
    EXPECT(call.microphone.running == "two");
}

void aServerThatDoesNotAnswerIsAskedAgain() {
    ListedModule::isPulse = true;
    pulse = {pulseNames({"one"}), pulseNames({"one"})};
    for (const std::string pick : {"", "alsa.one"}) {
        pulseAnswer = PulseAnswer::noAnswer;
        Call call({"one"});
        call.pick(pick);
        call.link();
        // WebRTC would wait for the server without an end, so nothing is opened.
        EXPECT(call.microphone.inits == 0);
        EXPECT(call.used() == "none");
        call.chosen->follow();
        EXPECT(call.microphone.inits == 0);

        pulseAnswer = PulseAnswer::devices;
        call.chosen->follow();
        EXPECT(call.microphone.running == (pick.empty() ? "default" : "one"));

        // A running call goes on while the server is silent.
        pulseAnswer = PulseAnswer::noAnswer;
        call.pick("alsa.two");
        EXPECT(call.microphone.running == (pick.empty() ? "default" : "one"));
    }
}

void aDeviceThatDoesNotOpenIsTriedOnceForEachList(bool failsAtStart) {
    Call call({"one", "two"});
    (failsAtStart ? call.microphone.refusesStart : call.microphone.refusesInit) = {"two"};
    call.link();
    call.pick("two");
    EXPECT(call.microphone.running == "default");
    EXPECT(call.used() == "default");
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
    EXPECT(call.used() == "default");
}

}  // namespace

PulseAnswer kannu_webrtc::pulseDevices(PulseDevices& found) {
    found = pulse;
    return pulseAnswer;
}

int main() {
    aDeviceIsFoundWhereItStandsWhenItOpens();
    anOpenDeviceKeepsItsStreamWhenTheListMoves();
    aRunningCallGoesOverToAnotherDevice();
    aDeviceThatIsNotThereIsTheDefault();
    for (const bool failsAtStart : {false, true}) {
        aDeviceThatDoesNotOpenIsTriedOnceForEachList(failsAtStart);
        aDeviceThatDoesNotOpenWithTheLinkIsTheDefault(failsAtStart);
        for (const std::string pick : {"", "one"}) theOnlyDeviceReturnsToTheCall(pick, failsAtStart);
        aMicrophonePluggedInDuringTheCallIsUsed(failsAtStart);
    }
    anotherPickIsTriedWhereNothingOpened();
    nothingOpensAfterTheLastLinkClosed();
    aDeviceThatMovesAsItStartsIsOpenedAgain();
    aPulseAudioDeviceIsFoundByTheNameItsServerGives();
    aServerThatDoesNotAnswerIsAskedAgain();
    std::printf("%d failed\n", failures);
    return failures == 0 ? 0 : 1;
}
