#include "kannu/win/map_pictures.h"

#include <algorithm>
#include <deque>
#include <fstream>
#include <set>
#include <system_error>
#include <utility>

#include "loop.h"

namespace kannu::win {

namespace {

// How many pictures that are wanted no more stay in memory, some 260 KB each.
constexpr std::size_t maxOthers = 64;
constexpr std::chrono::seconds longestAskedPause{3600};

// The lines of the settings file.
constexpr const char* addressLine = "pictures ";
constexpr const char* explainedLine = "explained";

bool isSound(const std::string& address) {
    return (address.starts_with("https://") || address.starts_with("http://")) &&
           address.find("{z}") != std::string::npos && address.find("{x}") != std::string::npos &&
           address.find("{y}") != std::string::npos;
}

// A path as the store takes it, in UTF-8.
std::string text(const std::filesystem::path& path) {
    const auto utf8 = path.u8string();
    return {utf8.begin(), utf8.end()};
}

}  // namespace

// Asks, reads the disk and decodes, on the loop's thread.
class MapPictures::Worker {
public:
    using Deliver =
        std::function<void(const MapPicture&, std::shared_ptr<const MapImage>, int round)>;

    Worker(std::shared_ptr<Loop> loop, const std::filesystem::path& folder, std::string address,
           Timing timing, PictureFetcher fetch, PictureDecoder decode, Deliver deliver,
           std::function<void(bool isFailing)> tell)
        : loop_(std::move(loop)), timing_(timing), store_(text(folder), std::move(address)),
          fetch_(std::move(fetch)), decode_(std::move(decode)), deliver_(std::move(deliver)),
          tell_(std::move(tell)) {}

    void want(const std::vector<MapPicture>& wanted, const std::set<MapPicture>& here, int round) {
        round_ = round;
        std::erase_if(running_, [&](const auto& each) {
            return std::ranges::find(wanted, each.first) == wanted.end();
        });
        due_.clear();
        if (wanted.empty()) {
            missing_.clear();
            old_.clear();
        }
        for (const MapPicture& picture : wanted) {
            const bool isHere = here.contains(picture) || read(picture);
            if ((!isHere || old_.contains(picture)) && !running_.contains(picture) &&
                !missing_.contains(picture))
                due_.push_back(picture);
        }
        loop_->after(timing_.rest, [this, change = ++changes_] {
            if (change != changes_) return;
            isMoving_ = false;
            ask();
        });
        isMoving_ = true;
    }

    void clear(int round) {
        want({}, {}, round);
        store_.clear();
    }

private:
    struct Running {
        // Tells this request's answer from that of an earlier one for the same picture.
        std::uint64_t number = 0;
        std::shared_ptr<void> request;
    };

    // Hands over a kept picture, also one that is old until the server has a newer one.
    bool read(const MapPicture& picture) {
        const auto kept = store_.find(picture);
        const auto image = kept ? decode_(kept->bytes) : nullptr;
        if (!image) return false;
        if (!kept->isFresh) old_.insert(picture);
        deliver_(picture, image, round_);
        return true;
    }

    void ask() {
        if (isMoving_ || isPausing_) return;
        // After a failure one is enough to see whether it is over.
        const std::size_t limit = failures_ > 0 ? 1 : atOnce;
        while (running_.size() < limit && !due_.empty()) {
            const MapPicture picture = due_.front();
            due_.pop_front();
            send(picture);
        }
    }

    void send(const MapPicture& picture) {
        PictureRequest request{store_.address(picture), {}, {}, timing_.answerLimit};
        if (old_.contains(picture)) {
            if (const auto kept = store_.find(picture)) {
                request.etag = kept->etag;
                request.lastModified = kept->lastModified;
            }
        }
        const auto number = ++lastNumber_;
        running_[picture] = {
            number, fetch_(std::move(request), [this, loop = std::weak_ptr(loop_), picture,
                                                number](PictureAnswer answer) {
                const auto running = loop.lock();
                if (!running) return;
                running->post([this, picture, number, answer = std::move(answer)] {
                    finish(picture, number, answer);
                });
            })};
    }

    void finish(const MapPicture& picture, std::uint64_t number, const PictureAnswer& answer) {
        const auto found = running_.find(picture);
        if (found == running_.end() || found->second.number != number) return;
        running_.erase(found);

        if (answer.status == 304 && old_.erase(picture) > 0) {
            store_.renew(picture, answer.headers);
            succeed();
        } else if (answer.status == 200) {
            const auto image = answer.isWhole ? decode_(answer.bytes) : nullptr;
            if (image) {
                store_.keep(picture, answer.bytes, answer.headers);
                old_.erase(picture);
                deliver_(picture, image, round_);
                succeed();
            } else if (answer.isWhole || answer.isTooBig) {
                giveUp(picture);
            } else {
                fail(picture, answer);
            }
        } else if (answer.status == 404 || answer.status == 410) {
            giveUp(picture);
        } else {
            fail(picture, answer);
        }
        ask();
    }

    void succeed() {
        failures_ = 0;
        tell_(false);
    }

    // The server has no such picture, which another question would not change.
    void giveUp(const MapPicture& picture) {
        missing_.insert(picture);
        tell_(true);
    }

    void fail(const MapPicture& picture, const PictureAnswer& answer) {
        due_.push_back(picture);
        tell_(true);
        // Those that were asked for beside each other count as one.
        if (isPausing_) return;
        auto pause = timing_.longestRetry;
        if (failures_ < 16) pause = std::min(pause, timing_.retry * (1 << failures_));
        ++failures_;
        if (answer.retryAfter > 0)
            pause = std::max<std::chrono::milliseconds>(
                pause, std::min(std::chrono::seconds(answer.retryAfter), longestAskedPause));
        isPausing_ = true;
        loop_->after(pause, [this] {
            isPausing_ = false;
            ask();
        });
    }

    const std::shared_ptr<Loop> loop_;
    const Timing timing_;
    MapPictureStore store_;
    const PictureFetcher fetch_;
    const PictureDecoder decode_;
    const Deliver deliver_;
    const std::function<void(bool)> tell_;
    // Whether what is wanted changed less than rest ago, and how often it changed.
    bool isMoving_ = false;
    std::uint64_t changes_ = 0;
    bool isPausing_ = false;
    int round_ = 0;
    std::uint64_t lastNumber_ = 0;
    std::deque<MapPicture> due_;
    std::map<MapPicture, Running> running_;
    // Handed over, and to be asked for anew.
    std::set<MapPicture> old_;
    std::set<MapPicture> missing_;
    // Failures in a row.
    int failures_ = 0;
};

MapPictures::MapPictures(Dispatcher& dispatcher, const std::filesystem::path& folder,
                         std::filesystem::path settingsFile, PictureFetcher fetch,
                         PictureDecoder decode, Timing timing)
    : ViewModel(dispatcher), settingsFile_(std::move(settingsFile)),
      loop_(std::make_shared<Loop>()) {
    std::ifstream stream(settingsFile_, std::ios::binary);
    for (std::string line; std::getline(stream, line);) {
        // A person may have written the file with an editor.
        if (line.ends_with('\r')) line.pop_back();
        if (line == explainedLine) isExplained_ = true;
        if (line.starts_with(addressLine)) address_ = line.substr(std::string(addressLine).size());
    }
    worker_ = std::make_unique<Worker>(
        loop_, folder, isSound(address_) ? address_ : MapPictureStore::defaultAddress, timing,
        std::move(fetch), std::move(decode),
        [this, post = poster()](const MapPicture& picture, std::shared_ptr<const MapImage> image,
                                int round) {
            post([this, picture, image = std::move(image), round] { take(picture, image, round); });
        },
        [this, post = poster()](bool isFailing) {
            post([this, isFailing] { setFailing(isFailing); });
        });
}

MapPictures::~MapPictures() {
    // Behind what was asked before, such as forget.
    loop_->perform([this] { worker_->want({}, {}, round_); });
    loop_->stop();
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
    loop_->post([worker = worker_.get(), wanted = wanted_, here = std::move(here),
                 round = round_] { worker->want(wanted, here, round); });
}

void MapPictures::explain() {
    if (std::exchange(isExplained_, true)) return;
    keepSettings();
    changed();
}

void MapPictures::forget() {
    ++round_;
    wanted_.clear();
    here_.clear();
    wantedAt_.clear();
    loop_->post([worker = worker_.get(), round = round_] { worker->clear(round); });
    setFailing(false);
    if (!std::exchange(isExplained_, false)) return;
    keepSettings();
    changed();
}

void MapPictures::take(const MapPicture& picture, std::shared_ptr<const MapImage> image,
                       int round) {
    if (round != round_ || wanted_.empty()) return;
    here_.insert_or_assign(picture, std::move(image));
    wantedAt_.try_emplace(picture, 0);
    makeRoom();
    arrived();
}

void MapPictures::setFailing(bool isFailing) {
    if (std::exchange(isFailing_, isFailing) != isFailing) changed();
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

void MapPictures::keepSettings() {
    if (settingsFile_.empty()) return;
    if (address_.empty() && !isExplained_) {
        std::error_code error;
        std::filesystem::remove(settingsFile_, error);
        return;
    }
    std::ofstream stream(settingsFile_, std::ios::binary | std::ios::trunc);
    if (!address_.empty()) stream << addressLine << address_ << '\n';
    if (isExplained_) stream << explainedLine << '\n';
}

}  // namespace kannu::win
