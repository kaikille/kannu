#pragma once

#include <QSettings>
#include <QTimer>
#include <QVariantList>

#include <chrono>
#include <memory>

#include "kannu/audio_devices.h"
#include "kannu/models/view_model.h"

namespace kannu::models {

// The microphones and the speakers to pick from and the picks, for every call of the app. The
// picks are kept in a settings file. The rules are kannu_core's AudioDevices.
class AudioDevicesModel final : public ViewModel {
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("The app makes it")
    // One {id, name, isMissing} each, led by the system's default with an empty id. A pick that
    // is gone stays in the list.
    Q_PROPERTY(QVariantList microphones READ microphones NOTIFY changed)
    Q_PROPERTY(QVariantList speakers READ speakers NOTIFY changed)
    // The ids of the picks, empty for the system's default.
    Q_PROPERTY(QString microphone READ microphone NOTIFY changed)
    Q_PROPERTY(QString speaker READ speaker NOTIFY changed)
    // The name of a pick that is gone, for which the system's default stands in. Empty otherwise.
    Q_PROPERTY(QString missingMicrophone READ missingMicrophone NOTIFY changed)
    Q_PROPERTY(QString missingSpeaker READ missingSpeaker NOTIFY changed)
    // Whether there is none at all, so that a call goes without one.
    Q_PROPERTY(bool hasNoMicrophone READ hasNoMicrophone NOTIFY changed)
    Q_PROPERTY(bool hasNoSpeaker READ hasNoSpeaker NOTIFY changed)
    // The same as missing for a pick that is there and did not open in the call that goes on.
    Q_PROPERTY(QString refusedMicrophone READ refusedMicrophone NOTIFY changed)
    Q_PROPERTY(QString refusedSpeaker READ refusedSpeaker NOTIFY changed)
    // Set while the lists are on the screen.
    Q_PROPERTY(bool isShown READ isShown WRITE setShown NOTIFY isShownChanged)

public:
    // The devices are read every readInterval while the lists are shown or a call goes on, and
    // never otherwise.
    AudioDevicesModel(std::shared_ptr<AudioDeviceSource> source, const QString& settingsFile,
                      std::chrono::milliseconds readInterval = std::chrono::seconds(2),
                      QObject* parent = nullptr);
    ~AudioDevicesModel() override;

    // For the engines, which follow the picks.
    const std::shared_ptr<AudioDevices>& devices() const { return devices_; }

    QVariantList microphones() const { return listed(state_.microphone); }
    QVariantList speakers() const { return listed(state_.speaker); }
    QString microphone() const { return QString::fromStdString(state_.microphone.chosen.id); }
    QString speaker() const { return QString::fromStdString(state_.speaker.chosen.id); }
    QString missingMicrophone() const {
        return nameIf(state_.microphone.isMissing, state_.microphone);
    }
    QString missingSpeaker() const { return nameIf(state_.speaker.isMissing, state_.speaker); }
    bool hasNoMicrophone() const { return state_.microphone.hasNone; }
    bool hasNoSpeaker() const { return state_.speaker.hasNone; }
    QString refusedMicrophone() const {
        return nameIf(state_.microphone.isRefused, state_.microphone);
    }
    QString refusedSpeaker() const { return nameIf(state_.speaker.isRefused, state_.speaker); }
    bool isShown() const { return isShown_; }

    Q_INVOKABLE void chooseMicrophone(const QString& id);
    Q_INVOKABLE void chooseSpeaker(const QString& id);
    void setShown(bool isShown);
    void setInCall(bool isInCall);
    // Goes back to the system's devices and deletes the settings file: a headset is often named
    // after its owner.
    void forget();

signals:
    void changed();
    void isShownChanged();

private:
    static QVariantList listed(const AudioDevices::Side& side);
    static QString nameIf(bool holds, const AudioDevices::Side& side);
    void choose(AudioDevices::Kind kind, const AudioDevices::Side& side, const QString& id);
    void install(const AudioDevices::State& state);
    void follow();
    void read();

    QSettings settings_;
    std::shared_ptr<AudioDevices> devices_;
    AudioDevices::State state_;
    std::unique_ptr<Subscription> changes_;
    QTimer nextReading_;
    bool isReading_ = false;
    bool isShown_ = false;
    bool isInCall_ = false;
};

}  // namespace kannu::models
