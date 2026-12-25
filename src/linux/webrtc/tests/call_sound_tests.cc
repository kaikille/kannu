// What the engine does to a call's sound between WebRTC and the devices: the push-to-talk gate,
// the time over a pause, the volume of each person and the chimes. A program without GoogleTest,
// whose build uses another C++ library.
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <functional>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <utility>
#include <vector>

#include "api/make_ref_counted.h"
#include "call_mixer.h"
#include "chimes.h"
#include "pause_clock.h"
#include "talk_gate.h"

// WebRTC lets a class of this name alone make a packet outside it. Its own needs GoogleMock.
class webrtc::MockTransformableFrame : public webrtc::TransformableFrameInterface {
public:
    explicit MockTransformableFrame(uint32_t time) : TransformableFrameInterface(Passkey()), time_(time) {}
    std::span<const uint8_t> GetData() const override { return {}; }
    void SetData(std::span<const uint8_t>) override {}
    uint8_t GetPayloadType() const override { return 111; }
    uint32_t GetSsrc() const override { return 1; }
    uint32_t GetTimestamp() const override { return time_; }
    void SetRTPTimestamp(uint32_t time) override { time_ = time; }
    std::string GetMimeType() const override { return "audio/opus"; }
    std::optional<webrtc::Timestamp> ReceiveTime() const override { return {}; }
    std::optional<webrtc::Timestamp> CaptureTime() const override { return {}; }
    std::optional<webrtc::TimeDelta> SenderCaptureTimeOffset() const override { return {}; }

private:
    uint32_t time_;
};

using namespace kannu_webrtc;
using std::chrono::milliseconds;

namespace {

int failures = 0;

void expect(bool holds, const char* what, int line) {
    if (holds) return;
    ++failures;
    std::printf("line %d: %s\n", line, what);
}
#define EXPECT(holds) expect(holds, #holds, __LINE__)

constexpr int rate = 48000;
constexpr size_t samples = rate / 100;

std::unique_ptr<webrtc::AudioFrame> steady(int16_t level, size_t channels = 1) {
    auto sound = std::make_unique<webrtc::AudioFrame>();
    const std::vector<int16_t> data(samples * channels, level);
    sound->UpdateFrame(0, data.data(), samples, rate, webrtc::AudioFrame::kNormalSpeech,
                       webrtc::AudioFrame::kVadActive, channels);
    return sound;
}

// Whether this 10 ms piece is let through, rises, falls or is silent.
struct Gated {
    std::shared_ptr<std::atomic<bool>> isTalking = std::make_shared<std::atomic<bool>>(false);
    std::shared_ptr<PauseClock::Pauses> pauses = std::make_shared<PauseClock::Pauses>(0);
    TalkGate gate{isTalking, pauses};
    std::unique_ptr<webrtc::AudioFrame> last;
    size_t channels = 1;

    Gated() {
        gate.SetSink([this](std::unique_ptr<webrtc::AudioFrame> sound) { last = std::move(sound); });
    }

    std::string pieces(int count) {
        std::string out;
        for (int i = 0; i < count; ++i) {
            last = nullptr;
            gate.Process(steady(1000, channels));
            if (!last) {
                out += '-';
                continue;
            }
            const int first = last->data()[0];
            const int end = last->data()[samples * channels - 1];
            EXPECT(last->data()[channels - 1] == first);
            out += first == 1000 && end == 1000 ? '#'
                   : first == 0 && end > 990    ? '/'
                   : first == 1000 && end < 10  ? '\\'
                   : last->muted()              ? '_'
                                                : '?';
        }
        return out;
    }
};

void theGateOpensAtOnceAndClosesAfterTheLastSyllable() {
    Gated gated;
    EXPECT(gated.pieces(5) == "-----");
    *gated.isTalking = true;
    EXPECT(gated.pieces(5) == "/####");
    *gated.isTalking = false;
    EXPECT(gated.pieces(30) == std::string(18, '#') + "\\_" + std::string(10, '-'));
    EXPECT(*gated.pauses == 1);
    // A key let go and held again in that time is one stretch.
    gated.channels = 2;
    *gated.isTalking = true;
    EXPECT(gated.pieces(2) == "/#");
    *gated.isTalking = false;
    EXPECT(gated.pieces(10) == "##########");
    *gated.isTalking = true;
    EXPECT(gated.pieces(3) == "###");
    *gated.isTalking = false;
    EXPECT(gated.pieces(19) == std::string(18, '#') + "\\");
    *gated.isTalking = true;
    EXPECT(gated.pieces(2) == "/#");
    EXPECT(*gated.pauses == 1);
    gated.gate.SetSink(nullptr);
    gated.gate.Process(steady(1000));
}

// The clock of the pause tests.
PauseClock::Clock::time_point now;
PauseClock::Clock::time_point tellNow() { return now; }

struct Packets : public webrtc::TransformedFrameCallback {
    void OnTransformedFrame(std::unique_ptr<webrtc::TransformableFrameInterface> packet) override {
        times.push_back(packet->GetTimestamp());
    }
    std::vector<uint32_t> times;
};

using Packet = webrtc::MockTransformableFrame;

void theTimeGoesOnOverAPause() {
    const auto pauses = std::make_shared<PauseClock::Pauses>(0);
    const auto clock = webrtc::make_ref_counted<PauseClock>(pauses, tellNow);
    const auto sent = webrtc::make_ref_counted<Packets>();
    clock->RegisterTransformedFrameCallback(sent);
    uint32_t time = 5000;
    const auto send = [&](int after) {
        now += milliseconds(after);
        clock->Transform(std::make_unique<Packet>(time));
        time += 960;
        return sent->times.back();
    };
    EXPECT(send(0) == 5000);
    EXPECT(send(20) == 5960);
    // Late on a busy computer, and early after it.
    EXPECT(send(400) == 6920);
    EXPECT(send(0) == 7880);
    ++*pauses;
    // On its way as the pause began.
    EXPECT(send(20) == 8840);
    EXPECT(send(1020) == 8840 + 1020 * 48);
    EXPECT(send(20) == 8840 + 1040 * 48);
    EXPECT(send(400) == 8840 + 1060 * 48);
    ++*pauses;
    EXPECT(send(520) == 8840 + 1580 * 48);
    clock->UnregisterTransformedFrameCallback();
    clock->Transform(std::make_unique<Packet>(time));
    EXPECT(sent->times.size() == 9);
}

// A link's sound as WebRTC hands it to the mixer: at the volume its source was set to.
struct Tone : public webrtc::AudioMixer::Source {
    double amplitude = 0;
    double pitch = 440;
    double volume = 1;
    int64_t at = 0;

    AudioFrameInfo GetAudioFrameWithInfo(int rate, webrtc::AudioFrame* sound) override {
        std::vector<int16_t> data(size_t(rate / 100));
        for (auto& sample : data) {
            const double sent = std::round(amplitude * std::sin(2 * M_PI * pitch * double(at++) / rate));
            sample = int16_t(std::clamp(sent * volume, -32768.0, 32767.0));
        }
        sound->UpdateFrame(0, data.data(), data.size(), rate, webrtc::AudioFrame::kNormalSpeech,
                           webrtc::AudioFrame::kVadActive, 1);
        return AudioFrameInfo::kNormal;
    }
    int Ssrc() const override { return int(pitch); }
    int PreferredSampleRate() const override { return rate; }
};

struct Heard {
    // Of the tone, 1 for the loudest there is.
    double amplitude = 0;
    // What is not the tone, in percent of it.
    double distortion = 0;
};

// Plays a second of the mix and takes the tone out of its later half.
Heard hear(webrtc::AudioMixer& mixer, double pitch, size_t channels = 1) {
    std::vector<double> mix;
    webrtc::AudioFrame sound;
    for (int i = 0; i < 100; ++i) {
        mixer.Mix(channels, &sound);
        EXPECT(sound.sample_rate_hz() == rate && sound.num_channels() == channels);
        for (size_t k = 0; k < samples; ++k) {
            EXPECT(sound.data()[k * channels] == sound.data()[k * channels + channels - 1]);
            if (i >= 50) mix.push_back(sound.data()[k * channels] / 32768.0);
        }
    }
    double sine = 0, cosine = 0, all = 0;
    for (size_t i = 0; i < mix.size(); ++i) {
        sine += mix[i] * std::sin(2 * M_PI * pitch * double(i) / rate);
        cosine += mix[i] * std::cos(2 * M_PI * pitch * double(i) / rate);
        all += mix[i] * mix[i];
    }
    const double half = double(mix.size()) / 2;
    const double amplitude = std::hypot(sine, cosine) / half;
    const double tone = amplitude * amplitude * half;
    return {amplitude, tone > 0 ? 100 * std::sqrt(std::max(0.0, all - tone) / tone) : 0};
}

double decibels(double amplitude) { return 20 * std::log10(amplitude); }

void aVolumeAboveTheSentOneDoesNotCrackle() {
    for (const auto& [sent, percent] :
         std::vector<std::pair<double, int>>{{-20, 100}, {-3, 100}, {-20, 200}, {-9, 200},
                                             {-6, 200}, {-3, 200}, {0, 200}, {-3, 40}}) {
        Tone tone;
        tone.amplitude = 32767 * std::pow(10, sent / 20);
        tone.volume = percent / (100.0 * CallMixer::headroom);
        const auto mixer = webrtc::make_ref_counted<CallMixer>(std::make_shared<Chimes>());
        mixer->AddSource(&tone);
        const auto heard = hear(*mixer, tone.pitch, percent == 200 ? 2 : 1);
        mixer->RemoveSource(&tone);
        // As WebRTC alone does it.
        Tone cut = tone;
        cut.volume = percent / 100.0;
        const auto plain = webrtc::AudioMixerImpl::Create();
        plain->AddSource(&cut);
        const auto heardCut = hear(*plain, tone.pitch);
        plain->RemoveSource(&cut);
        std::printf("%3.0f dB at %d %%: %.1f dB with %.2f %% distortion, by WebRTC alone %.1f dB "
                    "with %.2f %%\n",
                    sent, percent, decibels(heard.amplitude), heard.distortion,
                    decibels(heardCut.amplitude), heardCut.distortion);
        const double wanted = sent + decibels(percent / 100.0);
        EXPECT(heard.distortion < 1);
        EXPECT(heard.amplitude < 1.001);
        if (wanted <= -3) EXPECT(std::abs(decibels(heard.amplitude) - wanted) < 0.1);
        if (wanted >= -3) EXPECT(decibels(heard.amplitude) > -3.5);
        if (wanted > 1) EXPECT(heardCut.distortion > 10);
    }
}

// The pitch of one note of a chime, from how often it crosses zero.
double pitchOf(const std::vector<float>& sound, size_t from, size_t to) {
    int crossings = 0;
    for (size_t i = from + 1; i < to; ++i) crossings += (sound[i - 1] < 0) != (sound[i] < 0);
    return crossings / 2.0 / (double(to - from) / rate);
}

std::vector<float> read(Chimes& chimes, Chimes::Clock::time_point& at) {
    std::vector<float> all;
    float piece[samples];
    while (chimes.read(piece, samples, rate, 1, at)) {
        all.insert(all.end(), piece, piece + samples);
        at += milliseconds(10);
    }
    return all;
}

void aChimeRisesWhenSomeoneCameAndFallsWhenSomeoneWent() {
    for (const auto chime : {KANNU_CALL_CHIME_CAME, KANNU_CALL_CHIME_WENT}) {
        Chimes chimes;
        auto at = Chimes::Clock::now();
        EXPECT(!chimes.isSounding(at) && read(chimes, at).empty());
        chimes.play(chime, at);
        EXPECT(chimes.isSounding(at));
        const auto sound = read(chimes, at);
        EXPECT(sound.size() == size_t(rate * Chimes::length.count() / 1000));
        EXPECT(!chimes.isSounding(at));
        const double first = pitchOf(sound, 0, 4800);
        const double second = pitchOf(sound, 6000, 13000);
        EXPECT(chime == KANNU_CALL_CHIME_CAME ? first < second - 100 : first > second + 100);
        float peak = 0, step = 0;
        for (size_t i = 0; i < sound.size(); ++i) {
            peak = std::max(peak, std::abs(sound[i]));
            step = std::max(step, std::abs(sound[i] - (i ? sound[i - 1] : 0)));
        }
        EXPECT(peak <= 1 && peak > 0.7);
        // The steepest a sine of the higher note is: no click.
        EXPECT(step < 0.11);
        EXPECT(std::abs(sound.back()) < 0.01);
    }
}

void chimesWaitForEachOtherButNotForASpeaker() {
    Chimes chimes;
    auto at = Chimes::Clock::now();
    chimes.play(KANNU_CALL_CHIME_CAME, at);
    chimes.play(KANNU_CALL_CHIME_CAME, at);
    float piece[samples];
    EXPECT(chimes.read(piece, samples, rate, 1, at));
    constexpr size_t one = size_t(rate * Chimes::length.count() / 1000);
    // One of the kind that sounds is one with it.
    chimes.play(KANNU_CALL_CHIME_CAME, at);
    EXPECT(read(chimes, at).size() + samples == one);

    chimes.play(KANNU_CALL_CHIME_CAME, at);
    chimes.play(KANNU_CALL_CHIME_WENT, at);
    const auto both = read(chimes, at);
    EXPECT(both.size() == 2 * one);
    EXPECT(pitchOf(both, one, one + 4800) > pitchOf(both, 0, 4800) + 100);

    chimes.play(KANNU_CALL_CHIME_CAME, at);
    EXPECT(chimes.isSounding(at + milliseconds(499)));
    at += Chimes::waits;
    EXPECT(!chimes.isSounding(at) && read(chimes, at).empty());
    // One whose speaker stopped asking for more holds nothing open.
    chimes.play(KANNU_CALL_CHIME_CAME, at);
    EXPECT(chimes.read(piece, samples, rate, 1, at));
    EXPECT(chimes.isSounding(at) && !chimes.isSounding(at + milliseconds(500)));
}

void aChimeIsInWhatTheSpeakerPlays() {
    const auto chimes = std::make_shared<Chimes>();
    const auto mixer = webrtc::make_ref_counted<CallMixer>(chimes);
    webrtc::AudioFrame sound;
    mixer->Mix(1, &sound);
    EXPECT(sound.muted());
    Tone quiet;
    mixer->AddSource(&quiet);
    for (const bool withLink : {true, false}) {
        if (!withLink) mixer->RemoveSource(&quiet);
        chimes->play(KANNU_CALL_CHIME_CAME);
        int peak = 0;
        for (int i = 0; i < 40; ++i) {
            mixer->Mix(1, &sound);
            for (size_t k = 0; k < sound.samples_per_channel(); ++k)
                peak = std::max(peak, std::abs(int(sound.data()[k])));
        }
        EXPECT(peak > 3500 && peak <= 4700);
        EXPECT(!chimes->isSounding());
    }
}

}  // namespace

int main() {
    theGateOpensAtOnceAndClosesAfterTheLastSyllable();
    theTimeGoesOnOverAPause();
    aVolumeAboveTheSentOneDoesNotCrackle();
    aChimeRisesWhenSomeoneCameAndFallsWhenSomeoneWent();
    chimesWaitForEachOtherButNotForASpeaker();
    aChimeIsInWhatTheSpeakerPlays();
    std::printf("%d failed\n", failures);
    return failures == 0 ? 0 : 1;
}
