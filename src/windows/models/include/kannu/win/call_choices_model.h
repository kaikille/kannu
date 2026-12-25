#pragma once

#include <chrono>
#include <filesystem>
#include <memory>
#include <optional>
#include <string>

#include "kannu/call_choices.h"
#include "kannu/win/talk_keys.h"
#include "kannu/win/view_model.h"

namespace kannu::win {

// The volumes, push to talk with its key and the chimes, for every call of the app, kept between
// its runs. The rules are kannu_core's CallChoices.
class CallChoicesModel final : public ViewModel {
public:
    // The choices are kept in file, or only for this run where that is empty, within keepDelay,
    // since a drag of a slider makes many.
    CallChoicesModel(Dispatcher& dispatcher, std::shared_ptr<TalkKeySource> keys,
                     std::filesystem::path file,
                     std::chrono::milliseconds keepDelay = std::chrono::milliseconds(500));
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
    const std::optional<TalkKey>& key() const { return keys_.key(); }
    // Takes the next key that is pressed and released, while this device is in a room with push to
    // talk on.
    void pickKey() { keys_.pick(); }
    void stopPickingKey() { keys_.stopPicking(); }
    bool isPickingKey() const { return keys_.isPicking(); }

    void setInCall(bool isInCall);
    // Goes back to how it all was at first and deletes the file: the volumes name people.
    void forget();

private:
    struct Kept {
        CallChoices::State choices;
        std::optional<TalkKey> key;

        bool operator==(const Kept&) const = default;
    };

    static Kept read(const std::filesystem::path& file);
    void keepSoon();
    void keep();
    void install();
    void keyChanged();

    const std::filesystem::path file_;
    const std::chrono::milliseconds keepDelay_;
    Kept kept_;
    const std::shared_ptr<CallChoices> choices_;
    CallChoices::State state_;
    TalkKeys keys_;
    bool isInCall_ = false;
    bool isKeptSoon_ = false;
    std::unique_ptr<Subscription> changes_;
};

}  // namespace kannu::win
