#include "kannu/models/location_map_model.h"

#include <QDateTime>

#include <algorithm>
#include <utility>

#include "background.h"

namespace kannu::models {

namespace {

KannuEnums::StoppedShare stoppedShare(LocationShares::Stopped stopped) {
    switch (stopped) {
    case LocationShares::Stopped::told:
        return KannuEnums::StoppedShare::Told;
    case LocationShares::Stopped::waiting:
        return KannuEnums::StoppedShare::Waiting;
    case LocationShares::Stopped::notKept:
        break;
    }
    return KannuEnums::StoppedShare::NotKept;
}

}  // namespace

QVariant MapPeopleRows::data(const QModelIndex& index, int role) const {
    if (!index.isValid() || index.row() >= rowCount()) return {};
    const MapPerson& person = rows_[static_cast<std::size_t>(index.row())];
    const Position position = person.position.value_or(Position());
    switch (role) {
    case AccountId:
        return QString::fromStdString(person.accountId);
    case Qt::DisplayRole:
    case Name:
        return QString::fromStdString(person.name);
    case IsOwn:
        return person.isOwn;
    case IsSharing:
        return person.isSharing;
    case Until:
        return person.until ? dateTime(*person.until) : QDateTime();
    case HasPosition:
        return person.position.has_value();
    case Latitude:
        return position.latitude;
    case Longitude:
        return position.longitude;
    case Accuracy:
        return int(position.accuracy);
    case Age:
        return qlonglong(person.age);
    case IsSilent:
        return person.isSilent;
    default:
        return {};
    }
}

QHash<int, QByteArray> MapPeopleRows::roleNames() const {
    return {{AccountId, "accountId"}, {Name, "name"},           {IsOwn, "isOwn"},
            {IsSharing, "isSharing"}, {Until, "until"},         {HasPosition, "hasPosition"},
            {Latitude, "latitude"},   {Longitude, "longitude"}, {Accuracy, "accuracy"},
            {Age, "age"},             {IsSilent, "isSilent"}};
}

LocationMapModel::LocationMapModel(Account account, std::string groupId,
                                   std::shared_ptr<ChatService> service,
                                   LocationSharesModel* shares, MapPictures* pictures,
                                   QObject* parent)
    : ViewModel(parent),
      account_(std::move(account)),
      groupId_(std::move(groupId)),
      service_(std::move(service)),
      shares_(shares),
      ground_(pictures) {
    connect(shares, &LocationSharesModel::changed, this, [this](const QString& changed) {
        if (isClosed_) return;
        const bool isTick = changed.isEmpty();
        if (!isTick && changed.toStdString() != groupId_) return;
        if (!isTick || !isLoaded_) readMembers();
        refresh();
    });
    connect(shares, &LocationSharesModel::mapFailed, this, &LocationMapModel::failOnce);
    shares->openMap(groupId_);
    readMembers();
}

LocationMapModel::~LocationMapModel() { close(); }

void LocationMapModel::close() {
    if (std::exchange(isClosed_, true)) return;
    if (shares_) {
        disconnect(shares_, nullptr, this, nullptr);
        shares_->closeMap();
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
    inBackground(
        this,
        [service = service_, account = account_, groupId = groupId_] {
            return service->members(groupId, account);
        },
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
    if (isClosed_ || !shares_ || !isLoaded_) return;
    auto people = mapPeople(members_, shares_->sharers(groupId_), account_.id,
                            QDateTime::currentSecsSinceEpoch());
    std::vector<MapPlace::Coordinate> points;
    for (const auto& person : people)
        if (person.position)
            points.push_back({person.position->latitude, person.position->longitude});
    sharingCount_ = int(std::ranges::count_if(people, &MapPerson::isSharing));
    isOwnSharing_ = std::ranges::any_of(
        people, [](const auto& person) { return person.isOwn && person.isSharing; });
    people_.replace(std::move(people));
    ground_.setPoints(points);
    emit peopleChanged();
}

// Both reads are tried again by themselves, so one that goes on failing says so once.
void LocationMapModel::failOnce(const Error& error) {
    if (!std::exchange(hasFailed_, true)) fail(error);
}

void LocationMapModel::stop() {
    if (isStopping_ || isClosed_ || !shares_) return;
    isStopping_ = true;
    stopped_ = KannuEnums::StoppedShare::None;
    emit stopChanged();
    // Not by the model's own guard alone: the stop itself goes on when the map closes.
    QPointer<LocationMapModel> guard(this);
    shares_->stop(
        groupId_,
        [guard](LocationShares::Stopped stopped) {
            if (!guard) return;
            guard->isStopping_ = false;
            guard->stopped_ = stoppedShare(stopped);
            guard->refresh();
            emit guard->stopChanged();
        },
        [guard](const Error& error) {
            if (!guard) return;
            guard->isStopping_ = false;
            emit guard->stopChanged();
            guard->fail(error);
        });
}

}  // namespace kannu::models
