#pragma once

#include <QTimer>
#include <QVariantMap>

#include <chrono>
#include <functional>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <vector>

#include "kannu/location_sharing.h"
#include "kannu/models/view_model.h"

namespace kannu::models {

// Who shares their location with the account's groups, for as long as it is signed in, and the one
// map that is open. This device starts no share: a computer stands where it stands.
class LocationSharesModel final : public ViewModel {
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("The session makes it")
    // How many members share now, by the id of each group that was followed. A group where nobody
    // does is not there.
    Q_PROPERTY(QVariantMap counts READ counts NOTIFY countsChanged)

public:
    // interval is how often it looks at what only time changes and tries again what failed.
    explicit LocationSharesModel(LocationSharing::Make make,
                                 std::chrono::milliseconds interval = std::chrono::seconds(10),
                                 QObject* parent = nullptr);
    // Leaves what is under way to the thread pool, as it can wait for a relay.
    ~LocationSharesModel() override;

    QVariantMap counts() const { return counts_; }
    // Counts who shares with the group from here on.
    Q_INVOKABLE void follow(const QString& groupId);

    std::vector<LocationShares::Sharer> sharers(const std::string& groupId) const;
    // In place of the map that was open before.
    void openMap(const std::string& groupId);
    void closeMap();
    void stop(const std::string& groupId, std::function<void(LocationShares::Stopped)> done,
              std::function<void(const Error&)> failed);
    // Goes on with a stop that a relay did not hear of, which it also does by itself, at every
    // sixth look.
    void resume();

    // For the thread that does the work: each blocks.
    // Before the invitation to the group is accepted.
    std::function<void(const std::string& groupId)> endingBeforeAccepting() const;
    // Ends every share before the account signs out. False when some group was not told.
    std::function<bool()> endingAll() const;
    // Waits for what is under way, for an app that closes. Nothing here does anything after it.
    std::function<void()> closing();

signals:
    void countsChanged();
    // Something changed in the group, or for an empty id only time went by.
    void changed(const QString& groupId);
    // The map could not be opened. It is tried again by itself.
    void mapFailed(const kannu::Error& error);

private:
    void tick();
    void read(const std::string& groupId);
    void runMap();
    void refresh();

    std::shared_ptr<LocationSharing> sharing_;
    QTimer timer_;
    std::set<std::string> followed_;
    // Those that no read has worked for yet.
    std::set<std::string> unread_;
    std::set<std::string> isReading_;
    // While the shares cannot be made: the ticks until the next try, and between the last two.
    int ticksToTry_ = 1;
    int triesWait_ = 1;
    int ticksSinceResume_ = 0;
    bool isResuming_ = false;
    std::optional<std::string> wantedMap_;
    // What the last call that worked left open, one call at a time.
    std::optional<std::string> openMap_;
    bool isMapRunning_ = false;
    QVariantMap counts_;
};

}  // namespace kannu::models
