#pragma once

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <map>
#include <memory>
#include <string>
#include <vector>

#include "kannu/map_picture_store.h"
#include "kannu/map_place.h"
#include "kannu/win/view_model.h"

namespace kannu::win {

class Loop;

struct MapImage {
    int width = 0;
    int height = 0;
    // Four bytes a pixel: blue, green, red and alpha, with the colours multiplied by the alpha.
    std::vector<std::uint8_t> pixels;
};

// One question to the server of the map's pictures.
struct PictureRequest {
    std::string address;
    // What the server said of the picture that is kept, each empty for none.
    std::string etag;
    std::string lastModified;
    // How long the answer may bring nothing.
    std::chrono::milliseconds answerLimit{0};
};

struct PictureAnswer {
    // The HTTP status, 0 when no answer came.
    int status = 0;
    // Whether all of the bytes came.
    bool isWhole = false;
    // Whether there were more than MapPictures::maxBytes, which are not read to the end.
    bool isTooBig = false;
    std::string bytes;
    MapPictureStore::Headers headers;
    // Seconds, 0 without them.
    int retryAfter = 0;
};

// Asks the server without waiting and answers once on any thread. The request ends when what it
// returns goes, and an answer already on its way may still come after that. It follows no redirect
// and sends no cookie and no Referer.
using PictureFetcher = std::function<std::shared_ptr<void>(
    PictureRequest request, std::function<void(PictureAnswer)> onAnswer)>;
// Null for what is no picture of a map: another format than PNG, JPEG or WebP, or one with a side
// over MapPictures::maxSide.
using PictureDecoder = std::function<std::shared_ptr<const MapImage>(const std::string& bytes)>;

// The pictures of the map from OpenStreetMap's own server, kept on this device as it asks. It asks
// only for those that are wanted now, one map's at a time, a few at once, and pauses when they do
// not load. src/docs/map.md, under Drawing the map, has the rules. No log names a picture.
class MapPictures final : public ViewModel {
public:
    struct Timing {
        // How long wanted pictures stay the same before the server is asked.
        std::chrono::milliseconds rest{100};
        // The first pause after a failure. Each next one is twice as long.
        std::chrono::milliseconds retry{2'000};
        std::chrono::milliseconds longestRetry{60'000};
        std::chrono::milliseconds answerLimit{20'000};
    };

    static constexpr const char* userAgent = "Kannu (+https://github.com/kaikille/kannu)";
    static constexpr std::size_t atOnce = 4;
    static constexpr std::size_t maxBytes = 2'000'000;
    static constexpr int maxSide = 1024;

    // settingsFile holds the server's address on a line that begins with "pictures ", with {z},
    // {x} and {y} in it. Without one it is OpenStreetMap's.
    MapPictures(Dispatcher& dispatcher, const std::filesystem::path& folder,
                std::filesystem::path settingsFile, PictureFetcher fetch, PictureDecoder decode,
                Timing timing);
    MapPictures(Dispatcher& dispatcher, const std::filesystem::path& folder,
                std::filesystem::path settingsFile, PictureFetcher fetch, PictureDecoder decode)
        : MapPictures(dispatcher, folder, std::move(settingsFile), std::move(fetch),
                      std::move(decode), Timing()) {}
    ~MapPictures() override;

    // In the order in which they are to come. None once no map is open.
    void want(const std::vector<MapPicture>& pictures);
    // Those that are here, wanted or wanted a short while ago.
    const std::map<MapPicture, std::shared_ptr<const MapImage>>& here() const { return here_; }
    // Whether the server's last answer was no picture, or none came.
    bool isFailing() const { return isFailing_; }
    // Whether the person has read that the server sees which area they look at.
    bool isExplained() const { return isExplained_; }
    void explain();
    // Deletes every picture, for an account that signs out.
    void forget();

    // A wanted picture is here. changed comes with isFailing and isExplained alone.
    Signal<> arrived;

private:
    class Worker;

    void take(const MapPicture& picture, std::shared_ptr<const MapImage> image, int round);
    void setFailing(bool isFailing);
    void makeRoom();
    void keepSettings();

    const std::filesystem::path settingsFile_;
    // As the file has it, empty without one.
    std::string address_;
    bool isExplained_ = false;
    // Shared with the answers, which may still come once the pictures are gone.
    std::shared_ptr<Loop> loop_;
    std::unique_ptr<Worker> worker_;
    std::vector<MapPicture> wanted_;
    std::map<MapPicture, std::shared_ptr<const MapImage>> here_;
    // When each was last wanted, counted in changes of what is wanted.
    std::map<MapPicture, std::uint64_t> wantedAt_;
    std::uint64_t changes_ = 0;
    // Rises with forget, so that a picture on its way is not taken after it.
    int round_ = 0;
    bool isFailing_ = false;
};

}  // namespace kannu::win
