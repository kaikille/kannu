#pragma once

#include <QImage>
#include <QObject>
#include <QSettings>
#include <QString>
#include <QThread>
#include <QtQml/qqmlregistration.h>

#include <chrono>
#include <map>
#include <vector>

#include "kannu/map_place.h"

namespace kannu::models {

// The pictures of the map from OpenStreetMap's own server, kept on this device as it asks. It asks
// only for those that are wanted now, one map's at a time, a few at once, and pauses when they do
// not load. src/docs/map.md, under Drawing the map, has the rules. No log names a picture.
class MapPictures final : public QObject {
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("The app makes it")
    // Whether the server's last answer was no picture, or none came.
    Q_PROPERTY(bool isFailing READ isFailing NOTIFY isFailingChanged)
    // Whether the person has read that the server sees which area they look at.
    Q_PROPERTY(bool isExplained READ isExplained NOTIFY isExplainedChanged)

public:
    struct Timing {
        // How long wanted pictures stay the same before the server is asked.
        std::chrono::milliseconds rest{100};
        // The first pause after a failure. Each next one is twice as long.
        std::chrono::milliseconds retry{2'000};
        std::chrono::milliseconds longestRetry{60'000};
        // How long an answer may bring nothing.
        std::chrono::milliseconds answerLimit{20'000};
    };

    static constexpr const char* userAgent = "Kannu (+https://github.com/kaikille/kannu)";
    static constexpr std::size_t atOnce = 4;
    static constexpr qint64 maxBytes = 2'000'000;
    static constexpr int maxSide = 1024;

    // settingsFile holds the server's address under map/pictures, with {z}, {x} and {y} in it.
    // Without one it is OpenStreetMap's.
    MapPictures(const QString& folder, const QString& settingsFile, Timing timing,
                QObject* parent = nullptr);
    MapPictures(const QString& folder, const QString& settingsFile, QObject* parent = nullptr)
        : MapPictures(folder, settingsFile, Timing(), parent) {}
    ~MapPictures() override;

    // In the order in which they are to come. None once no map is open.
    void want(const std::vector<MapPicture>& pictures);
    // Those that are here, wanted or wanted a short while ago.
    const std::map<MapPicture, QImage>& here() const { return here_; }
    bool isFailing() const { return isFailing_; }
    bool isExplained() const { return isExplained_; }
    Q_INVOKABLE void explain();
    // Deletes every picture, for an account that signs out.
    void forget();

signals:
    // A wanted picture is here.
    void arrived();
    void isFailingChanged();
    void isExplainedChanged();

private:
    class Worker;

    void take(const MapPicture& picture, const QImage& image, int round);
    void setFailing(bool isFailing);
    void makeRoom();

    QSettings settings_;
    bool isExplained_ = false;
    QThread thread_;
    Worker* worker_ = nullptr;
    std::vector<MapPicture> wanted_;
    std::map<MapPicture, QImage> here_;
    // When each was last wanted, counted in changes of what is wanted.
    std::map<MapPicture, std::uint64_t> wantedAt_;
    std::uint64_t changes_ = 0;
    // Rises with forget, so that a picture on its way is not taken after it.
    int round_ = 0;
    bool isFailing_ = false;
};

}  // namespace kannu::models
