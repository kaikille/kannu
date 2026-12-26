// What the engine does to a call's sound between WebRTC and the devices: the gate of push to talk
// and of what is speech, the time over a pause, the volume of each person, the chimes and what a
// test of the microphone plays back. A program without GoogleTest, whose build uses another C++
// library.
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
#include "say_back.h"
#include "speech_finder.h"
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
    std::shared_ptr<GateChoices> choices = std::make_shared<GateChoices>();
    std::shared_ptr<PauseClock::Pauses> pauses = std::make_shared<PauseClock::Pauses>(0);
    TalkGate gate{choices, pauses};
    std::unique_ptr<webrtc::AudioFrame> last;
    size_t channels = 1;

    Gated() {
        choices->isTalking = false;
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
    gated.choices->isTalking = true;
    EXPECT(gated.pieces(5) == "/####");
    gated.choices->isTalking = false;
    EXPECT(gated.pieces(30) == std::string(18, '#') + "\\_" + std::string(10, '-'));
    EXPECT(*gated.pauses == 1);
    // A key let go and held again in that time is one stretch.
    gated.channels = 2;
    gated.choices->isTalking = true;
    EXPECT(gated.pieces(2) == "/#");
    gated.choices->isTalking = false;
    EXPECT(gated.pieces(10) == "##########");
    gated.choices->isTalking = true;
    EXPECT(gated.pieces(3) == "###");
    gated.choices->isTalking = false;
    EXPECT(gated.pieces(19) == std::string(18, '#') + "\\");
    gated.choices->isTalking = true;
    EXPECT(gated.pieces(2) == "/#");
    EXPECT(*gated.pauses == 1);
    // The person's own delay, from none to one longer than a word.
    for (const auto& [delay, open] : std::vector<std::pair<int, int>>{{0, 0}, {10, 0}, {500, 48}}) {
        gated.choices->millisecondsAfterKey = delay;
        gated.choices->isTalking = true;
        EXPECT(gated.pieces(2).ends_with("#"));
        gated.choices->isTalking = false;
        EXPECT(gated.pieces(open + 4) == std::string(size_t(open), '#') + "\\_--");
    }
    gated.gate.SetSink(nullptr);
    gated.gate.Process(steady(1000));
}

// A steady tone, a sum of decibels below the loudest there is.
std::vector<int16_t> tone(int below, int pieces, double pitch = 440) {
    std::vector<int16_t> out(samples * size_t(pieces));
    // The loudness of a sine is 3 dB below its peak.
    const double peak = 32767 * std::pow(10, (3 - below) / 20.0);
    for (size_t i = 0; i < out.size(); ++i)
        out[i] = int16_t(std::lround(peak * std::sin(2 * M_PI * pitch * double(i) / rate)));
    return out;
}

// A voice made of the pulses of its cords through the three resonances of a vowel, four syllables
// a second whose vowel and pitch change.
std::vector<int16_t> voice(int pieces, int below = 25) {
    static constexpr double vowels[][3] = {
        {730, 1090, 2440}, {270, 2290, 3010}, {530, 1840, 2480}, {300, 870, 2240}};
    std::vector<double> made(samples * size_t(pieces));
    double phase = 0;
    double past[3][2] = {};
    for (size_t i = 0; i < made.size(); ++i) {
        const double at = double(i) / rate;
        const int syllable = int(at * 4);
        const double part = at * 4 - syllable;
        phase += (110 + 25 * std::sin(2 * M_PI * 1.3 * at) - 15 * part) / rate;
        double sound = phase >= 1 ? 1 : 0;
        if (phase >= 1) phase -= 1;
        for (int k = 0; k < 3; ++k) {
            const double width = std::exp(-M_PI * (80 + 40 * k) / rate);
            const double middle = 2 * width *
                                  std::cos(2 * M_PI * vowels[syllable % 4][k] / rate);
            const double out = sound + middle * past[k][0] - width * width * past[k][1];
            past[k][1] = past[k][0];
            past[k][0] = out;
            sound = out * (1 - width);
        }
        made[i] = sound * std::pow(std::sin(M_PI * std::min(1.0, part / 0.85)), 0.5);
    }
    double all = 0;
    for (const double sample : made) all += sample * sample;
    const double loudness = 32768 * std::pow(10, -below / 20.0) /
                            std::sqrt(all / double(made.size()));
    std::vector<int16_t> out;
    for (const double sample : made)
        out.push_back(int16_t(std::clamp(sample * loudness, -32768.0, 32767.0)));
    return out;
}

std::vector<int16_t> noise(int below, int pieces) {
    std::vector<int16_t> out(samples * size_t(pieces));
    uint32_t state = 1;
    const double peak = std::sqrt(3) * 32768 * std::pow(10, -below / 20.0);
    for (auto& sample : out) {
        state = state * 1664525 + 1013904223;
        sample = int16_t(peak * (state / 2147483648.0 - 1));
    }
    return out;
}

Sound pieceOf(const std::vector<int16_t>& sound, size_t index) {
    return {std::span(sound).subspan(index * samples, samples), 1, rate};
}

void speechIsFoundAndNoiseIsNot() {
    const auto found = [](const std::vector<int16_t>& sound, bool goesOn = false) {
        SpeechFinder finder;
        int pieces = 0;
        for (size_t i = 0; i < sound.size() / samples; ++i)
            pieces += finder.isSpeech(pieceOf(sound, i), goesOn);
        return pieces;
    };
    for (const int below : {20, 35, 50}) {
        const int pieces = found(voice(200, below));
        std::printf("a voice at -%d dB: speech in %d of 200 pieces\n", below, pieces);
        EXPECT(pieces > 100);
        // What goes on needs less certainty than what begins.
        EXPECT(found(voice(200, below), true) > pieces);
    }
    EXPECT(found(std::vector<int16_t>(samples * 200)) == 0);
    EXPECT(found(noise(30, 200)) < 10);
    SpeechFinder finder;
    EXPECT(finder.loudness(pieceOf(tone(40, 1, 400), 0)) == 40);
    EXPECT(finder.loudness(pieceOf(std::vector<int16_t>(samples), 0)) == 127);
}

// What the gate makes of each 10 ms: # as they were 60 ms before, / and \\ rising and falling, 0
// silence of an open gate and _ of a closed one, - none.
struct Voiced {
    std::shared_ptr<GateChoices> choices = std::make_shared<GateChoices>();
    std::shared_ptr<PauseClock::Pauses> pauses = std::make_shared<PauseClock::Pauses>(0);
    TalkGate gate{choices, pauses};
    std::unique_ptr<webrtc::AudioFrame> last;
    std::vector<int16_t> given;

    Voiced() {
        gate.SetSink([this](std::unique_ptr<webrtc::AudioFrame> sound) { last = std::move(sound); });
    }

    std::string pieces(const std::vector<int16_t>& sound, size_t late = 6) {
        std::string out;
        for (size_t i = 0; i < sound.size() / samples; ++i) {
            const auto piece = pieceOf(sound, i).samples;
            given.insert(given.end(), piece.begin(), piece.end());
            auto frame = std::make_unique<webrtc::AudioFrame>();
            frame->UpdateFrame(0, piece.data(), samples, rate, webrtc::AudioFrame::kNormalSpeech,
                               webrtc::AudioFrame::kVadActive, 1);
            last = nullptr;
            gate.Process(std::move(frame));
            out += !last                              ? '-'
                   : last->muted() && !choices->isOpen ? '_'
                                                       : made((late + 1) * samples);
            if (last && out.back() != '0')
                EXPECT(choices->isOpen == (out.back() == '#' || out.back() == '/'));
        }
        return out;
    }

    // Of the piece this far before the end of what was given.
    char made(size_t before) const {
        if (last->muted() || std::all_of(last->data(), last->data() + samples, [](int16_t s) { return s == 0; }))
            return '0';
        if (given.size() < before) return '?';
        const size_t from = given.size() - before;
        const auto same = [&](size_t at) { return std::abs(last->data()[at] - given[from + at]) < 2; };
        bool all = true;
        for (size_t i = 0; i < samples; ++i) all &= same(i);
        if (all) return '#';
        double first = 0, second = 0, firstGiven = 0, secondGiven = 0;
        for (size_t i = 0; i < samples; ++i) {
            (i < samples / 2 ? first : second) += std::abs(last->data()[i]);
            (i < samples / 2 ? firstGiven : secondGiven) += std::abs(given[from + i]);
        }
        return first < firstGiven / 2 ? '/' : second < secondGiven / 2 ? '\\' : '?';
    }
};

void onlyWhatIsLoudEnoughGoesOut() {
    Voiced voiced;
    voiced.choices->sending = KANNU_CALL_SEND_LOUD;
    voiced.choices->quietest = 40;
    // The packets go on, with silence in them, so nobody counts a pause.
    EXPECT(voiced.pieces(tone(50, 20)) == std::string(20, '_'));
    // From 60 ms before the first loud piece.
    EXPECT(voiced.pieces(tone(30, 10)) == "/#########");
    // To 0.6 s after the last.
    EXPECT(voiced.pieces(tone(50, 80)) == std::string(65, '#') + "\\" + std::string(14, '_'));
    EXPECT(*voiced.pauses == 0);
    // As loud as the slider says is loud enough.
    voiced.choices->quietest = 50;
    EXPECT(voiced.pieces(tone(50, 3)) == "/##");
    voiced.choices->quietest = 49;
    voiced.pieces(tone(50, 80));
    EXPECT(voiced.pieces(tone(50, 3)) == "___");
}

void allGoesOutAtOnceWhereNothingIsLookedFor() {
    Voiced voiced;
    EXPECT(voiced.pieces(tone(60, 5), 0) == "/####");
}

void onlySpeechGoesOut() {
    Voiced voiced;
    voiced.choices->sending = KANNU_CALL_SEND_SPEECH;
    EXPECT(voiced.pieces(noise(35, 100)) == std::string(100, '_'));
    const auto spoken = voiced.pieces(voice(300));
    const auto first = spoken.find('/');
    std::printf("speech goes out from %zu ms on\n", first * 10);
    EXPECT(first < 40);
    // One stretch, over the gaps between syllables.
    EXPECT(spoken.find_first_not_of("#0", first + 1) == std::string::npos);
    const auto after = voiced.pieces(std::vector<int16_t>(samples * 100));
    EXPECT(after.ends_with(std::string(20, '_')));
}

void nothingFromBeforeAMuteGoesOutAfterIt() {
    Voiced voiced;
    voiced.choices->sending = KANNU_CALL_SEND_LOUD;
    voiced.choices->quietest = 40;
    EXPECT(voiced.pieces(tone(30, 10)).ends_with("###"));
    ++voiced.choices->mutes;
    // A muted track hands on silence.
    EXPECT(voiced.pieces(std::vector<int16_t>(samples * 3)) == "0__");
    // Its start is what was recorded since: silence for 60 ms, then the tone.
    EXPECT(voiced.pieces(tone(30, 12)) == "000000######");
    voiced.choices->sending = KANNU_CALL_SEND_ALL;
    EXPECT(voiced.pieces(tone(30, 3), 0) == "###");
}

void theKeyAndTheVoiceBothClose() {
    Voiced voiced;
    voiced.choices->sending = KANNU_CALL_SEND_LOUD;
    voiced.choices->quietest = 40;
    voiced.choices->isTalking = false;
    // Without the key there is no packet, however loud.
    EXPECT(voiced.pieces(tone(30, 10)) == "----------");
    voiced.choices->isTalking = true;
    EXPECT(voiced.pieces(tone(30, 5)) == "/####");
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
        const auto mixer = webrtc::make_ref_counted<CallMixer>(std::make_shared<Chimes>(),
                                                                    std::make_shared<SayBack>());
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
        EXPECT(sound.size() == size_t(rate * Chimes::lengthOf(KANNU_CALL_CHIME_CAME).count() / 1000));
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
    constexpr size_t one = size_t(rate * Chimes::lengthOf(KANNU_CALL_CHIME_CAME).count() / 1000);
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

void theKeyHasASoundOfItsOwnEachWay() {
    float peaks[2] = {};
    double pitches[2] = {};
    for (const bool isDown : {true, false}) {
        Chimes chimes;
        auto at = Chimes::Clock::now();
        chimes.play(isDown ? KANNU_CALL_CHIME_KEY_DOWN : KANNU_CALL_CHIME_KEY_UP, at);
        const auto sound = read(chimes, at);
        EXPECT(sound.size() == rate * 80 / 1000);
        pitches[isDown] = pitchOf(sound, 0, sound.size());
        for (const float sample : sound) peaks[isDown] = std::max(peaks[isDown], std::abs(sample));
        EXPECT(std::abs(sound.back()) < 0.01);
    }
    EXPECT(pitches[true] > pitches[false] + 100);
    // Quieter than the sounds of people who come and go.
    EXPECT(peaks[true] < 0.5 && peaks[false] < 0.5 && peaks[true] > 0.3 && peaks[false] > 0.3);
}

// Hands a sound to a SayBack as it would arrive, and takes what a speaker plays meanwhile.
struct Tested {
    SayBack back;
    std::vector<int16_t> given;
    std::vector<int16_t> played;
    // The state after each 10 ms: w, k or p.
    std::string states;

    void hear(const std::vector<int16_t>& sound, bool hasSpeaker = true) {
        for (size_t i = 0; i < sound.size() / samples; ++i) {
            back.hear(pieceOf(sound, i));
            float piece[samples];
            if (hasSpeaker && back.read(piece, samples, rate))
                for (const float sample : piece) played.push_back(int16_t(sample));
            states += back.state() == KANNU_CALL_SAY_BACK_WAITING   ? 'w'
                      : back.state() == KANNU_CALL_SAY_BACK_KEEPING ? 'k'
                                                                    : 'p';
        }
        given.insert(given.end(), sound.begin(), sound.end());
    }
    // Where in what was given the played sound begins, in pieces.
    int playedFrom() const {
        const auto found = std::search(given.begin(), given.end(), played.begin(), played.end());
        return found == given.end() || played.empty() ? -1 : int(found - given.begin()) / int(samples);
    }
};

void whatIsSaidIsPlayedOnceThePersonPaused() {
    Tested tested;
    tested.hear(noise(70, 100));
    EXPECT(tested.states == std::string(100, 'w') && tested.played.empty());
    tested.hear(voice(200));
    const auto begins = tested.states.find('k');
    std::printf("a said word is kept from %d ms after it began\n", (int(begins) - 100) * 10);
    EXPECT(begins < 120 && tested.states.ends_with('k') && tested.played.empty());
    tested.hear(noise(70, 600));
    // A second after the last word it plays, from half a second before the first one.
    const auto plays = tested.states.find('p');
    EXPECT(plays >= 380 && plays <= 400);
    EXPECT(tested.playedFrom() == int(begins) - 50);
    EXPECT(tested.states.find('w', plays) - plays + 1 == tested.played.size() / samples);
    // What was kept but for most of the pause.
    EXPECT(tested.played.size() / samples == plays - begins + 1 + 50 - 70);
    // Then it waits again.
    EXPECT(tested.states.ends_with("www"));
    tested.hear(voice(200));
    EXPECT(tested.states.ends_with('k'));
}

void whatThePlayedSoundLeavesInTheRoomIsNotKept() {
    Tested tested;
    tested.hear(tone(30, 100));
    tested.hear(std::vector<int16_t>(samples * 120));
    EXPECT(tested.states.ends_with('p'));
    const auto rest = tested.states.size();
    tested.hear(tone(30, 1000));
    const auto waits = tested.states.find('w', rest);
    // Deaf while it plays, and for half a second after.
    EXPECT(waits != std::string::npos && tested.states.find('k', waits) == waits + 51);
}

void aLongSpeechIsPlayedAfterTenSeconds() {
    Tested tested;
    tested.hear(voice(1100));
    EXPECT(tested.states.find('p') >= 940 && tested.states.find('p') <= 1005);
    EXPECT(tested.back.state() == KANNU_CALL_SAY_BACK_PLAYING);
}

void withoutASpeakerItWaitsAgain() {
    Tested tested;
    tested.hear(tone(30, 50), false);
    tested.hear(std::vector<int16_t>(samples * 120), false);
    EXPECT(tested.states.ends_with('p'));
    tested.hear(std::vector<int16_t>(samples * 201), false);
    EXPECT(tested.states.ends_with('w'));
    tested.hear(tone(30, 50));
    EXPECT(tested.states.ends_with('k'));
    tested.back.end();
    EXPECT(tested.back.state() == KANNU_CALL_SAY_BACK_WAITING);
    tested.hear(std::vector<int16_t>(samples * 300));
    EXPECT(tested.states.ends_with(std::string(300, 'w')) && tested.played.empty());
}

void whatWasSaidIsInWhatTheSpeakerPlaysAsLoudAsItCame() {
    const auto back = std::make_shared<SayBack>();
    const auto mixer = webrtc::make_ref_counted<CallMixer>(std::make_shared<Chimes>(), back);
    const auto said = tone(20, 100);
    for (size_t i = 0; i < 100; ++i) back->hear(pieceOf(said, i));
    const std::vector<int16_t> pause(samples);
    webrtc::AudioFrame sound;
    int peak = 0;
    for (int i = 0; i < 120; ++i) back->hear(pieceOf(pause, 0));
    EXPECT(back->state() == KANNU_CALL_SAY_BACK_PLAYING);
    for (int i = 0; i < 50; ++i) {
        mixer->Mix(2, &sound);
        for (size_t k = 0; k < 2 * sound.samples_per_channel(); ++k)
            peak = std::max(peak, std::abs(int(sound.data()[k])));
    }
    const int came = *std::max_element(said.begin(), said.end());
    std::printf("said at %d, played at %d\n", came, peak);
    EXPECT(std::abs(peak - came) < came / 50);
}

void aChimeIsInWhatTheSpeakerPlays() {
    const auto chimes = std::make_shared<Chimes>();
    const auto mixer = webrtc::make_ref_counted<CallMixer>(chimes, std::make_shared<SayBack>());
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
    speechIsFoundAndNoiseIsNot();
    allGoesOutAtOnceWhereNothingIsLookedFor();
    onlyWhatIsLoudEnoughGoesOut();
    onlySpeechGoesOut();
    nothingFromBeforeAMuteGoesOutAfterIt();
    theKeyAndTheVoiceBothClose();
    theTimeGoesOnOverAPause();
    aVolumeAboveTheSentOneDoesNotCrackle();
    aChimeRisesWhenSomeoneCameAndFallsWhenSomeoneWent();
    chimesWaitForEachOtherButNotForASpeaker();
    theKeyHasASoundOfItsOwnEachWay();
    aChimeIsInWhatTheSpeakerPlays();
    whatIsSaidIsPlayedOnceThePersonPaused();
    whatThePlayedSoundLeavesInTheRoomIsNotKept();
    aLongSpeechIsPlayedAfterTenSeconds();
    withoutASpeakerItWaitsAgain();
    whatWasSaidIsInWhatTheSpeakerPlaysAsLoudAsItCame();
    std::printf("%d failed\n", failures);
    return failures == 0 ? 0 : 1;
}
