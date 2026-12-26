#pragma once

#include <algorithm>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <utility>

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

        int volume(const std::string& accountId) const {
            const auto found = volumes.find(accountId);
            return found == volumes.end() ? normalVolume : found->second;
        }

        bool isMicrophoneClosed() const { return isMuted || isDeafened; }
        // Whether push to talk lets sound through, whatever the mute.
        bool isKeyOpen() const { return !isPushToTalk || isKeyHeld; }
        Talking talking() const {
            if (isMicrophoneClosed() || !isKeyOpen()) return Talking::closed;
            return isPushToTalk ? Talking::held : Talking::open;
        }

        bool operator==(const State&) const = default;
    };

    // From what the app kept, a held key left out.
    CallChoices() : CallChoices(State{}) {}
    explicit CallChoices(State kept) : state_(kept) {
        state_.isKeyHeld = false;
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
        change([&] { mute(!state_.isMicrophoneClosed()); });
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
    // Goes back to how it all was at first, as at a sign-out.
    void forget() {
        change([&] { state_ = {}; });
    }

    // Every change, on the thread that made it.
    std::unique_ptr<Subscription> changes(std::function<void(const State&)> onChange) {
        return listeners_->add(std::move(onChange));
    }

private:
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
