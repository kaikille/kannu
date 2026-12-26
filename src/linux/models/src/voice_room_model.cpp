#include "kannu/models/voice_room_model.h"

#include <QThreadPool>

#include <algorithm>

#include "background.h"

namespace kannu::models {

static_assert(int(KannuEnums::ShareQuality::Higher) == int(ShareSettings::Quality::higher));
static_assert(int(KannuEnums::ScreenPlace::OwnWindow) == int(ScreenPlace::Place::ownWindow));
static_assert(int(KannuEnums::ScreenPlace::FullScreen) == int(ScreenPlace::Place::fullScreen));
static_assert(int(KannuEnums::SharePriority::Sharpness) ==
              int(ShareSettings::Priority::sharpness));
static_assert(int(KannuEnums::RoomConnection::Incomplete) == int(RoomConnection::incomplete));

namespace {

QVariantList names(const auto& participants) {
    QVariantList list;
    for (const auto& participant : participants)
        list.append(QVariantMap{{"name", QString::fromStdString(participant.name.value_or(""))},
                                {"isOwnAccount", participant.isOwnAccount}});
    return list;
}

}  // namespace

QVariant ParticipantRows::data(const QModelIndex& index, int role) const {
    if (!index.isValid() || index.row() >= rowCount()) return {};
    const auto& participant = rows_[std::size_t(index.row())];
    switch (role) {
    case AccountId:
        return QString::fromStdString(participant.id.accountId);
    case SessionId:
        return QString::fromStdString(participant.id.sessionId);
    case Name:
        return QString::fromStdString(participant.name.value_or(""));
    case IsOwnAccount:
        return participant.isOwnAccount;
    case Link:
        return QVariant::fromValue(linkState(participant.link));
    case IsSharingScreen:
        return participant.isSharingScreen;
    case IsWatched:
        return participant.isWatched;
    case IsConnectingAgain:
        return participant.isConnectingAgain;
    case IsSpeaking:
        return participant.isSpeaking;
    case IsMuted:
        return participant.isMuted;
    case IsDeafened:
        return participant.isDeafened;
    case Volume:
        return participant.volume;
    }
    return {};
}

QHash<int, QByteArray> ParticipantRows::roleNames() const {
    return {{AccountId, "accountId"},
            {SessionId, "sessionId"},
            {Name, "name"},
            {IsOwnAccount, "isOwnAccount"},
            {Link, "link"},
            {IsSharingScreen, "isSharingScreen"},
            {IsWatched, "isWatched"},
            {IsConnectingAgain, "isConnectingAgain"},
            {IsSpeaking, "isSpeaking"},
            {IsMuted, "isMuted"},
            {IsDeafened, "isDeafened"},
            {Volume, "volume"}};
}

// Pictures arrive on the engine's threads, up to 30 a second. Only the newest waits for the
// application's thread, and at most one hand-over is queued.
struct ScreenFeed::Inbox {
    std::mutex mutex;
    std::optional<ScreenFrame> newest;
    bool isPosted = false;
};

ScreenFeed::ScreenFeed(QObject* parent) : QObject(parent), inbox_(std::make_shared<Inbox>()) {}

ScreenFeed::~ScreenFeed() {
    reading_.reset();
}

void ScreenFeed::watch() {
    if (++watchers_ == 1) read();
}

void ScreenFeed::unwatch() {
    if (watchers_ == 0 || --watchers_ > 0) return;
    read();
}

void ScreenFeed::show(Reader reader) {
    reader_ = std::move(reader);
    read();
}

void ScreenFeed::read() {
    reading_.reset();
    {
        std::lock_guard lock(inbox_->mutex);
        inbox_->newest.reset();
    }
    if (!picture_.isNull()) setPicture(QImage());
    if (!reader_ || watchers_ == 0) return;
    QPointer<QObject> guard(this);
    reading_ = reader_([this, guard, inbox = inbox_](const ScreenFrame& frame) {
        std::lock_guard lock(inbox->mutex);
        inbox->newest = frame;
        if (inbox->isPosted) return;
        inbox->isPosted = true;
        post(guard, [this] { take(); });
    });
}

void ScreenFeed::take() {
    std::optional<ScreenFrame> frame;
    {
        std::lock_guard lock(inbox_->mutex);
        frame = std::move(inbox_->newest);
        inbox_->newest.reset();
        inbox_->isPosted = false;
    }
    if (!frame || !frame->pixels || frame->width <= 0 || frame->height <= 0) return;
    // The image borrows the frame's pixels and keeps them alive while it or a copy of it lives.
    using Pixels = std::shared_ptr<const std::vector<std::uint8_t>>;
    auto* kept = new Pixels(frame->pixels);
    setPicture(QImage((*kept)->data(), frame->width, frame->height, frame->width * 4,
                      QImage::Format_RGB32,
                      [](void* pixels) { delete static_cast<Pixels*>(pixels); }, kept));
}

void ScreenFeed::setPicture(QImage picture) {
    const bool isResized = picture.size() != picture_.size();
    picture_ = std::move(picture);
    emit pictureChanged();
    if (isResized) emit pictureSizeChanged();
}

VoiceRoomModel::VoiceRoomModel(Account account, std::shared_ptr<ChatService> service,
                               std::shared_ptr<CallEngine> engine,
                               std::shared_ptr<RoomCalls> calls, QObject* parent)
    : ViewModel(parent),
      room_(std::make_shared<VoiceRoom>(std::move(account), std::move(service),
                                        std::move(engine))),
      calls_(std::move(calls)),
      canShareScreen_(room_->canShareScreen()) {
    QPointer<QObject> guard(this);
    changes_ = room_->changes([this, guard](const VoiceRoom::State& state) {
        post(guard, [this, state] { install(state); });
    });
}

VoiceRoomModel::~VoiceRoomModel() {
    changes_.reset();
    screen_.show(nullptr);
    // Taken here, so that a join still on its way comes to nothing. The leave waits to be sent.
    auto leaving = room_->leaving();
    QThreadPool::globalInstance()->start([leaving = std::move(leaving), room = std::move(room_)] {
        try {
            leaving();
        } catch (...) {
        }
    });
}

// Two jobs of the thread pool may start in either order, so the room takes each choice here.
void VoiceRoomModel::run(std::function<void()> work) {
    inBackground(
        this,
        [room = room_, call = calls_->begin(), work = std::move(work)]() mutable {
            const auto running = std::exchange(call, nullptr);
            work();
        },
        [] {},
        [this](const Error& error) { fail(error); });
}

void VoiceRoomModel::join(const QString& groupId) { run(room_->joining(groupId.toStdString())); }

void VoiceRoomModel::leave() { run(room_->leaving()); }

void VoiceRoomModel::setMuted(bool muted) { room_->choices()->setMuted(muted); }

void VoiceRoomModel::setDeafened(bool deafened) { room_->choices()->setDeafened(deafened); }

void VoiceRoomModel::startScreenShare() {
    inBackground(
        this, [room = room_] { room->startScreenShare(); }, [] {},
        [this](const Error& error) { fail(error); });
}

void VoiceRoomModel::stopScreenShare() {
    inBackground(
        this, [room = room_] { room->stopScreenShare(); }, [] {},
        [this](const Error& error) { fail(error); });
}

// From the room's own state, since shareSettings_ follows it only after a turn of the event loop.
void VoiceRoomModel::setShareQuality(KannuEnums::ShareQuality quality) {
    auto settings = room_->state().shareSettings;
    settings.quality = ShareSettings::Quality(quality);
    room_->setShareSettings(settings);
}

void VoiceRoomModel::setSharePriority(KannuEnums::SharePriority priority) {
    auto settings = room_->state().shareSettings;
    settings.priority = ShareSettings::Priority(priority);
    room_->setShareSettings(settings);
}

void VoiceRoomModel::watchScreen(const QString& accountId, const QString& sessionId) {
    room_->watchScreen({accountId.toStdString(), sessionId.toStdString()});
}

void VoiceRoomModel::move(void (ScreenPlace::*how)()) {
    const auto before = place_.now();
    (place_.*how)();
    if (place_.now() != before) emit screenPlaceChanged();
}

void VoiceRoomModel::showScreenInRoom() {
    move(&ScreenPlace::bringBack);
}

void VoiceRoomModel::showScreenInOwnWindow() {
    if (isWatching()) move(&ScreenPlace::moveOut);
}

void VoiceRoomModel::switchFullScreen() {
    if (isWatching()) move(&ScreenPlace::switchFullScreen);
}

void VoiceRoomModel::install(const VoiceRoom::State& state) {
    const QString joined = QString::fromStdString(state.joinedGroupId.value_or(""));
    if (joined != joinedGroupId_) {
        joinedGroupId_ = joined;
        emit joinedGroupIdChanged();
    }
    if (state.isJoining != isJoining_) {
        isJoining_ = state.isJoining;
        emit isJoiningChanged();
    }
    if (state.isOpeningRoom != isOpeningRoom_) {
        isOpeningRoom_ = state.isOpeningRoom;
        emit isOpeningRoomChanged();
    }
    if (state.isMuted != isMuted_) {
        isMuted_ = state.isMuted;
        emit isMutedChanged();
    }
    if (state.isDeafened != isDeafened_) {
        isDeafened_ = state.isDeafened;
        emit isDeafenedChanged();
    }
    if (const auto connection = KannuEnums::RoomConnection(state.connection);
        connection != connection_) {
        connection_ = connection;
        emit connectionChanged();
    }
    if (state.isSpeaking != isSpeaking_) {
        isSpeaking_ = state.isSpeaking;
        emit isSpeakingChanged();
    }
    if (const auto talking = KannuEnums::Talking(state.talking); talking != talking_) {
        talking_ = talking;
        emit talkingChanged();
    }
    if (state.isSharingScreen != isSharingScreen_) {
        isSharingScreen_ = state.isSharingScreen;
        emit isSharingScreenChanged();
    }
    if (state.shareSettings != shareSettings_) {
        shareSettings_ = state.shareSettings;
        emit shareSettingsChanged();
    }
    const bool watched = isWatching();
    const bool wasOn = isWatchedScreenOn_;
    // A screen that comes back does so on another link, so its pictures are asked for anew.
    if (state.watchedScreen != watchedScreen_ || state.isWatchedScreenOn != isWatchedScreenOn_) {
        watchedScreen_ = state.watchedScreen;
        isWatchedScreenOn_ = state.isWatchedScreenOn;
        screen_.show(isWatchedScreenOn_ ? ScreenFeed::Reader([room = room_, peer = *watchedScreen_](
                                                                 auto onFrame) {
            return room->screenFrames(peer, std::move(onFrame));
        })
                                        : ScreenFeed::Reader());
    }
    participants_.replace(state.participants);
    if (const QVariantList others = names(state.participants); others != others_) {
        others_ = others;
        emit othersChanged();
    }
    QVariantMap whose;
    for (const auto& participant : state.participants)
        if (participant.isWatched)
            whose = {{"name", QString::fromStdString(participant.name.value_or(""))},
                     {"isOwnAccount", participant.isOwnAccount}};
    if (whose != watchedParticipant_) {
        watchedParticipant_ = whose;
        emit watchedParticipantChanged();
    }
    if (wasOn != isWatchedScreenOn_) emit isWatchedScreenOnChanged();
    if (watched != isWatching()) emit isWatchingChanged();
    if (!isWatching()) move(&ScreenPlace::bringBack);
    QVariantMap seen;
    for (const auto& [groupId, participants] : state.seen)
        seen.insert(QString::fromStdString(groupId), names(participants));
    if (seen != seen_) {
        seen_ = seen;
        emit seenChanged();
    }
}

}  // namespace kannu::models
