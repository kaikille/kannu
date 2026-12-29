#include "kannu/win/location_map_model.h"

#include <algorithm>
#include <ctime>
#include <utility>

namespace kannu::win {

LocationMapModel::LocationMapModel(Dispatcher& dispatcher, Account account, std::string groupId,
                                   std::shared_ptr<ChatService> service,
                                   std::shared_ptr<LocationSharesModel> shares,
                                   std::shared_ptr<MapPictures> pictures)
    : ViewModel(dispatcher),
      account_(std::move(account)),
      groupId_(std::move(groupId)),
      service_(std::move(service)),
      shares_(shares),
      ground_(std::move(pictures)) {
    // Posted, since this model may go while the signal is being given.
    groupChanged_ = shares->groupChanged.connect([this, post = poster()](const std::string& id) {
        post([this, id] {
            if (isClosed_ || (!id.empty() && id != groupId_)) return;
            if (!id.empty() || !isLoaded_) readMembers();
            refresh();
        });
    });
    mapFailed_ = shares->mapFailed.connect([this, post = poster()](const Error& error) {
        post([this, error] { failOnce(error); });
    });
    shares->openMap(groupId_);
    readMembers();
}

LocationMapModel::~LocationMapModel() { close(); }

void LocationMapModel::close() {
    if (std::exchange(isClosed_, true)) return;
    if (const auto shares = shares_.lock()) {
        shares->groupChanged.disconnect(groupChanged_);
        shares->mapFailed.disconnect(mapFailed_);
        shares->closeMap();
    }
    ground_.close();
}

void LocationMapModel::readMembers() {
    isReadDue_ = true;
    if (isReading_) return;
    isReading_ = true;
    isReadDue_ = false;
    const auto again = [this] {
        isReading_ = false;
        if (isReadDue_ && !isClosed_) readMembers();
    };
    inBackground([service = service_, account = account_,
                  groupId = groupId_] { return service->members(groupId, account); },
                 [this, again](std::vector<GroupMember> members) {
                     members_ = std::move(members);
                     isLoaded_ = true;
                     refresh();
                     again();
                 },
                 [this, again](const Error& error) {
                     failOnce(error);
                     again();
                 });
}

void LocationMapModel::refresh() {
    const auto shares = shares_.lock();
    if (isClosed_ || !shares || !isLoaded_) return;
    auto people = mapPeople(members_, shares->sharers(groupId_), account_.id,
                            static_cast<std::int64_t>(std::time(nullptr)));
    std::vector<MapPlace::Coordinate> points;
    for (const auto& person : people)
        if (person.position)
            points.push_back({person.position->latitude, person.position->longitude});
    sharingCount_ = static_cast<int>(std::ranges::count_if(people, &MapPerson::isSharing));
    isOwnSharing_ = std::ranges::any_of(
        people, [](const auto& person) { return person.isOwn && person.isSharing; });
    people_.replace(std::move(people));
    ground_.setPoints(points);
    changed();
}

// Both reads are tried again by themselves, so one that goes on failing says so once.
void LocationMapModel::failOnce(const Error& error) {
    if (!isClosed_ && !std::exchange(hasFailed_, true)) fail(error);
}

void LocationMapModel::stop() {
    const auto shares = shares_.lock();
    if (isStopping_ || isClosed_ || !shares) return;
    isStopping_ = true;
    stopped_.reset();
    changed();
    // Posted, so that nothing of this comes once the map is gone.
    shares->stop(
        groupId_,
        [this, post = poster()](LocationShares::Stopped stopped) {
            post([this, stopped] {
                isStopping_ = false;
                stopped_ = stopped;
                refresh();
                changed();
            });
        },
        [this, post = poster()](const Error& error) {
            post([this, error] {
                isStopping_ = false;
                fail(error);
            });
        });
}

}  // namespace kannu::win
