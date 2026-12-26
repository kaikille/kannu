#pragma once

#include <array>
#include <chrono>
#include <filesystem>
#include <functional>
#include <memory>
#include <optional>
#include <string>

#include "kannu/call_choices.h"
#include "kannu/win/microphone_model.h"
#include "kannu/win/talk_keys.h"
#include "kannu/win/view_model.h"

namespace kannu::win {

// The volumes, mute and deafen, when the others hear this person, the keys and the sounds, for every
// call of the app, kept between its runs. The rules are kannu_core's CallChoices.
class CallChoicesModel final : public ViewModel {
public:
    using Use = TalkKeys::Use;

    // The choices are kept in file, or only for this run where that is empty, within keepDelay,
    // since a drag of a slider makes many. Without makeTestEngine the microphone can't be tested.
    CallChoicesModel(Dispatcher& dispatcher, std::shared_ptr<TalkKeySource> keys,
                     std::filesystem::path file,
                     std::chrono::milliseconds keepDelay = std::chrono::milliseconds(500),
                     MicrophoneTest::MakeEngine makeTestEngine = {});
    ~CallChoicesModel() override;

    // For the rooms, which follow the choices.
    const std::shared_ptr<CallChoices>& choices() const { return choices_; }

    // How loud an account is played, in percent, as it was set last. The rooms tell of a change
    // with the person it is for.
    int volume(const std::string& accountId) const { return choices_->state().volume(accountId); }
    void setVolume(const std::string& accountId, int percent);
    bool hasChimes() const { return state_.hasChimes; }
    void setChimes(bool areOn);
    // Whether the others hear this device only while the key is held. It is never on without a key:
    // turned on, it asks for the first one, and goes off again when none is picked.
    bool isPushToTalk() const { return state_.isPushToTalk; }
    void setPushToTalk(bool isOn);
    // How long the others go on hearing this device after the key is let go, and its two sounds.
    std::chrono::milliseconds releaseDelay() const { return state_.releaseDelay; }
    void setReleaseDelay(std::chrono::milliseconds delay);
    bool hasKeyDownSound() const { return state_.hasKeyDownSound; }
    void setKeyDownSound(bool isOn);
    bool hasKeyUpSound() const { return state_.hasKeyUpSound; }
    void setKeyUpSound(bool isOn);
    // Without push to talk: whether speech is found by itself, or else how loud a sound has to be
    // to go out, in decibels below the loudest there is.
    bool findsSpeech() const { return state_.findsSpeech; }
    void setFindsSpeech(bool finds);
    int quietest() const { return state_.quietest; }
    void setQuietest(int quietest);
    bool suppressesNoise() const { return state_.suppressesNoise; }
    void setSuppressesNoise(bool suppresses);
    // Null where the microphone can't be tested.
    const std::shared_ptr<MicrophoneModel>& microphone() const { return microphone_; }
    // Whether the keys that mute and deafen are listened to, once the person has picked them.
    bool hasMuteKeys() const { return hasMuteKeys_; }
    void setMuteKeys(bool areOn);
    const std::optional<TalkKey>& key(Use use = Use::talk) const { return keys_.key(use); }
    // Takes the next key that is pressed and released, while push to talk or the keys for mute and
    // deafen are on, and this device is in a room or the menu is open.
    void pickKey(Use use = Use::talk) { keys_.pick(use); }
    void stopPickingKey() { keys_.stopPicking(); }
    const std::optional<Use>& pickingKey() const { return keys_.picking(); }
    // Whether a press of the key mutes or deafens by itself as things stand, so that a shortcut
    // with the same key does not undo it.
    bool switchesBy(const TalkKey& key) const;

    // While what it gives is there, the menu with these choices is open.
    std::shared_ptr<void> show();
    // How loud the microphone is in the room this device is in, empty in none.
    void setRoom(std::function<MicrophoneLevel()> microphone);
    // Goes back to how it all was at first and deletes the file: the volumes name people.
    void forget();

private:
    struct Kept {
        CallChoices::State choices;
        bool hasMuteKeys = false;
        // In the order of Use.
        std::array<std::optional<TalkKey>, TalkKeys::uses.size()> keys;

        bool operator==(const Kept&) const = default;
    };

    static Kept read(const std::filesystem::path& file);
    // Changes the choices, and tells of what the menu shows of them.
    template <typename Change>
    void choose(const Change& change) {
        change(*choices_);
        install();
    }
    bool isShown() const { return !shown_.expired(); }
    void keepSoon();
    void keep();
    void install();
    void keyChanged();
    void turned(Use use);

    const std::filesystem::path file_;
    const std::chrono::milliseconds keepDelay_;
    Kept kept_;
    const std::shared_ptr<CallChoices> choices_;
    CallChoices::State state_;
    bool hasMuteKeys_;
    TalkKeys keys_;
    const std::shared_ptr<MicrophoneModel> microphone_;
    std::weak_ptr<void> shown_;
    bool isInCall_ = false;
    bool isKeptSoon_ = false;
    std::unique_ptr<Subscription> changes_;
};

}  // namespace kannu::win
