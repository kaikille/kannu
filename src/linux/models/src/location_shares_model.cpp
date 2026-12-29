#include "kannu/models/location_shares_model.h"

#include <QThreadPool>

#include <algorithm>
#include <utility>

#include "background.h"

namespace kannu::models {

namespace {

constexpr int maxTicksToTry = 60;
constexpr int ticksToResume = 6;

}  // namespace

LocationSharesModel::LocationSharesModel(LocationSharing::Make make,
                                         std::chrono::milliseconds interval, QObject* parent)
    : ViewModel(parent) {
    QPointer<QObject> guard(this);
    sharing_ = std::make_shared<LocationSharing>(
        std::move(make), [this, guard](const std::string& groupId) {
            post(guard, [this, groupId] {
                refresh();
                emit changed(QString::fromStdString(groupId));
            });
        });
    timer_.setInterval(interval);
    connect(&timer_, &QTimer::timeout, this, &LocationSharesModel::tick);
    timer_.start();
    resume();
}

LocationSharesModel::~LocationSharesModel() {
    if (sharing_) QThreadPool::globalInstance()->start(closing());
}

void LocationSharesModel::tick() {
    if (!sharing_) return;
    // Each try may ask for the keyring, so one that stays closed is asked for less and less.
    const bool isDue = sharing_->made() || --ticksToTry_ <= 0;
    if (sharing_->made())
        triesWait_ = 1;
    else if (isDue)
        ticksToTry_ = triesWait_ = std::min(2 * triesWait_, maxTicksToTry);
    if (isDue) {
        if (!sharing_->made() || ++ticksSinceResume_ >= ticksToResume) resume();
        for (const auto& groupId : unread_) read(groupId);
        runMap();
    }
    refresh();
    emit changed({});
}

void LocationSharesModel::follow(const QString& groupId) {
    if (!followed_.insert(groupId.toStdString()).second) return;
    read(groupId.toStdString());
}

void LocationSharesModel::read(const std::string& groupId) {
    if (!sharing_) return;
    if (!unread_.insert(groupId).second && isReading_.contains(groupId)) return;
    isReading_.insert(groupId);
    inBackground(
        this, [sharing = sharing_, groupId] { sharing->shares().follow(groupId); },
        [this, groupId] {
            isReading_.erase(groupId);
            unread_.erase(groupId);
            refresh();
        },
        [this, groupId](const Error&) { isReading_.erase(groupId); });
}

std::vector<LocationShares::Sharer> LocationSharesModel::sharers(const std::string& groupId) const {
    LocationShares* shares = sharing_ ? sharing_->made() : nullptr;
    return shares ? shares->sharers(groupId) : std::vector<LocationShares::Sharer>();
}

void LocationSharesModel::openMap(const std::string& groupId) {
    wantedMap_ = groupId;
    runMap();
}

void LocationSharesModel::closeMap() {
    wantedMap_.reset();
    runMap();
}

// Two jobs of the thread pool may start in either order, and the last word on the map is the last
// one said here.
void LocationSharesModel::runMap() {
    if (!sharing_ || isMapRunning_ || wantedMap_ == openMap_) return;
    isMapRunning_ = true;
    inBackground(
        this,
        [sharing = sharing_, wanted = wantedMap_] {
            if (wanted)
                sharing->shares().openMap(*wanted);
            else if (LocationShares* shares = sharing->made())
                shares->closeMap();
        },
        [this, wanted = wantedMap_] {
            isMapRunning_ = false;
            openMap_ = wanted;
            refresh();
            if (wanted) emit changed(QString::fromStdString(*wanted));
            runMap();
        },
        [this, wanted = wantedMap_](const Error& error) {
            isMapRunning_ = false;
            if (wanted == wantedMap_)
                emit mapFailed(error);
            else
                runMap();
        });
}

void LocationSharesModel::stop(const std::string& groupId,
                               std::function<void(LocationShares::Stopped)> done,
                               std::function<void(const Error&)> failed) {
    if (!sharing_) return;
    inBackground(
        this, [sharing = sharing_, groupId] { return sharing->shares().stop(groupId); },
        [this, done = std::move(done)](LocationShares::Stopped stopped) {
            refresh();
            done(stopped);
        },
        std::move(failed));
}

void LocationSharesModel::resume() {
    if (!sharing_ || std::exchange(isResuming_, true)) return;
    ticksSinceResume_ = 0;
    inBackground(
        this, [sharing = sharing_] { sharing->shares().resume(); },
        [this] {
            isResuming_ = false;
            refresh();
        },
        [this](const Error&) { isResuming_ = false; });
}

std::function<void(const std::string&)> LocationSharesModel::endingBeforeAccepting() const {
    return [sharing = sharing_](const std::string& groupId) {
        if (sharing) sharing->shares().endBeforeAccepting(groupId);
    };
}

std::function<bool()> LocationSharesModel::endingAll() const {
    return [sharing = sharing_] { return !sharing || sharing->shares().stopAll().empty(); };
}

std::function<void()> LocationSharesModel::closing() {
    timer_.stop();
    return [sharing = std::exchange(sharing_, nullptr)]() mutable { sharing.reset(); };
}

void LocationSharesModel::refresh() {
    QVariantMap counts;
    for (const auto& groupId : followed_)
        if (const auto count = sharers(groupId).size(); count > 0)
            counts.insert(QString::fromStdString(groupId), int(count));
    if (counts == counts_) return;
    counts_ = counts;
    emit countsChanged();
}

}  // namespace kannu::models
