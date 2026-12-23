#include "kannu/models/audio_devices_model.h"

#include <QFile>

#include <algorithm>

#include "background.h"

namespace kannu::models {

namespace {

AudioDevice kept(const QSettings& settings, const QString& key) {
    return {settings.value(key + "/id").toString().toStdString(),
            settings.value(key + "/name").toString().toStdString()};
}

void keep(QSettings& settings, const QString& key, const AudioDevice& device) {
    if (kept(settings, key) == device) return;
    settings.setValue(key + "/id", QString::fromStdString(device.id));
    settings.setValue(key + "/name", QString::fromStdString(device.name));
}

const QString microphoneKey = QStringLiteral("microphone");
const QString speakerKey = QStringLiteral("speaker");

}  // namespace

AudioDevicesModel::AudioDevicesModel(std::shared_ptr<AudioDeviceSource> source,
                                     const QString& settingsFile,
                                     std::chrono::milliseconds readInterval, QObject* parent)
    : ViewModel(parent),
      settings_(settingsFile, QSettings::IniFormat),
      devices_(std::make_shared<AudioDevices>(std::move(source), kept(settings_, microphoneKey),
                                              kept(settings_, speakerKey))),
      state_(devices_->state()) {
    nextReading_.setSingleShot(true);
    nextReading_.setInterval(readInterval);
    connect(&nextReading_, &QTimer::timeout, this, &AudioDevicesModel::read);
    QPointer<QObject> guard(this);
    changes_ = devices_->changes([this, guard](const AudioDevices::State&) {
        post(guard, [this] { install(devices_->state()); });
    });
}

AudioDevicesModel::~AudioDevicesModel() {
    changes_.reset();
}

void AudioDevicesModel::chooseMicrophone(const QString& id) {
    choose(AudioDevices::Kind::microphone, state_.microphone, id);
}

void AudioDevicesModel::chooseSpeaker(const QString& id) {
    choose(AudioDevices::Kind::speaker, state_.speaker, id);
}

void AudioDevicesModel::choose(AudioDevices::Kind kind, const AudioDevices::Side& side,
                               const QString& id) {
    const std::string wanted = id.toStdString();
    if (wanted == side.chosen.id) return;
    const auto found = std::find_if(side.present.begin(), side.present.end(),
                                    [&](const AudioDevice& device) { return device.id == wanted; });
    devices_->choose(kind, found == side.present.end() ? AudioDevice{} : *found);
}

void AudioDevicesModel::setShown(bool isShown) {
    if (isShown == isShown_) return;
    isShown_ = isShown;
    emit isShownChanged();
    follow();
}

void AudioDevicesModel::setInCall(bool isInCall) {
    if (isInCall == isInCall_) return;
    isInCall_ = isInCall;
    follow();
}

void AudioDevicesModel::forget() {
    devices_->choose(AudioDevices::Kind::microphone, {});
    devices_->choose(AudioDevices::Kind::speaker, {});
    settings_.clear();
    settings_.sync();
    QFile::remove(settings_.fileName());
}

void AudioDevicesModel::follow() {
    nextReading_.stop();
    if (isShown_ || isInCall_) read();
}

void AudioDevicesModel::read() {
    if (isReading_) return;
    isReading_ = true;
    const auto done = [this] {
        isReading_ = false;
        if (isShown_ || isInCall_) nextReading_.start();
    };
    // A sound system that does not answer leaves the lists as they were.
    inBackground(
        this, [devices = devices_] { devices->refresh(); }, done,
        [done](const Error&) { done(); });
}

void AudioDevicesModel::install(const AudioDevices::State& state) {
    if (state == state_) return;
    state_ = state;
    keep(settings_, microphoneKey, state_.microphone.chosen);
    keep(settings_, speakerKey, state_.speaker.chosen);
    emit changed();
}

QVariantList AudioDevicesModel::listed(const AudioDevices::Side& side) {
    const auto entry = [](const AudioDevice& device, bool isMissing) {
        return QVariantMap{{"id", QString::fromStdString(device.id)},
                           {"name", QString::fromStdString(device.name)},
                           {"isMissing", isMissing}};
    };
    QVariantList list{entry({}, false)};
    bool hasChosen = side.chosen.id.empty();
    for (const auto& device : side.present) {
        list.append(entry(device, false));
        hasChosen = hasChosen || device.id == side.chosen.id;
    }
    // Before the first reading nothing is present, and nothing is known to be missing.
    if (!hasChosen) list.append(entry(side.chosen, side.isMissing));
    return list;
}

QString AudioDevicesModel::nameIf(bool holds, const AudioDevices::Side& side) {
    return holds ? QString::fromStdString(side.chosen.name) : QString();
}

}  // namespace kannu::models
