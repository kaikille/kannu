#pragma once

#include <QSettings>
#include <QTimer>

#include <chrono>
#include <functional>
#include <memory>

#include "kannu/call_choices.h"
#include "kannu/models/microphone_model.h"
#include "kannu/models/talk_key.h"
#include "kannu/models/view_model.h"

namespace kannu::models {

// How loud each person is, mute and deafen, when the others hear this one, the desktop's keys for
// these and the sounds of a call, for every call of the app. All but the keys is kept in a settings
// file. The rules are kannu_core's CallChoices.
class CallChoicesModel final : public ViewModel {
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("The app makes it")
    Q_PROPERTY(bool isPushToTalk READ isPushToTalk NOTIFY changed)
    Q_PROPERTY(bool hasChimes READ hasChimes NOTIFY changed)
    // Without push to talk: whether speech is found by itself, or all is sent that is no more than
    // quietest decibels below the loudest there is.
    Q_PROPERTY(bool findsSpeech READ findsSpeech NOTIFY changed)
    Q_PROPERTY(int quietest READ quietest NOTIFY changed)
    // How many milliseconds of sound still go out after the key is let go.
    Q_PROPERTY(int releaseDelay READ releaseDelay NOTIFY changed)
    // Whether a sound says that the key went down, and that it came up.
    Q_PROPERTY(bool hasKeyDownSound READ hasKeyDownSound NOTIFY changed)
    Q_PROPERTY(bool hasKeyUpSound READ hasKeyUpSound NOTIFY changed)
    Q_PROPERTY(bool suppressesNoise READ suppressesNoise NOTIFY changed)
    // Null where the app gave no engine for its test.
    Q_PROPERTY(kannu::models::MicrophoneModel* microphone READ microphone CONSTANT)
    Q_PROPERTY(KannuEnums::TalkKey key READ key NOTIFY keyChanged)
    // What the desktop calls the key, such as F8. Empty unless it is ready.
    Q_PROPERTY(QString keyName READ keyName NOTIFY keyChanged)
    // Whether the desktop is asked for a key that mutes and one that deafens, in every window.
    Q_PROPERTY(bool hasMuteKeys READ hasMuteKeys NOTIFY changed)
    Q_PROPERTY(KannuEnums::TalkKey muteKey READ muteKey NOTIFY keyChanged)
    Q_PROPERTY(QString muteKeyName READ muteKeyName NOTIFY keyChanged)
    Q_PROPERTY(KannuEnums::TalkKey deafenKey READ deafenKey NOTIFY keyChanged)
    Q_PROPERTY(QString deafenKeyName READ deafenKeyName NOTIFY keyChanged)
    // Whether chooseKey opens something.
    Q_PROPERTY(bool canChooseKey READ canChooseKey NOTIFY keyChanged)

public:
    // The file is written keepDelay after the last change. makeTestEngine is for the test of the
    // microphone.
    CallChoicesModel(std::unique_ptr<TalkKey> key, const QString& settingsFile,
                     std::chrono::milliseconds keepDelay = std::chrono::milliseconds(500),
                     MicrophoneTest::MakeEngine makeTestEngine = {}, QObject* parent = nullptr);
    ~CallChoicesModel() override;

    // For the rooms, which follow them.
    const std::shared_ptr<CallChoices>& choices() const { return choices_; }

    bool isPushToTalk() const { return state_.isPushToTalk; }
    bool hasChimes() const { return state_.hasChimes; }
    bool findsSpeech() const { return state_.findsSpeech; }
    int quietest() const { return state_.quietest; }
    int releaseDelay() const { return int(state_.releaseDelay.count()); }
    bool hasKeyDownSound() const { return state_.hasKeyDownSound; }
    bool hasKeyUpSound() const { return state_.hasKeyUpSound; }
    bool suppressesNoise() const { return state_.suppressesNoise; }
    MicrophoneModel* microphone() const { return microphone_; }
    KannuEnums::TalkKey key() const { return access(TalkKey::Use::talk); }
    QString keyName() const { return key_->name(TalkKey::Use::talk); }
    bool hasMuteKeys() const { return hasMuteKeys_; }
    KannuEnums::TalkKey muteKey() const { return access(TalkKey::Use::mute); }
    QString muteKeyName() const { return key_->name(TalkKey::Use::mute); }
    KannuEnums::TalkKey deafenKey() const { return access(TalkKey::Use::deafen); }
    QString deafenKeyName() const { return key_->name(TalkKey::Use::deafen); }
    bool canChooseKey() const { return key_->canChoose(); }

    Q_INVOKABLE void setPushToTalk(bool isOn) { choices_->setPushToTalk(isOn); }
    Q_INVOKABLE void setChimes(bool areOn) { choices_->setChimes(areOn); }
    Q_INVOKABLE void setFindsSpeech(bool finds) { choices_->setFindsSpeech(finds); }
    Q_INVOKABLE void setQuietest(int quietest) { choices_->setQuietest(quietest); }
    Q_INVOKABLE void setReleaseDelay(int delay) {
        choices_->setReleaseDelay(std::chrono::milliseconds(delay));
    }
    Q_INVOKABLE void setKeyDownSound(bool isOn) { choices_->setKeyDownSound(isOn); }
    Q_INVOKABLE void setKeyUpSound(bool isOn) { choices_->setKeyUpSound(isOn); }
    Q_INVOKABLE void setSuppressesNoise(bool suppresses) {
        choices_->setSuppressesNoise(suppresses);
    }
    Q_INVOKABLE void setMuteKeys(bool areOn);
    // Of an account, in percent.
    Q_INVOKABLE void setVolume(const QString& accountId, int percent);
    // Opens the desktop's own settings for the keys.
    Q_INVOKABLE void chooseKey() { key_->choose(); }
    // microphone is of the room this device is in, and empty in none.
    void setRoom(std::function<MicrophoneLevel()> microphone);
    // Goes back to how it all was at first and deletes the settings file, which names the people
    // this person talks with.
    void forget();

signals:
    void changed();
    void keyChanged();

private:
    KannuEnums::TalkKey access(TalkKey::Use use) const {
        return KannuEnums::TalkKey(key_->access(use));
    }
    void install(const CallChoices::State& state);
    // The keys are listened for only while a call can use them.
    void follow();
    void keep();

    QSettings settings_;
    // What the file holds.
    CallChoices::State kept_;
    bool keptMuteKeys_;
    const std::shared_ptr<CallChoices> choices_;
    CallChoices::State state_;
    bool hasMuteKeys_;
    std::unique_ptr<Subscription> changes_;
    const std::unique_ptr<TalkKey> key_;
    MicrophoneModel* const microphone_;
    QTimer keeping_;
    bool isInCall_ = false;
};

}  // namespace kannu::models
