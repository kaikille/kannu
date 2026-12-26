#include "kannu/models/call_choices_model.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>

#include <tuple>
#include <utility>

#include "background.h"

namespace kannu::models {

static_assert(int(KannuEnums::Talking::Closed) == int(Talking::closed));
static_assert(int(KannuEnums::TalkKey::Unavailable) == int(TalkKey::Access::unavailable));

namespace {

const QString pushToTalkKey = QStringLiteral("push-to-talk");
const QString chimesKey = QStringLiteral("sounds");
const QString findsSpeechKey = QStringLiteral("finds-speech");
const QString quietestKey = QStringLiteral("quietest");
const QString releaseDelayKey = QStringLiteral("release-delay");
const QString keyDownSoundKey = QStringLiteral("key-down-sound");
const QString keyUpSoundKey = QStringLiteral("key-up-sound");
const QString suppressesNoiseKey = QStringLiteral("noise-suppression");
const QString mutedKey = QStringLiteral("muted");
const QString deafenedKey = QStringLiteral("deafened");
const QString muteKeysKey = QStringLiteral("mute-keys");
const QString volumesGroup = QStringLiteral("volumes");

CallChoices::State read(QSettings& settings) {
    CallChoices::State state;
    state.isPushToTalk = settings.value(pushToTalkKey, state.isPushToTalk).toBool();
    state.hasChimes = settings.value(chimesKey, state.hasChimes).toBool();
    state.findsSpeech = settings.value(findsSpeechKey, state.findsSpeech).toBool();
    state.quietest = settings.value(quietestKey, state.quietest).toInt();
    state.releaseDelay = std::chrono::milliseconds(
        settings.value(releaseDelayKey, qlonglong(state.releaseDelay.count())).toLongLong());
    state.hasKeyDownSound = settings.value(keyDownSoundKey, state.hasKeyDownSound).toBool();
    state.hasKeyUpSound = settings.value(keyUpSoundKey, state.hasKeyUpSound).toBool();
    state.suppressesNoise = settings.value(suppressesNoiseKey, state.suppressesNoise).toBool();
    state.isMuted = settings.value(mutedKey, state.isMuted).toBool();
    state.isDeafened = settings.value(deafenedKey, state.isDeafened).toBool();
    settings.beginGroup(volumesGroup);
    for (const QString& accountId : settings.childKeys())
        state.volumes[accountId.toStdString()] =
            settings.value(accountId, CallChoices::normalVolume).toInt();
    settings.endGroup();
    return state;
}

// What the menu shows, all of which changed tells of.
auto inTheMenu(const CallChoices::State& state) {
    return std::tuple(state.isPushToTalk, state.hasChimes, state.findsSpeech, state.quietest,
                      state.releaseDelay, state.hasKeyDownSound, state.hasKeyUpSound,
                      state.suppressesNoise);
}

}  // namespace

CallChoicesModel::CallChoicesModel(std::unique_ptr<TalkKey> key, const QString& settingsFile,
                                   std::chrono::milliseconds keepDelay,
                                   MicrophoneTest::MakeEngine makeTestEngine, QObject* parent)
    : ViewModel(parent),
      settings_(settingsFile, QSettings::IniFormat),
      kept_(read(settings_)),
      keptMuteKeys_(settings_.value(muteKeysKey, false).toBool()),
      choices_(std::make_shared<CallChoices>(kept_)),
      state_(choices_->state()),
      hasMuteKeys_(keptMuteKeys_),
      key_(std::move(key)),
      microphone_(makeTestEngine ? new MicrophoneModel(std::move(makeTestEngine), choices_, {}, this)
                                 : nullptr) {
    keeping_.setSingleShot(true);
    keeping_.setInterval(keepDelay);
    connect(&keeping_, &QTimer::timeout, this, &CallChoicesModel::keep);
    connect(key_.get(), &TalkKey::changed, this, &CallChoicesModel::keyChanged);
    connect(key_.get(), &TalkKey::pressed, this, [this] { choices_->press(); });
    connect(key_.get(), &TalkKey::released, this, [this] { choices_->release(); });
    connect(key_.get(), &TalkKey::mutePressed, this, [this] { choices_->switchMute(); });
    connect(key_.get(), &TalkKey::deafenPressed, this, [this] { choices_->switchDeafen(); });
    QPointer<QObject> guard(this);
    changes_ = choices_->changes([this, guard](const CallChoices::State&) {
        post(guard, [this] { install(choices_->state()); });
    });
}

CallChoicesModel::~CallChoicesModel() {
    changes_.reset();
    state_ = choices_->state();
    keep();
}

void CallChoicesModel::setVolume(const QString& accountId, int percent) {
    choices_->setVolume(accountId.toStdString(), percent);
}

void CallChoicesModel::setMuteKeys(bool areOn) {
    if (areOn == hasMuteKeys_) return;
    hasMuteKeys_ = areOn;
    keeping_.start();
    follow();
    emit changed();
}

void CallChoicesModel::setRoom(std::function<MicrophoneLevel()> microphone) {
    isInCall_ = bool(microphone);
    if (microphone_) microphone_->setRoom(std::move(microphone));
    follow();
}

void CallChoicesModel::follow() {
    const TalkKey::Wanted wanted{.talk = isInCall_ && state_.isPushToTalk,
                                 .switches = isInCall_ && hasMuteKeys_};
    if (wanted.isAny())
        key_->listen(wanted);
    else
        key_->stop();
    if (!wanted.talk) choices_->release();
}

void CallChoicesModel::forget() {
    choices_->forget();
    setMuteKeys(false);
    keeping_.stop();
    kept_ = {};
    keptMuteKeys_ = false;
    settings_.clear();
    settings_.sync();
    QFile::remove(settings_.fileName());
}

void CallChoicesModel::install(const CallChoices::State& state) {
    if (state == state_) return;
    const CallChoices::State before = std::exchange(state_, state);
    keeping_.start();
    if (state.isPushToTalk != before.isPushToTalk) follow();
    if (inTheMenu(state) != inTheMenu(before)) emit changed();
}

void CallChoicesModel::keep() {
    CallChoices::State now = state_;
    now.isKeyHeld = now.isTesting = false;
    if (now == kept_ && hasMuteKeys_ == keptMuteKeys_) return;
    kept_ = now;
    keptMuteKeys_ = hasMuteKeys_;
    // One that QSettings makes itself can be read by every user of the computer.
    const QFileInfo file(settings_.fileName());
    if (QDir().mkpath(file.absolutePath()))
        (void)QFile(file.filePath()).open(QFile::NewOnly, QFile::ReadOwner | QFile::WriteOwner);
    settings_.setValue(pushToTalkKey, now.isPushToTalk);
    settings_.setValue(chimesKey, now.hasChimes);
    settings_.setValue(findsSpeechKey, now.findsSpeech);
    settings_.setValue(quietestKey, now.quietest);
    settings_.setValue(releaseDelayKey, qlonglong(now.releaseDelay.count()));
    settings_.setValue(keyDownSoundKey, now.hasKeyDownSound);
    settings_.setValue(keyUpSoundKey, now.hasKeyUpSound);
    settings_.setValue(suppressesNoiseKey, now.suppressesNoise);
    settings_.setValue(mutedKey, now.isMuted);
    settings_.setValue(deafenedKey, now.isDeafened);
    settings_.setValue(muteKeysKey, hasMuteKeys_);
    settings_.remove(volumesGroup);
    for (const auto& [accountId, percent] : now.volumes)
        settings_.setValue(volumesGroup + "/" + QString::fromStdString(accountId), percent);
    settings_.sync();
}

}  // namespace kannu::models
