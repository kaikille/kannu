#include "kannu/models/map_pictures.h"

#include <QBuffer>
#include <QImageReader>
#include <QMetaObject>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QTimer>
#include <QUrl>

#include <algorithm>
#include <deque>
#include <optional>
#include <set>
#include <string>
#include <utility>

#include "kannu/map_picture_store.h"

namespace kannu::models {

namespace {

// How many pictures that are wanted no more stay in memory, some 260 KB each.
constexpr std::size_t maxOthers = 64;
constexpr std::chrono::seconds longestAskedPause{3600};

constexpr const char* addressKey = "map/pictures";
constexpr const char* explainedKey = "map/isExplained";
// Of a reply.
constexpr const char* isTooBig = "isTooBig";

std::string addressIn(const QSettings& settings) {
    const QString address = settings.value(addressKey).toString();
    const QUrl url(address);
    const bool isSound = (url.scheme() == "https" || url.scheme() == "http") &&
                         address.contains("{z}") && address.contains("{x}") &&
                         address.contains("{y}");
    return isSound ? address.toStdString() : MapPictureStore::defaultAddress;
}

// Null for what is no picture of a map.
QImage decoded(const std::string& bytes) {
    QByteArray data = QByteArray::fromRawData(bytes.data(), qsizetype(bytes.size()));
    QBuffer buffer(&data);
    QImageReader reader(&buffer);
    const QByteArray format = reader.format();
    if (format != "png" && format != "jpeg" && format != "webp") return {};
    const QSize size = reader.size();
    if (size.isEmpty() || size.width() > MapPictures::maxSide ||
        size.height() > MapPictures::maxSide)
        return {};
    return reader.read().convertToFormat(QImage::Format_ARGB32_Premultiplied);
}

}  // namespace

// Asks, reads the disk and decodes, on a thread of its own.
class MapPictures::Worker final : public QObject {
public:
    Worker(MapPictures* owner, const QString& folder, std::string address, Timing timing)
        : owner_(owner),
          timing_(timing),
          store_(folder.toStdString(), std::move(address)),
          rest_(new QTimer(this)),
          pause_(new QTimer(this)) {
        for (QTimer* timer : {rest_, pause_}) {
            timer->setSingleShot(true);
            connect(timer, &QTimer::timeout, this, [this] { ask(); });
        }
        rest_->setInterval(timing_.rest);
    }

    void want(const std::vector<MapPicture>& wanted, const std::set<MapPicture>& here, int round) {
        round_ = round;
        std::vector<QNetworkReply*> unwanted;
        std::erase_if(running_, [&](const auto& each) {
            if (std::ranges::find(wanted, each.first) != wanted.end()) return false;
            unwanted.push_back(each.second);
            return true;
        });
        for (QNetworkReply* reply : unwanted) reply->abort();

        due_.clear();
        if (wanted.empty()) {
            missing_.clear();
            old_.clear();
        }
        for (const MapPicture& picture : wanted) {
            if (!here.contains(picture)) read(picture);
            if ((!here.contains(picture) && !found_.contains(picture)) || old_.contains(picture))
                if (!running_.contains(picture) && !missing_.contains(picture))
                    due_.push_back(picture);
        }
        found_.clear();
        rest_->start();
    }

    void clear(int round) {
        want({}, {}, round);
        store_.clear();
    }

private:
    // Hands over a kept picture, also one that is old until the server has a newer one.
    void read(const MapPicture& picture) {
        const auto kept = store_.find(picture);
        const QImage image = kept ? decoded(kept->bytes) : QImage();
        if (image.isNull()) return;
        found_.insert(picture);
        if (!kept->isFresh) old_.insert(picture);
        deliver(picture, image);
    }

    void deliver(const MapPicture& picture, const QImage& image) {
        QMetaObject::invokeMethod(owner_, [owner = owner_, picture, image, round = round_] {
            owner->take(picture, image, round);
        });
    }

    void ask() {
        if (rest_->isActive() || pause_->isActive()) return;
        // After a failure one is enough to see whether it is over.
        const std::size_t limit = failures_ > 0 ? 1 : atOnce;
        while (running_.size() < limit && !due_.empty()) {
            const MapPicture picture = due_.front();
            due_.pop_front();
            send(picture);
        }
    }

    void send(const MapPicture& picture) {
        if (!network_) {
            network_ = new QNetworkAccessManager(this);
            // Another server would see the area too.
            network_->setRedirectPolicy(QNetworkRequest::SameOriginRedirectPolicy);
            network_->setTransferTimeout(timing_.answerLimit);
        }
        QNetworkRequest request(QUrl(QString::fromStdString(store_.address(picture))));
        request.setHeader(QNetworkRequest::UserAgentHeader, userAgent);
        request.setAttribute(QNetworkRequest::CookieLoadControlAttribute, QNetworkRequest::Manual);
        request.setAttribute(QNetworkRequest::CookieSaveControlAttribute, QNetworkRequest::Manual);
        if (old_.contains(picture)) {
            if (const auto kept = store_.find(picture)) {
                if (!kept->etag.empty())
                    request.setRawHeader("If-None-Match", QByteArray::fromStdString(kept->etag));
                if (!kept->lastModified.empty())
                    request.setRawHeader("If-Modified-Since",
                                         QByteArray::fromStdString(kept->lastModified));
            }
        }
        QNetworkReply* reply = network_->get(request);
        running_.emplace(picture, reply);
        connect(reply, &QNetworkReply::downloadProgress, this, [reply](qint64 received, qint64) {
            if (received <= maxBytes) return;
            reply->setProperty(isTooBig, true);
            reply->abort();
        });
        connect(reply, &QNetworkReply::finished, this, [this, reply] { finish(reply); });
    }

    void finish(QNetworkReply* reply) {
        reply->deleteLater();
        const auto found =
            std::ranges::find(running_, reply, [](const auto& each) { return each.second; });
        if (found == running_.end()) return;
        const MapPicture picture = found->first;
        running_.erase(found);

        const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        const MapPictureStore::Headers headers{reply->rawHeader("Cache-Control").toStdString(),
                                               reply->rawHeader("ETag").toStdString(),
                                               reply->rawHeader("Last-Modified").toStdString()};
        if (status == 304 && old_.erase(picture) > 0) {
            store_.renew(picture, headers);
            succeed();
        } else if (status == 200) {
            const bool isWhole = reply->error() == QNetworkReply::NoError;
            const std::string bytes = isWhole ? reply->readAll().toStdString() : std::string();
            const QImage image = decoded(bytes);
            if (!image.isNull()) {
                store_.keep(picture, bytes, headers);
                old_.erase(picture);
                deliver(picture, image);
                succeed();
            } else if (isWhole || reply->property(isTooBig).toBool()) {
                giveUp(picture);
            } else {
                fail(picture, reply);
            }
        } else if (status == 404 || status == 410) {
            giveUp(picture);
        } else {
            fail(picture, reply);
        }
        ask();
    }

    void succeed() {
        failures_ = 0;
        tell(false);
    }

    // The server has no such picture, which another question would not change.
    void giveUp(const MapPicture& picture) {
        missing_.insert(picture);
        tell(true);
    }

    void fail(const MapPicture& picture, QNetworkReply* reply) {
        due_.push_back(picture);
        tell(true);
        // Those that were asked for beside each other count as one.
        if (pause_->isActive()) return;
        auto pause = timing_.longestRetry;
        if (failures_ < 16) pause = std::min(pause, timing_.retry * (1 << failures_));
        ++failures_;
        bool isNumber = false;
        const int asked = reply->rawHeader("Retry-After").toInt(&isNumber);
        if (isNumber && asked > 0)
            pause = std::max<std::chrono::milliseconds>(
                pause, std::min<std::chrono::milliseconds>(std::chrono::seconds(asked),
                                                           longestAskedPause));
        pause_->start(pause);
    }

    void tell(bool isFailing) {
        QMetaObject::invokeMethod(owner_,
                                  [owner = owner_, isFailing] { owner->setFailing(isFailing); });
    }

    MapPictures* const owner_;
    const Timing timing_;
    MapPictureStore store_;
    QTimer* const rest_;
    QTimer* const pause_;
    QNetworkAccessManager* network_ = nullptr;
    int round_ = 0;
    std::deque<MapPicture> due_;
    std::map<MapPicture, QNetworkReply*> running_;
    // Found on the disk for the question under way.
    std::set<MapPicture> found_;
    // Handed over, and to be asked for anew.
    std::set<MapPicture> old_;
    std::set<MapPicture> missing_;
    // Failures in a row.
    int failures_ = 0;
};

MapPictures::MapPictures(const QString& folder, const QString& settingsFile, Timing timing,
                         QObject* parent)
    : QObject(parent),
      settings_(settingsFile, QSettings::IniFormat),
      isExplained_(settings_.value(explainedKey).toBool()),
      worker_(new Worker(this, folder, addressIn(settings_), timing)) {
    thread_.setObjectName("map pictures");
    worker_->moveToThread(&thread_);
    connect(&thread_, &QThread::finished, worker_, &QObject::deleteLater);
    thread_.start(QThread::LowPriority);
}

MapPictures::~MapPictures() {
    // Behind what was asked before, such as forget.
    QMetaObject::invokeMethod(worker_, [this] { worker_->want({}, {}, round_); },
                              Qt::BlockingQueuedConnection);
    thread_.quit();
    thread_.wait();
}

void MapPictures::want(const std::vector<MapPicture>& pictures) {
    if (pictures == wanted_) return;
    wanted_ = pictures;
    ++changes_;
    for (const MapPicture& picture : wanted_) wantedAt_[picture] = changes_;
    if (wanted_.empty()) {
        here_.clear();
        wantedAt_.clear();
    }
    makeRoom();
    std::set<MapPicture> here;
    for (const auto& [picture, image] : here_) here.insert(picture);
    QMetaObject::invokeMethod(worker_, [this, wanted = wanted_, here = std::move(here),
                                        round = round_] { worker_->want(wanted, here, round); });
}

void MapPictures::explain() {
    if (isExplained_) return;
    isExplained_ = true;
    settings_.setValue(explainedKey, true);
    emit isExplainedChanged();
}

void MapPictures::forget() {
    ++round_;
    wanted_.clear();
    here_.clear();
    wantedAt_.clear();
    QMetaObject::invokeMethod(worker_, [this, round = round_] { worker_->clear(round); });
    setFailing(false);
    settings_.remove(explainedKey);
    if (std::exchange(isExplained_, false)) emit isExplainedChanged();
}

void MapPictures::take(const MapPicture& picture, const QImage& image, int round) {
    if (round != round_ || wanted_.empty()) return;
    here_.insert_or_assign(picture, image);
    wantedAt_.try_emplace(picture, 0);
    makeRoom();
    emit arrived();
}

void MapPictures::setFailing(bool isFailing) {
    if (isFailing == isFailing_) return;
    isFailing_ = isFailing;
    emit isFailingChanged();
}

void MapPictures::makeRoom() {
    std::vector<std::pair<std::uint64_t, MapPicture>> others;
    for (const auto& [picture, image] : here_)
        if (wantedAt_[picture] != changes_) others.emplace_back(wantedAt_[picture], picture);
    std::ranges::sort(others);
    for (std::size_t i = 0; i + maxOthers < others.size(); ++i) here_.erase(others[i].second);
    std::erase_if(wantedAt_, [&](const auto& each) {
        return each.second != changes_ && !here_.contains(each.first);
    });
}

}  // namespace kannu::models
