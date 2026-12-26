#pragma once

#include <algorithm>
#include <chrono>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <utility>

#include "kannu/call_engine.h"
#include "kannu/chat_service.h"
#include "kannu/listeners.h"

namespace kannu {

// Whether the others hear this device, as a view shows it.
enum class Talking {
    // Whatever the microphone records.
    open,
    // As long as the push-to-talk key is held.
    held,
    // Muted, deafened, or the push-to-talk key is up.
    closed,
};

// What the person chose for the sound of their calls on this device, and whether they hold the
// push-to-talk key, for every call of the app and between calls. The app keeps the choices and
// tells of the key. No call waits for an engine.
class CallChoices {
public:
    static constexpr int normalVolume = 100;
    static constexpr int maxVolume = 200;
    // Of State::quietest: the least a person can pick, and the most, with which all sound goes out.
    static constexpr int loudest = 20;
    static constexpr int everything = 100;
    static constexpr int firstQuietest = 50;
    static constexpr std::chrono::milliseconds maxReleaseDelay{2000};

    struct State {
        // How loud each account is played, in percent, without those at normalVolume.
        std::map<std::string, int> volumes;
        // Whether the others hear this device only while the key is held.
        bool isPushToTalk = false;
        // Whether a short sound says that someone came or went.
        bool hasChimes = true;
        // Whether the key is held. Always false without push to talk, and never kept.
        bool isKeyHeld = false;
        // Whether the person closed their microphone.
        bool isMuted = false;
        // Whether they hear nobody and nobody hears them, whatever isMuted says.
        bool isDeafened = false;
        // Without push to talk: whether the device finds speech by itself, or sends what is at
        // least as loud as quietest, in decibels below the loudest there is.
        bool findsSpeech = true;
        int quietest = firstQuietest;
        // How long the others go on hearing this device after the key is let go.
        std::chrono::milliseconds releaseDelay{200};
        // Whether a short sound says that the key went down, and that it came up.
        bool hasKeyDownSound = true;
        bool hasKeyUpSound = true;
        bool suppressesNoise = true;
        // Whether the person tests their microphone: until they are done nobody in a call hears
        // them, and they hear nobody. Never kept, and told to nobody.
        bool isTesting = false;

        int volume(const std::string& accountId) const {
            const auto found = volumes.find(accountId);
            return found == volumes.end() ? normalVolume : found->second;
        }

        // Whether the microphone of a call is closed, and whether the call plays nobody.
        bool isMicrophoneClosed() const { return isMuted || isDeafened || isTesting; }
        bool isSilenced() const { return isDeafened || isTesting; }
        // Whether push to talk lets sound through, whatever the mute.
        bool isKeyOpen() const { return !isPushToTalk || isKeyHeld; }
        // What goes out while it does.
        CallSending sending() const {
            if (isPushToTalk || (!findsSpeech && quietest >= everything)) return {};
            if (findsSpeech) return {CallSending::Kind::speech, 0};
            return {CallSending::Kind::loud, quietest};
        }
        // The sound of the key, had the choices been like before until now.
        std::optional<CallChime> keySound(const State& before) const {
            if (!isPushToTalk || isMicrophoneClosed() || isKeyHeld == before.isKeyHeld) return {};
            if (isKeyHeld) return hasKeyDownSound ? std::optional(CallChime::keyDown) : std::nullopt;
            return hasKeyUpSound ? std::optional(CallChime::keyUp) : std::nullopt;
        }
        Talking talking() const {
            if (isMicrophoneClosed() || !isKeyOpen()) return Talking::closed;
            return isPushToTalk ? Talking::held : Talking::open;
        }

        bool operator==(const State&) const = default;
    };

    // From what the app kept, a held key and a test left out.
    CallChoices() : CallChoices(State{}) {}
    explicit CallChoices(State kept) : state_(kept) {
        state_.isKeyHeld = state_.isTesting = false;
        state_.quietest = within(kept.quietest);
        state_.releaseDelay = within(kept.releaseDelay);
        state_.volumes.clear();
        for (const auto& [accountId, percent] : kept.volumes) put(accountId, percent);
    }

    State state() {
        std::lock_guard lock(mutex_);
        return state_;
    }

    // Percent beyond 0 and maxVolume counts as the nearer of them.
    void setVolume(const std::string& accountId, int percent) {
        change([&] { put(accountId, percent); });
    }
    void setPushToTalk(bool isOn) {
        change([&] {
            state_.isPushToTalk = isOn;
            state_.isKeyHeld = false;
        });
    }
    void setChimes(bool areOn) {
        change([&] { state_.hasChimes = areOn; });
    }
    // Unmuting ends a deafening too: who wants to be heard wants to hear the answer.
    void setMuted(bool isMuted) {
        change([&] { mute(isMuted); });
    }
    void setDeafened(bool isDeafened) {
        change([&] { state_.isDeafened = isDeafened; });
    }
    // What the keys do, by how it stands at that moment.
    void switchMute() {
        change([&] { mute(!(state_.isMuted || state_.isDeafened)); });
    }
    void switchDeafen() {
        change([&] { state_.isDeafened = !state_.isDeafened; });
    }
    // The key went down, which counts for nothing without push to talk, and up again. Losing sight
    // of the key counts as up.
    void press() {
        change([&] { state_.isKeyHeld = state_.isPushToTalk; });
    }
    void release() {
        change([&] { state_.isKeyHeld = false; });
    }
    void setFindsSpeech(bool finds) {
        change([&] { state_.findsSpeech = finds; });
    }
    // Beyond loudest and everything it counts as the nearer of them.
    void setQuietest(int quietest) {
        change([&] { state_.quietest = within(quietest); });
    }
    // Less than nothing counts as nothing, and more than maxReleaseDelay as that.
    void setReleaseDelay(std::chrono::milliseconds delay) {
        change([&] { state_.releaseDelay = within(delay); });
    }
    void setKeyDownSound(bool isOn) {
        change([&] { state_.hasKeyDownSound = isOn; });
    }
    void setKeyUpSound(bool isOn) {
        change([&] { state_.hasKeyUpSound = isOn; });
    }
    void setSuppressesNoise(bool suppresses) {
        change([&] { state_.suppressesNoise = suppresses; });
    }
    // For the test of the microphone, as it begins and ends.
    void setTesting(bool isTesting) {
        change([&] { state_.isTesting = isTesting; });
    }
    // Goes back to how it all was at first, as at a sign-out. A test goes on until it ends.
    void forget() {
        change([&] {
            const bool isTesting = state_.isTesting;
            state_ = {};
            state_.isTesting = isTesting;
        });
    }

    // Every change, on the thread that made it.
    std::unique_ptr<Subscription> changes(std::function<void(const State&)> onChange) {
        return listeners_->add(std::move(onChange));
    }

private:
    static int within(int quietest) { return std::clamp(quietest, loudest, everything); }
    static std::chrono::milliseconds within(std::chrono::milliseconds delay) {
        return std::clamp(delay, std::chrono::milliseconds(0), maxReleaseDelay);
    }

    void mute(bool isMuted) {
        state_.isMuted = isMuted;
        if (!isMuted) state_.isDeafened = false;
    }

    void put(const std::string& accountId, int percent) {
        percent = std::clamp(percent, 0, maxVolume);
        if (percent == normalVolume)
            state_.volumes.erase(accountId);
        else
            state_.volumes[accountId] = percent;
    }

    template <typename Change>
    void change(const Change& make) {
        State now;
        {
            std::lock_guard lock(mutex_);
            const State before = state_;
            make();
            if (state_ == before) return;
            now = state_;
        }
        listeners_->deliver(now);
    }

    const std::shared_ptr<Listeners<State>> listeners_ = std::make_shared<Listeners<State>>();
    std::mutex mutex_;
    State state_;
};

}  // namespace kannu
