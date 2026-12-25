// The rules of ChosenDevices on a module made up here, which finds its device when it opens one
// and again when it starts it, as WebRTC's own do. A program without GoogleTest, whose build uses
// another C++ library.
#include "chosen_devices.h"

#include <cstdio>
#include <cstdlib>
#include <functional>
#include <set>
#include <string>
#include <vector>

#include "api/make_ref_counted.h"
#include "modules/audio_device/include/audio_device_default.h"
#include "rtc_base/thread.h"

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
// The time, in milliseconds.
int64_t now = 1000;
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
        // The device that runs, "default" for the system's default. Empty also once the sound
        // server has ended the stream, which WebRTC's modules do not notice.
        std::string running;
        std::string opened;
        int stops = 0;
        int inits = 0;
        int roles = 0;
        // The device that is the default, which only Windows' module tells.
        std::string standard = "one";
        // The device that sounds, also where the default was opened.
        std::string sounds;
        // Runs once, as the device starts.
        std::function<void()> beforeStart;

        std::string at(int place) const {
            const int device = place - firstDevice;
            return device < 0 || device >= int(devices.size()) ? "default"
                                                               : devices[size_t(device)];
        }
        int32_t name(uint16_t place, char* name, char* guid) const {
            if (place == uint16_t(-1)) {
                std::snprintf(guid, webrtc::kAdmMaxGuidSize, "%s", standard.c_str());
                return 0;
            }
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
        // Asked for as the system's default for calls, for which Windows lowers other programs.
        int32_t setRole() {
            ++roles;
            return set(-1);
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
            sounds = opened == "default" ? standard : opened;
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
    // As with WebRTC's echo canceller on Windows.
    bool needsSpeaker = false;
    // Whether the speaker that the open microphone's canceller hears has stopped.
    bool isDeaf = false;
    // Whether the devices have no ids, as with PulseAudio, whose server is asked for them.
    static inline bool isPulse = false;
    // Whether the server went away and came back. A dead stream goes on as if it ran.
    bool isLost = false;

    int32_t Terminate() override {
        isInitialized_ = false;
        return 0;
    }
    int32_t Init() override {
        isInitialized_ = true;
        isLost = false;
        return 0;
    }
    bool Initialized() const override { return isInitialized_; }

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
    int32_t SetRecordingDevice(WindowsDeviceType) override { return microphone.setRole(); }
    int32_t SetPlayoutDevice(uint16_t index) override { return speaker.set(index); }
    int32_t SetPlayoutDevice(WindowsDeviceType) override { return speaker.setRole(); }
    int32_t InitRecording() override {
        if (!microphone.isReady) isDeaf = false;
        return isLost ? -1 : microphone.init();
    }
    int32_t InitPlayout() override { return isLost ? -1 : speaker.init(); }
    bool RecordingIsInitialized() const override { return microphone.isReady; }
    bool PlayoutIsInitialized() const override { return speaker.isReady; }
    int32_t StartRecording() override {
        return needsSpeaker && !speaker.isRunning ? -1 : microphone.start();
    }
    int32_t StartPlayout() override { return speaker.start(); }
    int32_t StopRecording() override { return microphone.stop(); }
    int32_t StopPlayout() override {
        isDeaf = isDeaf || microphone.isReady;
        return speaker.stop();
    }
    bool Recording() const override { return microphone.isRunning; }
    bool Playing() const override { return speaker.isRunning; }
    int32_t RegisterAudioCallback(webrtc::AudioTransport* given) override {
        if (microphone.isRunning || speaker.isRunning) return -1;
        transport = given;
        return 0;
    }

    webrtc::AudioTransport* transport = nullptr;
    // What the threads of the two streams do every 10 ms, until the system ends one.
    void record() {
        uint32_t level = 0;
        transport->RecordedDataIsAvailable(nullptr, 480, 2, 1, 48000, 0, 0, 0, false, level,
                                           std::nullopt);
    }
    void play() {
        size_t given = 0;
        int64_t elapsed = 0, ntp = 0;
        transport->NeedMorePlayData(480, 2, 1, 48000, nullptr, given, &elapsed, &ntp);
    }

private:
    int16_t count(const Side& side) const {
        return int16_t(firstDevice + (isLost ? 0 : side.devices.size()));
    }

    bool isInitialized_ = true;
};

// WebRTC's side of the sound.
struct Transport : webrtc::AudioTransport {
    int recorded = 0;
    int played = 0;

    int32_t RecordedDataIsAvailable(const void*, size_t, size_t, size_t, uint32_t, uint32_t,
                                    int32_t, uint32_t, bool, uint32_t&) override {
        ++recorded;
        return 0;
    }
    int32_t NeedMorePlayData(size_t count, size_t, size_t, uint32_t, void*, size_t& given,
                             int64_t*, int64_t*) override {
        ++played;
        given = count;
        return 0;
    }
    void PullRenderData(int, int, size_t, size_t, void*, int64_t*, int64_t*) override {}
};

struct Call {
    webrtc::scoped_refptr<ListedModule> module = webrtc::make_ref_counted<ListedModule>();
    std::shared_ptr<DevicePicks> picks = std::make_shared<DevicePicks>();
    webrtc::scoped_refptr<ChosenDevices> chosen;
    ListedModule::Side& microphone = module->microphone;

    // With Windows' ways, or those of PulseAudio.
    explicit Call(std::vector<std::string> devices, bool needsSpeaker = false,
                  std::shared_ptr<Chimes> chimes = nullptr)
        : chosen(webrtc::make_ref_counted<ChosenDevices>(
              module, picks, needsSpeaker ? ChosenDevices::windows : SoundSystem{},
              std::move(chimes), [] { return now; })) {
        microphone.devices = module->speaker.devices = std::move(devices);
        module->needsSpeaker = needsSpeaker;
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
    // Readings two seconds apart, over which the named streams run.
    void pass(int readings, bool records, bool plays) {
        for (int reading = 0; reading < readings; ++reading) {
            for (int part = 0; part < 4; ++part) {
                now += 500;
                if (records) module->record();
                if (plays) module->play();
            }
            chosen->follow();
        }
    }
    void unlink() {
        chosen->StopRecording();
        chosen->StopPlayout();
    }
    // Whether what is said is recorded.
    bool isHeard() const {
        return microphone.isRunning &&
               (!module->needsSpeaker || (module->speaker.isRunning && !module->isDeaf));
    }
    // What each reading of the devices does.
    void plug(std::vector<std::string> devices) {
        microphone.devices = std::move(devices);
        chosen->follow();
    }
    void replug(const std::string& id);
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
    EXPECT(call.chosen->InitRecording() == 0);
    EXPECT(call.used() == "none");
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

// With no device left nothing opens, since PulseAudio's default is then a speaker's monitor.
void theOnlyDeviceReturnsToTheCall(const std::string& pick) {
    Call call({"one"});
    call.pick(pick);
    call.link();
    // The app no longer asks for a pick that is gone, and the server has ended the stream or
    // moved it to the monitor.
    call.picks->microphone.wanted.clear();
    call.microphone.running = pick.empty() ? "" : "monitor";
    const int inits = call.microphone.inits;
    for (int reading = 0; reading < 3; ++reading) call.plug({});
    EXPECT(call.used() == "none");
    EXPECT(call.microphone.running.empty());
    EXPECT(!call.microphone.isRunning);
    EXPECT(call.microphone.inits == inits);

    call.picks->microphone.wanted = pick;
    call.plug({"one"});
    EXPECT(call.microphone.running == (pick.empty() ? "default" : pick));
    EXPECT(call.used() == (pick.empty() ? "default" : pick));
    EXPECT(call.module->speaker.stops == 0);
}

void aMicrophonePluggedInDuringTheCallIsUsed() {
    Call call({});
    call.link();
    EXPECT(call.used() == "none");
    call.chosen->follow();
    EXPECT(call.microphone.inits == 0);
    call.plug({"one"});
    EXPECT(call.microphone.running == "default");
    EXPECT(call.used() == "default");
}

void whatDoesNotOpenIsTriedOnceForEachList(bool failsAtStart) {
    Call call({"one"});
    auto& refuses = failsAtStart ? call.microphone.refusesStart : call.microphone.refusesInit;
    refuses = {"default", "one"};
    call.pick("one");
    call.link();
    EXPECT(call.used() == "none");
    call.chosen->follow();
    const int inits = call.microphone.inits;
    for (int reading = 0; reading < 3; ++reading) call.chosen->follow();
    EXPECT(call.microphone.inits == inits);
    refuses.clear();
    call.plug({"one", "two"});
    EXPECT(call.used() == "one");
}

void aMutedMicrophoneStaysClosed(const std::string& pick) {
    const std::string running = pick.empty() ? "default" : pick;
    Call call({"one", "two"});
    call.pick(pick);
    call.link();
    call.chosen->setMuted(true);
    EXPECT(!call.microphone.isRunning);
    EXPECT(!call.microphone.isReady);
    EXPECT(call.used() == "none");
    EXPECT(call.module->speaker.running == "default");

    const int inits = call.microphone.inits;
    call.plug({"two"});
    call.plug({"one", "two"});
    call.link();
    EXPECT(call.microphone.inits == inits);
    EXPECT(call.used() == "none");

    call.chosen->setMuted(false);
    EXPECT(call.microphone.running == running);
    EXPECT(call.used() == (pick.empty() ? "default" : pick));

    // WebRTC itself stops the microphone at a mute and starts it as that ends.
    call.chosen->setMuted(true);
    call.chosen->StopRecording();
    call.chosen->setMuted(false);
    EXPECT(!call.microphone.isRunning);
    call.link();
    EXPECT(call.microphone.running == running);

    // Muted before the first link opens.
    call.unlink();
    call.chosen->setMuted(true);
    call.link();
    EXPECT(!call.microphone.isRunning);
    call.chosen->setMuted(false);
    EXPECT(call.microphone.running == running);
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
    EXPECT(call.used() == "none");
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

// A link that was still being made as the call ended asks for its devices after that, and ends
// while the next call uses the same picks.
void nothingOpensAfterTheCallEnded(bool needsSpeaker) {
    Call call({"one"}, needsSpeaker);
    call.link();
    EXPECT(call.used() == "default");
    call.chosen->retire();
    EXPECT(call.microphone.running.empty() && call.module->speaker.running.empty());
    EXPECT(call.used() == "none");

    call.link();
    call.chosen->setMuted(true);
    call.chosen->setMuted(false);
    call.plug({"one", "two"});
    EXPECT(call.microphone.running.empty() && call.module->speaker.running.empty());

    call.picks->microphone.used = "one";
    call.unlink();
    EXPECT(call.used() == "one");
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
    for (const auto& id : ids)
        devices.push_back({"alsa." + id, "Device " + id + ", in full", uint32_t(devices.size())});
    return devices;
}

// Takes a device away and puts it back between two readings.
void Call::replug(const std::string& id) {
    static uint32_t serial = 100;
    for (auto* devices : {&pulse.sources, &pulse.sinks})
        for (auto& device : *devices)
            if (device.name == "alsa." + id) device.serial = ++serial;
    chosen->follow();
}

void aDeviceThatWasAwayBetweenTwoReadingsReturnsToTheCall() {
    ListedModule::isPulse = true;
    pulseAnswer = PulseAnswer::devices;
    pulse = {pulseNames({"one", "two"}), pulseNames({"one", "two"})};
    Call call({"one", "two"});
    ListedModule::Side& speaker = call.module->speaker;
    call.picks->speaker.wanted = "alsa.one";
    call.pick("alsa.one");
    call.link();
    call.chosen->follow();
    EXPECT(call.microphone.stops == 0 && speaker.stops == 0);
    // PipeWire moves the streams to the devices left and leaves them there.
    call.microphone.running = speaker.running = "two";
    call.replug("one");
    EXPECT(call.microphone.running == "one");
    EXPECT(speaker.running == "one");
    call.replug("two");
    EXPECT(call.microphone.stops == 1 && speaker.stops == 1);

    // The default goes on while any device of the list has stayed.
    call.picks->speaker.wanted.clear();
    call.pick("");
    const int stops = call.microphone.stops;
    call.replug("one");
    call.replug("two");
    EXPECT(call.microphone.stops == stops);
    call.microphone.devices = speaker.devices = {"one"};
    pulse = {pulseNames({"one"}), pulseNames({"one"})};
    call.chosen->follow();
    call.microphone.running = speaker.running = "";
    call.replug("one");
    EXPECT(call.microphone.running == "default");
    EXPECT(speaker.running == "default");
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
        // WebRTC would wait half a minute for the server, so nothing is opened.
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

void aServerThatStartedAgainIsConnectedToAgain() {
    ListedModule::isPulse = true;
    pulseAnswer = PulseAnswer::devices;
    pulse = {pulseNames({"one"}), pulseNames({"one"})};
    for (const std::string pick : {"", "alsa.one"}) {
        const std::string running = pick.empty() ? "default" : "one";
        Call call({"one"});
        call.pick(pick);
        // With no link open it is found out when the first one opens.
        call.module->isLost = true;
        call.chosen->follow();
        EXPECT(call.module->isLost);
        call.link();
        EXPECT(call.used() == "none");
        call.chosen->follow();
        EXPECT(call.microphone.running == running);
        EXPECT(call.module->speaker.running == "default");
        EXPECT(call.used() == (pick.empty() ? "default" : pick));

        call.module->isLost = true;
        const int inits = call.microphone.inits;
        call.chosen->follow();
        EXPECT(call.microphone.inits == inits + 1);
        EXPECT(call.microphone.running == running);
        call.chosen->follow();
        EXPECT(call.microphone.inits == inits + 1);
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

void aCallNeedsAServerWithAMicrophone() {
    // Nothing here reaches the desktop's own server.
    setenv("PULSE_SERVER", "tcp:127.0.0.1:1", 1);
    setenv("PULSE_COOKIE", "/nonexistent/cookie", 1);
    pulse = {{}, pulseNames({"one"})};
    const auto starts = [](PulseAnswer answer, KannuCallStatus expected, const std::string& why) {
        pulseAnswer = answer;
        const KannuCallOptions options = {.audio = KANNU_CALL_AUDIO_DEVICES};
        const KannuCallCallbacks callbacks = {};
        char* error = nullptr;
        KannuCallEngine* engine = kannu_call_engine_new(&options, &callbacks, nullptr);
        EXPECT(kannu_call_engine_start(engine, &error) == expected);
        EXPECT(error && why == error);
        kannu_call_string_free(error);
        kannu_call_engine_free(engine);
    };
    starts(PulseAnswer::devices, KANNU_CALL_NO_MICROPHONE, "no device to record from");
    starts(PulseAnswer::noServer, KANNU_CALL_FAILED, "there is no sound server");
    starts(PulseAnswer::noAnswer, KANNU_CALL_FAILED, "the sound server does not answer");
    // A server that went away between its answer and WebRTC's own connection to it.
    pulse.sources = pulseNames({"one"});
    starts(PulseAnswer::devices, KANNU_CALL_FAILED, "WebRTC started no audio device module");
}

// What the speaker does with a chime for as long as it runs. The time is real: the waits are the
// module's own.
void sound(webrtc::Thread& thread, const Call& call, Chimes& chimes, int milliseconds) {
    for (int i = 0; i < milliseconds / 10; ++i) {
        std::vector<float> piece(480);
        if (call.module->speaker.isRunning) chimes.read(piece.data(), piece.size(), 48000, 1);
        thread.ProcessMessages(10);
    }
}

void theSpeakerStaysForAChime(webrtc::Thread& thread, bool needsSpeaker) {
    const auto chimes = std::make_shared<Chimes>();
    Call call({"one"}, needsSpeaker, chimes);
    const ListedModule::Side& speaker = call.module->speaker;
    call.link();
    call.unlink();
    EXPECT(!speaker.isRunning);

    // The last other one goes: their link closes, and the chime says so.
    call.link();
    chimes->play(KANNU_CALL_CHIME_WENT);
    call.unlink();
    EXPECT(!call.microphone.isRunning);
    EXPECT(speaker.isRunning && !call.chosen->Playing());
    sound(thread, call, *chimes, 200);
    EXPECT(speaker.isRunning && chimes->isSounding());
    sound(thread, call, *chimes, 500);
    EXPECT(!speaker.isRunning && !chimes->isSounding());

    // A link that comes meanwhile keeps the speaker that runs.
    call.link();
    chimes->play(KANNU_CALL_CHIME_WENT);
    call.unlink();
    call.link();
    EXPECT(speaker.isRunning && call.chosen->Playing());
    sound(thread, call, *chimes, 700);
    EXPECT(speaker.isRunning && call.chosen->Playing());

    // The end of the call waits for none.
    chimes->play(KANNU_CALL_CHIME_WENT);
    call.unlink();
    EXPECT(speaker.isRunning);
    call.chosen->retire();
    EXPECT(!speaker.isRunning);
    sound(thread, call, *chimes, 100);
    EXPECT(!speaker.isRunning);
}

void theSpeakerPlaysForAsLongAsTheMicrophoneNeedsIt() {
    Call call({"one", "two"}, true);
    const ListedModule::Side& speaker = call.module->speaker;
    // WebRTC opens the microphone before anybody is there to play.
    EXPECT(call.chosen->InitRecording() == 0 && call.chosen->StartRecording() == 0);
    EXPECT(call.isHeard());
    EXPECT(!call.chosen->Playing());
    EXPECT(call.chosen->InitPlayout() == 0 && call.chosen->StartPlayout() == 0);
    EXPECT(call.chosen->Playing());
    EXPECT(speaker.inits == 1);

    // The last one to play leaves, and the links stay open.
    call.chosen->StopPlayout();
    EXPECT(!call.chosen->Playing());
    EXPECT(call.isHeard());
    call.picks->speaker.wanted = "two";
    call.chosen->follow();
    EXPECT(speaker.running == "two");
    EXPECT(call.isHeard());

    call.chosen->setMuted(true);
    EXPECT(!speaker.isRunning);
    EXPECT(!call.microphone.isRunning);
    call.chosen->follow();
    EXPECT(!speaker.isRunning);
    call.chosen->setMuted(false);
    EXPECT(call.isHeard());

    call.chosen->StopRecording();
    EXPECT(!speaker.isRunning);
    call.link();
    call.chosen->StopRecording();
    EXPECT(speaker.isRunning);
    call.chosen->StopPlayout();
    EXPECT(!speaker.isRunning);
}

void theMicrophoneIsOpenedAgainWithAnotherSpeaker() {
    Call call({"one", "two"}, true);
    const ListedModule::Side& speaker = call.module->speaker;
    call.link();
    EXPECT(call.isHeard());
    call.picks->speaker.wanted = "two";
    call.chosen->follow();
    EXPECT(speaker.running == "two");
    EXPECT(call.isHeard());
    EXPECT(call.used() == "default");
    // Another microphone leaves the speaker as it is.
    const int stops = speaker.stops;
    call.pick("two");
    EXPECT(call.isHeard());
    EXPECT(speaker.stops == stops);
    // One that is muted stays closed.
    call.chosen->setMuted(true);
    call.picks->speaker.wanted = "one";
    call.chosen->follow();
    EXPECT(speaker.running == "one");
    EXPECT(!call.microphone.isRunning);
}

void theDefaultIsFollowedWhereItIsTold() {
    Call call({"one", "two", "three"}, true);
    ListedModule::Side& speaker = call.module->speaker;
    call.link();
    call.chosen->follow();
    EXPECT(speaker.sounds == "one" && speaker.stops == 0);
    EXPECT(call.microphone.sounds == "one" && call.microphone.stops == 0);
    // As when a headset is unplugged and the speakers become the default.
    speaker.standard = call.microphone.standard = "two";
    speaker.devices = {"two", "three"};
    call.plug({"two", "three"});
    EXPECT(speaker.sounds == "two");
    EXPECT(call.microphone.sounds == "two");
    EXPECT(call.isHeard());
    // A picked one stays when the default changes.
    call.pick("three");
    const int stops = call.microphone.stops;
    call.microphone.standard = "three";
    call.chosen->follow();
    EXPECT(call.microphone.stops == stops);
}

void theDefaultIsOpenedByItsPlaceWhereItIsTold() {
    Call call({"one", "two", "three"}, true);
    ListedModule::Side& speaker = call.module->speaker;
    speaker.standard = call.microphone.standard = "two";
    // As WebRTC does when it starts.
    const auto standard = webrtc::AudioDeviceModule::kDefaultCommunicationDevice;
    EXPECT(call.chosen->SetPlayoutDevice(standard) == 0);
    EXPECT(call.chosen->SetRecordingDevice(standard) == 0);
    EXPECT(speaker.at(speaker.index) == "two");
    call.link();
    EXPECT(speaker.running == "two" && call.microphone.running == "two");
    EXPECT(call.used() == "default");
    EXPECT(call.picks->speaker.used == "");
    // Another device moves into its place as it starts.
    call.unlink();
    speaker.beforeStart = [&] { speaker.devices = {"zero", "one", "two", "three"}; };
    call.link();
    EXPECT(speaker.running == "two");
    EXPECT(call.picks->speaker.used == "");
    speaker.beforeStart = [&] { speaker.devices = {"one", "two", "three"}; };
    speaker.standard = "three";
    call.chosen->follow();
    EXPECT(speaker.running == "three");
    call.pick("three");
    call.pick("");
    EXPECT(call.microphone.running == "two");
    EXPECT(speaker.roles == 0 && call.microphone.roles == 0);
    // One that is not in the list is still asked for.
    call.microphone.standard = "four";
    call.chosen->follow();
    EXPECT(call.microphone.running == "default" && call.microphone.roles == 1);
    EXPECT(call.used() == "default");
}

void aToldDefaultThatDoesNotStartIsTriedAtTheNextReading() {
    Call call({"one"}, true);
    call.module->speaker.refusesStart = {"one"};
    call.link();
    EXPECT(!call.isHeard());
    EXPECT(call.used() == "none");
    call.module->speaker.refusesStart.clear();
    call.chosen->follow();
    EXPECT(call.isHeard());
    EXPECT(call.used() == "default");
}

void aToldDefaultThatMovesEachTimeIsNotTriedForGood() {
    Call call({"one"}, true);
    ListedModule::Side& speaker = call.module->speaker;
    const std::function<void()> move = [&] {
        speaker.devices.insert(speaker.devices.begin(), "another");
        speaker.beforeStart = move;
    };
    move();
    EXPECT(call.chosen->InitPlayout() == 0);
    EXPECT(call.chosen->StartPlayout() == -1);
    speaker.beforeStart = {};
    call.chosen->follow();
    EXPECT(speaker.running == "one");
}

void aMicrophoneThatNeedsASpeakerWaitsForOne() {
    Call call({"one"}, true);
    call.module->speaker.devices.clear();
    call.link();
    for (int reading = 0; reading < 3; ++reading) call.chosen->follow();
    EXPECT(!call.isHeard());
    EXPECT(call.used() == "none");
    call.module->speaker.devices = {"two"};
    call.chosen->follow();
    EXPECT(call.isHeard());
    EXPECT(call.used() == "default");
}

void aStreamTheSystemEndedIsOpenedAgain() {
    Transport transport;
    Call call({"one"}, true);
    ListedModule::Side& speaker = call.module->speaker;
    EXPECT(call.chosen->RegisterAudioCallback(&transport) == 0);
    call.link();
    call.pass(5, true, true);
    EXPECT(transport.recorded == 20 && transport.played == 20);
    EXPECT(call.microphone.inits == 1 && speaker.inits == 1);

    call.pass(1, false, true);
    EXPECT(call.microphone.inits == 2 && speaker.inits == 1);
    EXPECT(call.isHeard());
    call.pass(5, true, true);
    EXPECT(call.microphone.inits == 2);

    // The canceller of the open microphone heard the speaker that ended.
    call.pass(1, true, false);
    EXPECT(call.microphone.inits == 3 && speaker.inits == 2);
    EXPECT(call.isHeard());
    call.pass(5, true, true);
    EXPECT(call.microphone.inits == 3 && speaker.inits == 2);
}

void aStreamThatNeverRunsIsOpenedLessAndLessOften() {
    Transport transport;
    Call call({"one"}, true);
    call.chosen->RegisterAudioCallback(&transport);
    call.link();
    // After 2, 4, 8, 16, 32 and then every 60 seconds.
    call.pass(31, false, true);
    EXPECT(call.microphone.inits == 6);
    call.pass(29, false, true);
    EXPECT(call.microphone.inits == 6);
    call.pass(1, false, true);
    EXPECT(call.microphone.inits == 7);
    // One that ran again is waited for as at first.
    call.pass(1, true, true);
    call.pass(1, false, true);
    EXPECT(call.microphone.inits == 8);
}

void aMutedMicrophoneHasNotEnded() {
    Transport transport;
    Call call({"one"}, true);
    call.chosen->RegisterAudioCallback(&transport);
    call.link();
    call.chosen->setMuted(true);
    call.pass(5, false, true);
    EXPECT(call.microphone.inits == 1 && !call.microphone.isRunning);
    call.chosen->setMuted(false);
    call.pass(5, true, true);
    EXPECT(call.microphone.inits == 2);
}

// As when another program had taken it for itself.
void aDeviceThatComesFreeIsOpenedWhereStreamsEnd() {
    Transport transport;
    Call call({"one"}, true);
    call.chosen->RegisterAudioCallback(&transport);
    call.link();
    call.microphone.refusesInit = {"one", "default"};
    call.pass(1, false, true);
    EXPECT(call.used() == "none");
    call.microphone.refusesInit.clear();
    call.pass(4, false, true);
    EXPECT(call.used() == "none");
    call.pass(1, false, true);
    EXPECT(call.used() == "default");
    EXPECT(call.isHeard());
}

void aQuietStreamIsLeftAloneWhereNoneEnds() {
    Transport transport;
    Call call({"one"});
    call.chosen->RegisterAudioCallback(&transport);
    call.link();
    call.pass(40, false, false);
    EXPECT(call.microphone.inits == 1 && call.module->speaker.inits == 1);
}

void nothingPlaysForAMicrophoneThatNeedsNoSpeaker() {
    Call call({"one"});
    EXPECT(call.chosen->InitRecording() == 0 && call.chosen->StartRecording() == 0);
    EXPECT(call.isHeard());
    EXPECT(call.module->speaker.inits == 0);
    call.link();
    call.chosen->StopPlayout();
    EXPECT(!call.module->speaker.isRunning);
    EXPECT(call.isHeard());
}

}  // namespace

PulseAnswer kannu_webrtc::pulseDevices(PulseDevices& found) {
    found = pulse;
    return pulseAnswer;
}

int main() {
    webrtc::AutoThread thread;
    aDeviceIsFoundWhereItStandsWhenItOpens();
    anOpenDeviceKeepsItsStreamWhenTheListMoves();
    aRunningCallGoesOverToAnotherDevice();
    aDeviceThatIsNotThereIsTheDefault();
    for (const bool failsAtStart : {false, true}) {
        aDeviceThatDoesNotOpenIsTriedOnceForEachList(failsAtStart);
        aDeviceThatDoesNotOpenWithTheLinkIsTheDefault(failsAtStart);
        whatDoesNotOpenIsTriedOnceForEachList(failsAtStart);
    }
    for (const std::string pick : {"", "one"}) {
        theOnlyDeviceReturnsToTheCall(pick);
        aMutedMicrophoneStaysClosed(pick);
    }
    aMicrophonePluggedInDuringTheCallIsUsed();
    theSpeakerPlaysForAsLongAsTheMicrophoneNeedsIt();
    theMicrophoneIsOpenedAgainWithAnotherSpeaker();
    for (const bool needsSpeaker : {false, true}) theSpeakerStaysForAChime(thread, needsSpeaker);
    theDefaultIsFollowedWhereItIsTold();
    theDefaultIsOpenedByItsPlaceWhereItIsTold();
    aToldDefaultThatDoesNotStartIsTriedAtTheNextReading();
    aToldDefaultThatMovesEachTimeIsNotTriedForGood();
    aMicrophoneThatNeedsASpeakerWaitsForOne();
    nothingPlaysForAMicrophoneThatNeedsNoSpeaker();
    aStreamTheSystemEndedIsOpenedAgain();
    aStreamThatNeverRunsIsOpenedLessAndLessOften();
    aMutedMicrophoneHasNotEnded();
    aDeviceThatComesFreeIsOpenedWhereStreamsEnd();
    aQuietStreamIsLeftAloneWhereNoneEnds();
    anotherPickIsTriedWhereNothingOpened();
    nothingOpensAfterTheLastLinkClosed();
    for (const bool needsSpeaker : {false, true}) nothingOpensAfterTheCallEnded(needsSpeaker);
    aDeviceThatMovesAsItStartsIsOpenedAgain();
    aPulseAudioDeviceIsFoundByTheNameItsServerGives();
    aDeviceThatWasAwayBetweenTwoReadingsReturnsToTheCall();
    aServerThatDoesNotAnswerIsAskedAgain();
    aServerThatStartedAgainIsConnectedToAgain();
    aCallNeedsAServerWithAMicrophone();
    std::printf("%d failed\n", failures);
    return failures == 0 ? 0 : 1;
}
