#include "kannu/models/call_choices_model.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>

#include <utility>

#include "background.h"

namespace kannu::models {

static_assert(int(KannuEnums::Talking::Closed) == int(Talking::closed));
static_assert(int(KannuEnums::TalkKey::Unavailable) == int(TalkKey::Access::unavailable));

namespace {

const QString pushToTalkKey = QStringLiteral("push-to-talk");
const QString chimesKey = QStringLiteral("sounds");
const QString volumesGroup = QStringLiteral("volumes");

CallChoices::State read(QSettings& settings) {
    CallChoices::State state;
    state.isPushToTalk = settings.value(pushToTalkKey, state.isPushToTalk).toBool();
    state.hasChimes = settings.value(chimesKey, state.hasChimes).toBool();
    settings.beginGroup(volumesGroup);
    for (const QString& accountId : settings.childKeys())
        state.volumes[accountId.toStdString()] =
            settings.value(accountId, CallChoices::normalVolume).toInt();
    settings.endGroup();
    return state;
}

}  // namespace

CallChoicesModel::CallChoicesModel(std::unique_ptr<TalkKey> key, const QString& settingsFile,
                                   std::chrono::milliseconds keepDelay, QObject* parent)
    : ViewModel(parent),
      settings_(settingsFile, QSettings::IniFormat),
      kept_(read(settings_)),
      choices_(std::make_shared<CallChoices>(kept_)),
      state_(choices_->state()),
      key_(std::move(key)) {
    keeping_.setSingleShot(true);
    keeping_.setInterval(keepDelay);
    connect(&keeping_, &QTimer::timeout, this, &CallChoicesModel::keep);
    connect(key_.get(), &TalkKey::changed, this, &CallChoicesModel::keyChanged);
    connect(key_.get(), &TalkKey::pressed, this, [this] { choices_->press(); });
    connect(key_.get(), &TalkKey::released, this, [this] { choices_->release(); });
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

void CallChoicesModel::setInCall(bool isInCall) {
    isInCall_ = isInCall;
    follow();
}

void CallChoicesModel::follow() {
    if (isInCall_ && state_.isPushToTalk) return key_->listen();
    key_->stop();
    choices_->release();
}

void CallChoicesModel::forget() {
    choices_->forget();
    keeping_.stop();
    kept_ = {};
    settings_.clear();
    settings_.sync();
    QFile::remove(settings_.fileName());
}

void CallChoicesModel::install(const CallChoices::State& state) {
    if (state == state_) return;
    const CallChoices::State before = std::exchange(state_, state);
    keeping_.start();
    if (state.isPushToTalk != before.isPushToTalk) follow();
    if (state.isPushToTalk != before.isPushToTalk || state.hasChimes != before.hasChimes)
        emit changed();
}

void CallChoicesModel::keep() {
    CallChoices::State now = state_;
    now.isKeyHeld = false;
    if (now == kept_) return;
    kept_ = now;
    // One that QSettings makes itself can be read by every user of the computer.
    const QFileInfo file(settings_.fileName());
    if (QDir().mkpath(file.absolutePath()))
        (void)QFile(file.filePath()).open(QFile::NewOnly, QFile::ReadOwner | QFile::WriteOwner);
    settings_.setValue(pushToTalkKey, now.isPushToTalk);
    settings_.setValue(chimesKey, now.hasChimes);
    settings_.remove(volumesGroup);
    for (const auto& [accountId, percent] : now.volumes)
        settings_.setValue(volumesGroup + "/" + QString::fromStdString(accountId), percent);
    settings_.sync();
}

}  // namespace kannu::models
