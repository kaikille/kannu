#include "kannu/kannu_client.h"

#include <algorithm>
#include <atomic>
#include <cctype>
#include <chrono>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <future>
#include <map>
#include <mutex>
#include <random>
#include <set>
#include <string_view>
#include <thread>
#include <utility>

#include <marmot.h>

#include "kannu/listeners.h"
#include "mapping.h"
#include "open_chat.h"
#include "pause_watch.h"
#include "relay_proof.h"
#include "storage.h"
#include "wipe.h"

namespace kannu {

namespace {

// How long a reader thread waits for the next update before it checks whether to stop.
constexpr std::uint32_t pollMilliseconds = 250;
// Marmot's limits: a chat list window opens with at most 100 rows, a conversation window with
// at most 200.
constexpr std::uint32_t chatListRows = 100;
constexpr std::uint32_t conversationRows = 200;
// Between two looks at what Marmot says of the groups that catch up, and between two at which of
// them it lists, which can be over sooner.
constexpr std::chrono::milliseconds answerPoll{100};
constexpr std::chrono::milliseconds listingPoll{5};
// Longer than this and the account's worker was at something else when it was asked.
constexpr std::chrono::milliseconds workerDelay{500};
// How often to ask Marmot to delete an account that is still there, and the wait between.
constexpr int removalTries = 10;
constexpr std::chrono::milliseconds removalDelay{300};

std::string lastError() {
    char* message = marmot_last_error_message();
    std::string text = message ? message : "";
    marmot_string_free(message);
    return text;
}

void check(MarmotStatus status) {
    if (status != MARMOT_STATUS_OK) throw mapping::error(status, lastError());
}

// A record Marmot C returned, freed with its own function. Every one of them takes NULL.
template <typename T, void (*Free)(T*)>
class Owned {
public:
    Owned() = default;
    ~Owned() { Free(value_); }
    Owned(const Owned&) = delete;
    Owned& operator=(const Owned&) = delete;

    T** out() { return &value_; }
    T* get() const { return value_; }
    T* operator->() const { return value_; }
    T& operator*() const { return *value_; }
    explicit operator bool() const { return value_ != nullptr; }

private:
    T* value_ = nullptr;
};

using OwnedString = Owned<char, marmot_string_free>;
using OwnedDraft = Owned<MarmotSelectedMessageDraft, marmot_selected_message_draft_free>;

// Borrowed C strings for the length of one call.
class CStrings {
public:
    explicit CStrings(const std::vector<std::string>& values) {
        for (const auto& value : values) pointers_.push_back(value.c_str());
    }
    const char* const* data() const { return pointers_.empty() ? nullptr : pointers_.data(); }
    std::uintptr_t size() const { return pointers_.size(); }

private:
    std::vector<const char*> pointers_;
};

std::string randomToken() {
    std::random_device device;
    std::uniform_int_distribution<int> byte(0, 255);
    static constexpr char digits[] = "0123456789abcdef";
    std::string token;
    for (int i = 0; i < 16; ++i) {
        if (i == 4 || i == 6 || i == 8 || i == 10) token += '-';
        const int value = byte(device);
        token += digits[value >> 4];
        token += digits[value & 15];
    }
    return token;
}

std::string trimmed(const std::string& text) {
    auto isSpace = [](unsigned char c) { return std::isspace(c) != 0; };
    auto begin = std::find_if_not(text.begin(), text.end(), isSpace);
    auto end = std::find_if_not(text.rbegin(), text.rend(), isSpace).base();
    return begin < end ? std::string(begin, end) : std::string();
}

// The SecretStore behind Marmot C's callback table. Marmot calls these on its worker threads,
// and an exception must not cross back into it.
struct StoreBox {
    std::shared_ptr<SecretStore> store;
};

template <typename Body>
std::uint32_t guarded(Body&& body) noexcept {
    try {
        return body();
    } catch (...) {
        return MARMOT_SECRET_STORE_STATUS_FAILED;
    }
}

SecretStore& storeOf(void* userData) {
    return *static_cast<StoreBox*>(userData)->store;
}

std::uint32_t hasSecretForLabel(void* userData, const char* label, std::uint8_t* present) {
    return guarded([&] {
        *present = storeOf(userData).hasSecretForLabel(label) ? 1 : 0;
        return MARMOT_SECRET_STORE_STATUS_OK;
    });
}

std::uint32_t hasSecretForAccountId(void* userData, const char* id, std::uint8_t* present) {
    return guarded([&] {
        *present = storeOf(userData).hasSecretForAccountId(id) ? 1 : 0;
        return MARMOT_SECRET_STORE_STATUS_OK;
    });
}

std::uint32_t writeSecret(void* userData, const char* label, const char* id, const char* secret) {
    return guarded([&] {
        storeOf(userData).writeSecret(label, id, secret);
        return MARMOT_SECRET_STORE_STATUS_OK;
    });
}

std::uint32_t loadSecret(void* userData, const char* label, const char* id, char** secret) {
    return guarded([&] {
        auto loaded = storeOf(userData).loadSecret(label, id);
        if (!loaded) return MARMOT_SECRET_STORE_STATUS_NOT_FOUND;
        char* copy = static_cast<char*>(std::malloc(loaded->size() + 1));
        if (copy) std::memcpy(copy, loaded->c_str(), loaded->size() + 1);
        std::fill(loaded->begin(), loaded->end(), '\0');
        if (!copy) return MARMOT_SECRET_STORE_STATUS_FAILED;
        *secret = copy;
        return MARMOT_SECRET_STORE_STATUS_OK;
    });
}

std::uint32_t removeSecret(void* userData, const char* label, const char* id) {
    return guarded([&] {
        storeOf(userData).removeSecret(label, id);
        return MARMOT_SECRET_STORE_STATUS_OK;
    });
}

void freeSecret(void*, char* secret) {
    if (!secret) return;
    wipe(secret, std::strlen(secret));
    std::free(secret);
}

void destroyStore(void* userData) {
    delete static_cast<StoreBox*>(userData);
}

std::string displayName(MarmotClient* client, const std::string& accountId) {
    OwnedString name;
    if (marmot_display_name(client, accountId.c_str(), name.out()) == MARMOT_STATUS_OK && name)
        return name.get();
    OwnedString pseudonym;
    if (marmot_default_profile_pseudonym(client, accountId.c_str(), pseudonym.out()) ==
            MARMOT_STATUS_OK &&
        pseudonym)
        return pseudonym.get();
    return {};
}

// Stored rows of a chat. Marmot's window cannot give the older ones: it holds 200 rows at most, so
// paging it back takes the newest ones away.
MessageHistory::Page storedRows(MarmotClient* client, const std::string& accountRef,
                                const std::string& groupId, const MessageHistory::Span& span) {
    using Kind = MessageHistory::Span::Kind;
    MarmotTimelineMessageQuery query{};
    query.group_id_hex = groupId.c_str();
    query.has_limit = 1;
    query.limit = span.isNearest || span.kind == Kind::last ? 1 : conversationRows;
    if (span.kind == Kind::before) {
        query.has_before = 1;
        query.before = span.position.timelineAt;
        query.before_message_id = span.position.id.c_str();
    } else if (span.kind == Kind::after) {
        query.has_after = 1;
        query.after = span.position.timelineAt;
        query.after_message_id = span.position.id.c_str();
    }
    Owned<MarmotTimelinePage, marmot_timeline_page_free> page;
    check(marmot_timeline_messages(client, accountRef.c_str(), &query, page.out()));
    MessageHistory::Page result;
    result.hasOlder = page->has_more_before;
    std::map<std::string, std::string> names;
    for (std::size_t i = 0; i < page->messages_len; ++i) {
        const std::string sender = mapping::text(page->messages[i].sender);
        if (!names.contains(sender)) names.emplace(sender, displayName(client, sender));
        result.rows.push_back(mapping::row(page->messages[i], names));
    }
    return result;
}

// Whether the account's worker answered at once. What Marmot says of the groups is a copy that the
// worker renews before it answers, and never while it waits for a relay with a message.
bool answersAtOnce(MarmotClient* client, const Account& account) {
    const auto asked = std::chrono::steady_clock::now();
    Owned<MarmotLinkedDeviceList, marmot_linked_device_list_free> devices;
    return marmot_linked_devices(client, account.reference.c_str(), devices.out()) ==
               MARMOT_STATUS_OK &&
           std::chrono::steady_clock::now() - asked < workerDelay;
}

std::set<std::string> connectedRelays(MarmotClient* client, const Account& account) {
    Owned<MarmotRelayLivenessList, marmot_relay_liveness_list_free> relays;
    check(marmot_account_relay_liveness(client, account.reference.c_str(), relays.out()));
    std::set<std::string> connected;
    for (std::size_t i = 0; i < relays->len; ++i)
        if (relays->items[i].status == MARMOT_RELAY_STATUS_CONNECTED)
            connected.insert(mapping::text(relays->items[i].url));
    return connected;
}

// The groups Marmot lists as catching up: a relay of theirs has not answered yet.
std::set<std::string> catchingUp(MarmotClient* client, const Account& account) {
    Owned<MarmotAccountRecoveryStatus, marmot_account_recovery_status_free> recovery;
    check(marmot_account_recovery_status(client, account.reference.c_str(), recovery.out()));
    std::set<std::string> groupIds;
    for (std::size_t i = 0; i < recovery->catching_up_group_ids_hex_len; ++i)
        groupIds.insert(mapping::text(recovery->catching_up_group_ids_hex[i]));
    return groupIds;
}

// What Marmot says now of groups and the relays each has.
RelayProof::Look lookAt(MarmotClient* client, const Account& account,
                        const std::map<std::string, std::set<std::string>>& relaysOf) {
    RelayProof::Look look;
    look.from = uptime();
    look.isRenewed = answersAtOnce(client, account);
    const auto listed = catchingUp(client, account);
    const auto connected = connectedRelays(client, account);
    for (const auto& [groupId, relays] : relaysOf) {
        RelayProof::Group& group = look.groups[groupId];
        group.isListed = listed.contains(groupId);
        group.isConnected =
            std::includes(connected.begin(), connected.end(), relays.begin(), relays.end());
        Owned<MarmotAppGroupMlsState, marmot_app_group_mls_state_free> state;
        if (marmot_group_mls_state(client, account.reference.c_str(), groupId.c_str(),
                                   state.out()) != MARMOT_STATUS_OK)
            continue;
        // It keeps back what others change while a change of this device's own waits for a relay,
        // and the roster stays the one from before.
        group.takesChangesIn = !state->convergence_parked &&
                               state->lifecycle_state == MARMOT_GROUP_LIFECYCLE_STATE_STABLE;
        group.epoch = state->epoch;
    }
    look.to = uptime();
    return look;
}

}  // namespace

// Owns the Marmot C client. Every subscription keeps it alive, so no subscription outlives the
// client it reads from, as Marmot C requires.
struct KannuClient::Runtime {
    // Given up last, once the client is gone.
    std::optional<storage::Lock> lock;
    MarmotClient* client = nullptr;

    std::mutex eventsMutex;
    MarmotEventsSubscription* events = nullptr;
    std::thread eventThread;
    std::atomic<bool> stopping{false};

    const std::shared_ptr<Listeners<GroupEvent>> listeners =
        std::make_shared<Listeners<GroupEvent>>();

    std::mutex logMutex;
    std::function<void(const std::string&)> log;

    std::mutex chatsMutex;
    std::vector<std::shared_ptr<OpenChat>> chats;

    ~Runtime() {
        stopEvents();
        marmot_client_free(client);
    }

    void note(const std::string& line) {
        std::lock_guard guard(logMutex);
        if (log) log(line);
    }

    void readEvents() {
        while (!stopping) {
            Owned<MarmotEvent, marmot_event_free> event;
            const MarmotStatus status =
                marmot_events_subscription_next(events, pollMilliseconds, event.out());
            if (status == MARMOT_STATUS_TIMEOUT) continue;
            if (status != MARMOT_STATUS_OK) return;
            if (!event) continue;
            if (auto line = mapping::logLine(*event)) note(*line);
            if (event->tag == MARMOT_EVENT_PROJECTION_UPDATED)
                follow(event->PROJECTION_UPDATED.update);
            if (auto groupEvent = mapping::groupEvent(*event)) listeners->deliver(*groupEvent);
        }
    }

    std::vector<std::shared_ptr<OpenChat>> chatsOf(const std::string& groupId,
                                                   const std::string& accountId) {
        std::lock_guard guard(chatsMutex);
        auto found = chats;
        std::erase_if(found,
                      [&](const auto& chat) { return !chat->shows(groupId, accountId); });
        return found;
    }

    // Brings the older rows of the open chats up to date. Marmot has stored the change by now.
    void follow(const MarmotRuntimeProjectionUpdate& projection) {
        const MarmotTimelineProjectionUpdate& update = projection.update;
        for (const auto& chat : chatsOf(mapping::text(update.group_id_hex),
                                        mapping::text(projection.account_id_hex))) {
            chat->follow([&](MessageHistory& history, const MessageHistory::Read& read) {
                bool isOther = false;
                for (std::size_t i = 0; i < update.changes_len; ++i) {
                    const MarmotTimelineMessageChange& change = update.changes[i];
                    if (change.tag == MARMOT_TIMELINE_MESSAGE_CHANGE_REMOVE) {
                        isOther |=
                            history.remove(mapping::text(change.REMOVE.message_id_hex), read);
                        continue;
                    }
                    const MarmotTimelineMessageRecord& record = change.UPSERT.message;
                    const std::string sender = mapping::text(record.sender);
                    isOther |= history.update(
                        mapping::row(record, {{sender, displayName(client, sender)}}), read);
                }
                return isOther;
            });
        }
    }

    void stopEvents() {
        std::lock_guard guard(eventsMutex);
        stopping = true;
        if (eventThread.joinable()) eventThread.join();
        marmot_events_subscription_free(events);
        events = nullptr;
    }
};

namespace {

// A thread that reads one Marmot C subscription until it is destroyed or the subscription ends.
class ReaderSubscription final : public Subscription {
public:
    ReaderSubscription(std::shared_ptr<KannuClient::Runtime> runtime,
                       std::function<void(const std::atomic<bool>& stop)> read,
                       std::function<void()> wake, std::function<void()> release)
        : runtime_(std::move(runtime)), wake_(std::move(wake)), release_(std::move(release)) {
        thread_ = std::thread([this, read = std::move(read)] { read(stop_); });
    }

    ~ReaderSubscription() override {
        stop_ = true;
        if (wake_) wake_();
        thread_.join();
        release_();
    }

private:
    std::shared_ptr<KannuClient::Runtime> runtime_;
    std::function<void()> wake_;
    std::function<void()> release_;
    std::atomic<bool> stop_{false};
    std::thread thread_;
};

// Calls next until the reader is stopped, the subscription closes or it fails.
template <typename Snapshot, void (*Free)(Snapshot*), typename Handle>
void readUpdates(Handle* handle,
                 MarmotStatus (*next)(const Handle*, std::uint32_t, Snapshot**),
                 const std::atomic<bool>& stop,
                 const std::function<void(const Snapshot&)>& onUpdate,
                 const ErrorHandler& onError) {
    while (!stop) {
        Owned<Snapshot, Free> snapshot;
        const MarmotStatus status = next(handle, pollMilliseconds, snapshot.out());
        if (status == MARMOT_STATUS_TIMEOUT) continue;
        if (status == MARMOT_STATUS_OK) {
            if (snapshot) onUpdate(*snapshot);
            continue;
        }
        if (status != MARMOT_STATUS_CLOSED && !stop && onError)
            onError(mapping::error(status, lastError()));
        return;
    }
}

}  // namespace

namespace {

// Kannu keeps no account that is signed out, such as one whose sign-in was cancelled.
bool isSignedIn(const MarmotAccountSummary& account) {
    return !account.signed_out && !account.unlinked;
}

using OwnedAccounts = Owned<MarmotAccountSummaryList, marmot_account_summary_list_free>;

storage::AccountFolders accountFolders(const std::filesystem::path& root) {
    try {
        return storage::accountFolders(root);
    } catch (const std::filesystem::filesystem_error& error) {
        throw Error(Error::Code::other,
                    "the accounts in the storage cannot be read: " + error.code().message());
    }
}

MarmotClient* openClient(const Configuration& configuration,
                         const std::shared_ptr<SecretStore>& secretStore) {
    Owned<MarmotDeployment, marmot_deployment_free> deployment;
    check(marmot_deployment_neutral(deployment.out()));
    check(marmot_deployment_set_keychain_service(deployment.get(),
                                                 configuration.keychainService.c_str()));

    MarmotSecretStore store{};
    StoreBox* box = nullptr;
    if (secretStore) {
        box = new StoreBox{secretStore};
        store.user_data = box;
        store.has_secret_for_label = hasSecretForLabel;
        store.has_secret_for_account_id = hasSecretForAccountId;
        store.write_secret = writeSecret;
        store.load_secret = loadSecret;
        store.remove_secret = removeSecret;
        store.free_secret = freeSecret;
        store.destroy = destroyStore;
    }

    // Kannu draws no avatars or attachments yet, so Marmot fetches none: each fetch would show
    // the device's address to a server a group member chose.
    MarmotClientOptions options{};
    options.store = box ? &store : nullptr;
    options.attachment_acquisition_mode = MARMOT_ATTACHMENT_ACQUISITION_MODE_HOST_MANAGED;
    options.disable_public_avatar_acquisition = 1;
    options.relay_policy = configuration.allowsLoopbackRelays ? MARMOT_RELAY_POLICY_ALLOW_LOOPBACK
                                                              : MARMOT_RELAY_POLICY_PUBLIC_ONLY;

    const CStrings relays(configuration.relays);
    MarmotClient* client = nullptr;
    const MarmotStatus status = marmot_client_new_with_configuration(
        configuration.rootPath.c_str(), relays.data(), relays.size(), &options, deployment.get(),
        &client);
    if (status != MARMOT_STATUS_OK) {
        // A constructor that fails never calls destroy: the box is still ours.
        delete box;
        throw mapping::error(status, lastError());
    }
    return client;
}

}  // namespace

KannuClient::KannuClient(Configuration configuration, std::shared_ptr<SecretStore> secretStore,
                         std::function<void(const std::string&)> log)
    : configuration_(std::move(configuration)), runtime_(std::make_shared<Runtime>()) {
    runtime_->log = std::move(log);
    runtime_->lock.emplace(configuration_.rootPath);
    if (runtime_->lock->isBusy())
        throw Error(Error::Code::storageBusy, "another Kannu holds the storage");
    const bool isNew = storage::entries(storage::fromUtf8(configuration_.rootPath)).empty();
    runtime_->client = openClient(configuration_, secretStore);
    try {
        clean(isNew, secretStore);
    } catch (...) {
        // An open storage holds its lock, and the next try would find it busy.
        if (runtime_->client) marmot_client_shutdown_and_close(runtime_->client);
        throw;
    }
}

void KannuClient::clean(bool isNew, const std::shared_ptr<SecretStore>& secretStore) {
    const auto root = storage::fromUtf8(configuration_.rootPath);
    const auto halfMade = accountFolders(root).halfMade;
    for (const auto& id : halfMade) storage::writeSignedOutRecord(root, id);
    OwnedAccounts accounts;
    check(marmot_list_accounts(runtime_->client, accounts.out()));
    bool hasAccount = false;
    bool isEmpty = true;
    for (std::size_t i = 0; accounts && i < accounts->len; ++i) {
        const MarmotAccountSummary& account = accounts->items[i];
        if (isSignedIn(account)) {
            hasAccount = true;
        } else if (marmot_remove_account(runtime_->client, account.label) != MARMOT_STATUS_OK) {
            isEmpty = false;
            runtime_->note("an account that is signed out was not removed: " + lastError());
        }
    }
    for (const auto& id : halfMade) {
        if (!storage::removeRecord(root, id)) continue;
        isEmpty = false;
        runtime_->note("an account that was never whole was not removed");
    }
    if (hasAccount) return;
    refuseUnlistedAccounts();

    bool isErased = isNew;
    if (!isNew && isEmpty && !storage::hasKeyToDelete(root)) {
        check(marmot_client_shutdown_and_close(runtime_->client));
        marmot_client_free(runtime_->client);
        runtime_->client = nullptr;
        const std::size_t left = storage::erase(root);
        isErased = left == 0;
        if (left) runtime_->note(std::to_string(left) + " files of a storage were not deleted");
        runtime_->client = openClient(configuration_, secretStore);
    }
    const storage::SignOutMark mark(configuration_.rootPath);
    if (auto result = mark.read()) {
        result->isRemoved = isErased;
        mark.write(*result);
    }
}

// Throws when the storage holds an account that Marmot does not list. Taken for none, its chats
// would be erased, or another account would be made beside it.
void KannuClient::refuseUnlistedAccounts() const {
    const auto root = storage::fromUtf8(configuration_.rootPath);
    // Before the list, since an account that is being made is listed before it has messages.
    auto folders = accountFolders(root).whole;
    if (folders.empty()) return;
    OwnedAccounts list;
    check(marmot_list_accounts(runtime_->client, list.out()));
    for (std::size_t i = 0; list && i < list->len; ++i) {
        folders.erase(mapping::text(list->items[i].label));
        folders.erase(mapping::text(list->items[i].account_id_hex));
    }
    if (folders.empty()) return;
    // One removed meanwhile is gone by now.
    const auto now = accountFolders(root).whole;
    for (const auto& folder : folders)
        if (now.contains(folder))
            throw Error(Error::Code::other, "the storage holds an account that cannot be read");
}

KannuClient::~KannuClient() {
    try {
        close();
    } catch (...) {
    }
}

void KannuClient::setLog(std::function<void(const std::string&)> log) {
    std::lock_guard lock(runtime_->logMutex);
    runtime_->log = std::move(log);
}

void KannuClient::start() {
    check(marmot_client_start(runtime_->client));
    std::lock_guard lock(runtime_->eventsMutex);
    if (runtime_->eventThread.joinable()) return;
    check(marmot_subscribe_events(runtime_->client, &runtime_->events));
    runtime_->stopping = false;
    runtime_->eventThread = std::thread([runtime = runtime_.get()] { runtime->readEvents(); });
}

void KannuClient::close() {
    runtime_->stopEvents();
    bool closed = false;
    if (marmot_storage_is_closed(runtime_->client, &closed) == MARMOT_STATUS_OK && closed) return;
    check(marmot_client_shutdown_and_close(runtime_->client));
    runtime_->lock.reset();
}

void KannuClient::connectivityRestored() {
    marmot_notify_connectivity_restored(runtime_->client);
}

bool KannuClient::isConnected() {
    Owned<MarmotRelayHealth, marmot_relay_health_free> health;
    check(marmot_relay_health(runtime_->client, health.out()));
    return health->connected > 0;
}

std::set<std::string> KannuClient::catchUp(const std::vector<std::string>& groupIds,
                                           const Account& account) {
    // Marmot calls a connection that went silent connected, and marmot_catch_up_accounts asks no
    // relay. On a new connection, once it is made, Marmot asks for what it missed, and lists a
    // group as catching up until its relays answered.
    std::map<std::string, std::set<std::string>> relaysOf;
    std::map<std::string, std::string> urlOf;
    for (const auto& groupId : groupIds) {
        Owned<MarmotGroupDetails, marmot_group_details_free> details;
        if (marmot_group_details(runtime_->client, account.reference.c_str(), groupId.c_str(),
                                 details.out()) != MARMOT_STATUS_OK) {
            runtime_->note("a group could not be read: " + lastError());
            continue;
        }
        const MarmotAppGroupRecord& group = details->group;
        for (std::size_t i = 0; i < group.relays_len; ++i) {
            const auto relay = mapping::text(group.relays[i]);
            relaysOf[groupId].insert(relay);
            urlOf.emplace(relay, "");
        }
    }
    // The address Marmot calls the relay by, or empty when it makes no new connection to it.
    const auto connect = [&](const std::string& relay) {
        Owned<MarmotRelayLiveness, marmot_relay_liveness_free> liveness;
        if (marmot_reconnect_relay(runtime_->client, account.reference.c_str(), relay.c_str(),
                                   liveness.out()) == MARMOT_STATUS_OK)
            return mapping::text(liveness->url);
        runtime_->note("a group's relay was not connected again: " + lastError());
        return std::string();
    };
    const auto waitToConnect = [] {
        std::this_thread::sleep_for(
            RelayProof::untilConnecting(std::chrono::duration_cast<RelayProof::Time>(
                std::chrono::system_clock::now().time_since_epoch())));
    };
    waitToConnect();
    const auto listedBefore = catchingUp(runtime_->client, account);
    for (auto& [relay, url] : urlOf) url = connect(relay);
    std::set<std::string> asked;
    for (auto each = relaysOf.begin(); each != relaysOf.end();) {
        std::set<std::string> urls;
        for (const auto& relay : each->second) urls.insert(urlOf.at(relay));
        if (urls.contains("")) {
            each = relaysOf.erase(each);
            continue;
        }
        each->second = std::move(urls);
        asked.insert(each->first);
        ++each;
    }
    if (asked.empty()) return {};

    RelayProof proof(asked, listedBefore, uptime());
    bool isSentAgain = false;
    while (true) {
        proof.add(lookAt(runtime_->client, account, relaysOf));
        if (proof.isOver()) return proof.proven();
        // Between two tries at a change of this device's own Marmot waits up to an hour.
        if (proof.isHeldBack() && !std::exchange(isSentAgain, true)) {
            marmot_notify_connectivity_restored(runtime_->client);
            proof.startAgain(uptime());
        }
        if (const auto unlisted = proof.unlisted(); !unlisted.empty()) {
            std::set<std::string> relays;
            for (const auto& groupId : unlisted)
                relays.insert(relaysOf.at(groupId).begin(), relaysOf.at(groupId).end());
            waitToConnect();
            for (const auto& relay : relays) connect(relay);
            proof.connectedAgain(uptime());
        }
        const auto next = std::chrono::steady_clock::now() + answerPoll;
        while (proof.isWaitingForListing() && std::chrono::steady_clock::now() < next) {
            std::this_thread::sleep_for(listingPoll);
            proof.list(catchingUp(runtime_->client, account));
        }
        std::this_thread::sleep_until(next);
    }
}

// Accounts

Account KannuClient::account(const std::string& label, const std::string& id) const {
    MarmotClient* client = runtime_->client;
    Account result{id, label, id, {}};
    OwnedString npub;
    if (marmot_npub(client, id.c_str(), npub.out()) == MARMOT_STATUS_OK && npub)
        result.npub = npub.get();
    result.displayName = displayName(client, id);
    return result;
}

std::vector<Account> KannuClient::accounts() {
    OwnedAccounts list;
    check(marmot_list_accounts(runtime_->client, list.out()));
    std::vector<Account> result;
    for (std::size_t i = 0; list && i < list->len; ++i) {
        const MarmotAccountSummary& summary = list->items[i];
        if (!isSignedIn(summary)) continue;
        result.push_back(
            account(mapping::text(summary.label), mapping::text(summary.account_id_hex)));
    }
    if (result.empty()) refuseUnlistedAccounts();
    return result;
}

Account KannuClient::createAccount() {
    refuseUnlistedAccounts();
    std::set<std::string> existing;
    {
        OwnedAccounts list;
        check(marmot_list_accounts(runtime_->client, list.out()));
        for (std::size_t i = 0; list && i < list->len; ++i)
            existing.insert(mapping::text(list->items[i].account_id_hex));
    }
    const CStrings relays(configuration_.relays);
    const CStrings inbox(configuration_.inboxRelays);
    Owned<MarmotIdentityCreationResult, marmot_identity_creation_result_free> created;
    check(marmot_create_identity_with_profile(runtime_->client, relays.data(), relays.size(),
                                              relays.data(), relays.size(), inbox.data(),
                                              inbox.size(), created.out()));
    const std::string id = mapping::text(created->account.account_id_hex);
    // Marmot joins a second call to one still publishing and answers with that account.
    if (existing.contains(id))
        throw Error(Error::Code::accountAlreadyOnDevice, "an account is already being created");
    // It speaks of another account, and would read as a sign-out of this one that broke off.
    signOutWasRead();
    return account(mapping::text(created->account.label), id);
}

AccountSetupState KannuClient::setupState(const Account& account) {
    MarmotAccountSetupReadiness readiness{};
    check(marmot_account_setup_readiness(runtime_->client, account.reference.c_str(), &readiness));
    return mapping::setupState(readiness);
}

// Signing out

std::string KannuClient::secretKey(const Account& account) {
    OwnedString key;
    check(marmot_reveal_nsec(runtime_->client, account.reference.c_str(), key.out()));
    std::string copy = mapping::text(key.get());
    if (key) wipe(key.get(), std::strlen(key.get()));
    return copy;
}

namespace {

struct Place {
    std::string groupId;
    ChatTitle title;
    // Empty when the group could not be read.
    std::optional<mapping::GroupPlace> place;
};

// True as well when Marmot does not say.
bool isListed(MarmotClient* client, const std::string& accountId) {
    OwnedAccounts list;
    if (marmot_list_accounts(client, list.out()) != MARMOT_STATUS_OK || !list) return true;
    for (std::size_t i = 0; i < list->len; ++i)
        if (mapping::text(list->items[i].account_id_hex) == accountId) return true;
    return false;
}

// Takes an account off this device. Marmot closes the account's files and then moves its folder
// away, once. Windows refuses that while a file in it is open, and a task of Marmot's own, such as
// the one that fetches the block list, may have opened the account's storage again in between.
// Each new try closes it first.
void removeAccount(MarmotClient* client, const std::string& accountId) {
    for (int tries = 1;; ++tries) {
        const MarmotStatus status = marmot_remove_account(client, accountId.c_str());
        if (status == MARMOT_STATUS_OK) return;
        const Error error = mapping::error(status, lastError());
        if (tries == removalTries || !isListed(client, accountId)) throw error;
        std::this_thread::sleep_for(removalDelay);
    }
}

// Every group the account is in.
std::vector<Place> places(KannuClient::Runtime& runtime, const Account& account) {
    Owned<MarmotPresentedChatListSnapshot, marmot_presented_chat_list_snapshot_free> list;
    check(marmot_presented_chat_list(runtime.client, account.reference.c_str(), 1, list.out()));
    std::vector<Place> result;
    for (std::size_t i = 0; list && i < list->rows_len; ++i) {
        const MarmotPresentedChatRow& chat = list->rows[i];
        if (chat.row.self_membership != MARMOT_SELF_MEMBERSHIP_MEMBER) continue;
        Place found{mapping::text(chat.row.group_id_hex),
                    mapping::title(chat.presentation.title), std::nullopt};
        Owned<MarmotGroupDetails, marmot_group_details_free> details;
        if (marmot_group_details(runtime.client, account.reference.c_str(),
                                 found.groupId.c_str(), details.out()) == MARMOT_STATUS_OK &&
            details)
            found.place = mapping::place(*details);
        else
            runtime.note("a group's members could not be read: " + lastError());
        result.push_back(std::move(found));
    }
    return result;
}

}  // namespace

OnlyAdminChats KannuClient::onlyAdminChats(const Account& account) {
    OnlyAdminChats result;
    for (auto& chat : places(*runtime_, account)) {
        if (!chat.place)
            result.isComplete = false;
        else if (chat.place->isOnlyAdmin)
            result.titles.push_back(std::move(chat.title));
    }
    return result;
}

SignOutResult KannuClient::signOut(const Account& account,
                                   const std::function<void()>& leaveRooms,
                                   const std::function<bool()>& endShares) {
    const storage::SignOutMark mark(configuration_.rootPath);
    if (!mark.write(SignOutResult::interrupted()))
        throw Error(Error::Code::other, "signing out was not begun, since the storage's folder "
                                        "takes no file. Is the disk full?");
    std::future<bool> ending;
    if (endShares) ending = std::async(std::launch::async, endShares);
    try {
        if (leaveRooms) leaveRooms();
    } catch (const std::exception& error) {
        runtime_->note(std::string("a room was not left: ") + error.what());
    }
    bool isSharingUntold = false;
    try {
        isSharingUntold = ending.valid() && !ending.get();
    } catch (const std::exception& error) {
        isSharingUntold = true;
        runtime_->note(std::string("the location shares were not ended: ") + error.what());
    }

    std::map<std::string, mapping::GroupPlace> before;
    try {
        for (const auto& chat : places(*runtime_, account))
            if (chat.place) before.emplace(chat.groupId, *chat.place);
    } catch (const Error& error) {
        runtime_->note(std::string("the groups could not be read: ") + error.what());
    }

    Owned<MarmotWipeOutcome, marmot_wipe_outcome_free> outcome;
    const MarmotStatus status =
        marmot_sign_out_and_wipe(runtime_->client, account.reference.c_str(), outcome.out());
    if (status != MARMOT_STATUS_OK || !outcome) {
        const Error error = mapping::error(status, lastError());
        runtime_->note(std::string("signing out failed: ") + error.what());
        bool isListed = false;
        try {
            for (const auto& each : accounts()) isListed = isListed || each.id == account.id;
        } catch (const Error&) {
        }
        if (!isListed) return SignOutResult::interrupted();
        mark.clear();
        throw error;
    }
    for (std::size_t i = 0; i < outcome->group_leave_failures_len; ++i)
        runtime_->note("a group was not left: " +
                       mapping::text(outcome->group_leave_failures[i].reason));
    for (std::size_t i = 0; i < outcome->key_package_failures_len; ++i)
        runtime_->note("a KeyPackage was not deleted: " +
                       mapping::text(outcome->key_package_failures[i].reason));
    SignOutResult result = mapping::signOut(*outcome, before);
    result.isSharingUntold = isSharingUntold;
    if (!result.isRemoved) {
        runtime_->note("not everything was deleted: " +
                       mapping::text(outcome->local_cleanup.reason));
        if (isListed(runtime_->client, account.id)) {
            try {
                removeAccount(runtime_->client, account.id);
                result.isRemoved = true;
            } catch (const Error& error) {
                runtime_->note(std::string("the account was not deleted: ") + error.what());
            }
        }
    }
    if (!mark.write(result)) runtime_->note("the mark of a sign-out was not written");
    return result;
}

std::optional<SignOutResult> KannuClient::unreadSignOut() {
    return storage::SignOutMark(configuration_.rootPath).read();
}

void KannuClient::signOutWasRead() {
    storage::SignOutMark(configuration_.rootPath).clear();
}

// Signing in with an existing key

namespace {

using OwnedSnapshot = Owned<MarmotOnboardingSnapshot, marmot_onboarding_snapshot_free>;

// NIP-19's bech32 form of a 32-byte secret key, checksum included. Marmot C answers a malformed
// nsec with its generic runtime status, so Kannu checks the form itself.
bool isSecretKey(const std::string& key) {
    static constexpr std::string_view charset = "qpzry9x8gf2tvdw0s3jn54khce6mua7l";
    static constexpr std::string_view prefix = "nsec1";
    // 32 bytes are 52 groups of five bits, and the checksum six more.
    if (!key.starts_with(prefix) || key.size() != prefix.size() + 52 + 6) return false;
    std::vector<std::uint8_t> values;
    for (char c : std::string_view("nsec")) values.push_back(static_cast<std::uint8_t>(c) >> 5);
    values.push_back(0);
    for (char c : std::string_view("nsec")) values.push_back(static_cast<std::uint8_t>(c) & 31);
    for (char c : std::string_view(key).substr(prefix.size())) {
        const auto at = charset.find(c);
        if (at == std::string_view::npos) return false;
        values.push_back(static_cast<std::uint8_t>(at));
    }
    static constexpr std::uint32_t generator[] = {0x3b6a57b2, 0x26508e6d, 0x1ea119fa,
                                                  0x3d4233dd, 0x2a1462b3};
    std::uint32_t check = 1;
    for (auto value : values) {
        const std::uint32_t top = check >> 25;
        check = ((check & 0x1ffffff) << 5) ^ value;
        for (int i = 0; i < 5; ++i)
            if ((top >> i) & 1) check ^= generator[i];
    }
    // The last data group carries four padding bits, which must be zero.
    const std::uint8_t lastDataGroup = values[values.size() - 7];
    return check == 1 && (lastDataGroup & 0x0f) == 0;
}

SignInProgress signedIn(const OwnedSnapshot& snapshot) {
    if (!snapshot) throw Error(Error::Code::other, "Marmot C returned no sign-in snapshot");
    return mapping::signIn(*snapshot);
}

}  // namespace

void KannuClient::checkOtherKey(const std::string& key, const Account& account) {
    struct Wiped {
        std::string text;
        ~Wiped() { wipe(text.data(), text.size()); }
    };
    const Wiped other{trimmed(key)};
    if (!isSecretKey(other.text)) throw Error(Error::Code::invalidSecretKey, "not an nsec");
    const Wiped own{secretKey(account)};
    if (own.text == other.text)
        throw Error(Error::Code::accountAlreadyOnDevice, "the account's own key");
}

SignInProgress KannuClient::beginSignIn(const std::string& secretKey) {
    std::string key = trimmed(secretKey);
    // Marmot would take an npub too and open a read-only account.
    if (!isSecretKey(key)) {
        wipe(key.data(), key.size());
        throw Error(Error::Code::invalidSecretKey, "not an nsec");
    }
    try {
        refuseUnlistedAccounts();
    } catch (...) {
        wipe(key.data(), key.size());
        throw;
    }
    const CStrings relays(configuration_.relays);
    const CStrings discovery(configuration_.discoveryRelays);
    const CStrings inbox(configuration_.inboxRelays);
    OwnedSnapshot snapshot;
    const MarmotStatus status = marmot_begin_onboarding_with_options(
        runtime_->client, key.c_str(), relays.data(), relays.size(), discovery.data(),
        discovery.size(), inbox.data(), inbox.size(), 0, snapshot.out());
    wipe(key.data(), key.size());
    if (status == MARMOT_STATUS_INVALID_IDENTITY)
        throw Error(Error::Code::invalidSecretKey, lastError());
    check(status);
    signOutWasRead();
    return signedIn(snapshot);
}

std::optional<SignInProgress> KannuClient::pendingSignIn(const std::string& accountId) {
    OwnedSnapshot snapshot;
    check(marmot_onboarding_snapshot(runtime_->client, accountId.c_str(), snapshot.out()));
    if (!snapshot || snapshot->ready) return std::nullopt;
    return mapping::signIn(*snapshot);
}

std::unique_ptr<Subscription> KannuClient::signInUpdates(
    const std::string& accountId, std::function<void(SignInProgress)> onUpdate,
    ErrorHandler onError) {
    MarmotOnboardingSubscription* subscription = nullptr;
    check(marmot_subscribe_onboarding(runtime_->client, accountId.c_str(), &subscription));
    auto deliver = [onUpdate = std::move(onUpdate)](const MarmotOnboardingSnapshot& snapshot) {
        onUpdate(mapping::signIn(snapshot));
    };
    return std::make_unique<ReaderSubscription>(
        runtime_,
        [subscription, deliver, onError = std::move(onError)](const std::atomic<bool>& stop) {
            OwnedSnapshot first;
            if (marmot_onboarding_subscription_snapshot(subscription, first.out()) ==
                    MARMOT_STATUS_OK &&
                first)
                deliver(*first);
            readUpdates<MarmotOnboardingSnapshot, marmot_onboarding_snapshot_free>(
                subscription, marmot_onboarding_subscription_next, stop, deliver, onError);
        },
        nullptr, [subscription] { marmot_onboarding_subscription_free(subscription); });
}

SignInProgress KannuClient::continueSignIn(const std::string& accountId) {
    OwnedSnapshot snapshot;
    check(marmot_run_onboarding(runtime_->client, accountId.c_str(), snapshot.out()));
    return signedIn(snapshot);
}

SignInProgress KannuClient::performSignIn(const SignInCommand& command,
                                          const SignInProgress& progress) {
    MarmotClient* client = runtime_->client;
    const char* account = progress.accountId.c_str();
    const auto step = static_cast<std::uint32_t>(mapping::marmotStep(command.step));
    const char* epoch = progress.recoveryEpoch ? progress.recoveryEpoch->c_str() : nullptr;
    OwnedSnapshot snapshot;
    using Kind = SignInCommand::Kind;
    switch (command.kind) {
    case Kind::retry:
        check(marmot_retry_onboarding_step(client, account, step, snapshot.out()));
        break;
    case Kind::continueWithout:
        check(marmot_continue_onboarding_without(client, account, step, snapshot.out()));
        break;
    case Kind::useRecommendedRelays:
        check(marmot_propose_onboarding_recommended_relays(client, account, step,
                                                           snapshot.out()));
        break;
    case Kind::discardProposal:
        check(marmot_cancel_onboarding_repair(client, account, snapshot.out()));
        break;
    // An attempt Marmot recovered accepts approvals only with its epoch.
    case Kind::approveProposal:
        check(epoch ? marmot_approve_onboarding_repair_in_epoch(client, account,
                                                                progress.revision, epoch,
                                                                snapshot.out())
                    : marmot_approve_onboarding_repair(client, account, progress.revision,
                                                       snapshot.out()));
        break;
    case Kind::acknowledgeDeviceNotice:
        check(epoch ? marmot_acknowledge_onboarding_single_device_in_epoch(
                          client, account, progress.revision, epoch, snapshot.out())
                    : marmot_acknowledge_onboarding_single_device(client, account,
                                                                  progress.revision,
                                                                  snapshot.out()));
        break;
    }
    return signedIn(snapshot);
}

void KannuClient::cancelSignIn(const std::string& accountId) {
    check(marmot_cancel_onboarding(runtime_->client, accountId.c_str()));
    // Cancelling only signs the key out. Nothing of a key the user backed out of should stay
    // on the device.
    removeAccount(runtime_->client, accountId);
}

// Groups

Member KannuClient::resolveMember(const std::string& reference) {
    const std::string text = trimmed(reference);
    Owned<MarmotMemberRef, marmot_member_ref_free> member;
    if (text.empty() ||
        marmot_normalize_member_ref(runtime_->client, text.c_str(), member.out()) !=
            MARMOT_STATUS_OK ||
        !member)
        throw Error(Error::Code::invalidMemberReference, "not a member reference");
    return {mapping::text(member->account_id_hex), mapping::text(member->npub)};
}

GroupCreation KannuClient::createGroup(const std::string& name, const std::vector<Member>& members,
                                       const Account& account) {
    std::vector<std::string> ids;
    for (const auto& member : members) ids.push_back(member.id);
    const CStrings refs(ids);
    Owned<MarmotGroupCreationResult, marmot_group_creation_free> created;
    check(marmot_create_group(runtime_->client, account.reference.c_str(), name.c_str(),
                              refs.data(), refs.size(), nullptr, created.out()));
    GroupCreation result;
    result.groupId = mapping::optionalText(created->group_id_hex);
    for (std::size_t i = 0; i < created->member_outcomes_len; ++i)
        result.outcomes.push_back(mapping::outcome(created->member_outcomes[i]));
    if (result.groupId) countUnread(*result.groupId, account);
    return result;
}

std::vector<MemberOutcome> KannuClient::invite(const std::vector<Member>& members,
                                               const std::string& groupId,
                                               const Account& account) {
    std::vector<std::string> ids;
    for (const auto& member : members) ids.push_back(member.id);
    const CStrings refs(ids);
    Owned<MarmotInviteMembersResult, marmot_invite_members_free> invited;
    check(marmot_invite_members(runtime_->client, account.reference.c_str(), groupId.c_str(),
                                refs.data(), refs.size(), invited.out()));
    std::vector<MemberOutcome> result;
    for (std::size_t i = 0; i < invited->member_outcomes_len; ++i)
        result.push_back(mapping::outcome(invited->member_outcomes[i]));
    return result;
}

void KannuClient::acceptInvitation(const std::string& groupId, const Account& account) {
    Owned<MarmotAppGroupRecord, marmot_app_group_record_free> group;
    check(marmot_accept_group_invite(runtime_->client, account.reference.c_str(), groupId.c_str(),
                                     group.out()));
    countUnread(groupId, account);
}

// Marmot counts nothing as unread in a chat before it knows where to begin.
void KannuClient::countUnread(const std::string& groupId, const Account& account) {
    Owned<MarmotChatListRow, marmot_chat_list_row_free> row;
    if (marmot_initialize_chat_read_state(runtime_->client, account.reference.c_str(),
                                          groupId.c_str(), row.out()) != MARMOT_STATUS_OK)
        runtime_->note("a chat's unread messages are not counted yet: " + lastError());
}

void KannuClient::declineInvitation(const std::string& groupId, const Account& account) {
    Owned<MarmotGroupInviteDeclineResult, marmot_group_invite_decline_result_free> declined;
    check(marmot_decline_group_invite(runtime_->client, account.reference.c_str(), groupId.c_str(),
                                      declined.out()));
}

std::vector<GroupMember> KannuClient::members(const std::string& groupId, const Account& account) {
    Owned<MarmotAppGroupMemberRecordList, marmot_app_group_member_record_list_free> records;
    check(marmot_group_members(runtime_->client, account.reference.c_str(), groupId.c_str(),
                               records.out()));
    std::vector<GroupMember> result;
    for (std::size_t i = 0; records && i < records->len; ++i) {
        const std::string id = mapping::text(records->items[i].member_id_hex);
        result.push_back({id, this->account({}, id).displayName});
    }
    return result;
}

GroupRoster KannuClient::roster(const std::string& groupId, const Account& account) {
    Owned<MarmotGroupRoster, marmot_group_roster_free> roster;
    check(marmot_group_roster(runtime_->client, account.reference.c_str(), groupId.c_str(),
                              roster.out()));
    Owned<MarmotGroupDetails, marmot_group_details_free> details;
    check(marmot_group_details(runtime_->client, account.reference.c_str(), groupId.c_str(),
                               details.out()));
    return mapping::roster(*roster, details->group);
}

// Chat list and chat

std::unique_ptr<Subscription> KannuClient::chats(const Account& account,
                                                 std::function<void(std::vector<Chat>)> onUpdate,
                                                 ErrorHandler onError) {
    MarmotChatListWindowSubscription* window = nullptr;
    const std::uint32_t rows = chatListRows;
    check(marmot_open_chat_list_window(runtime_->client, account.reference.c_str(),
                                       MARMOT_CHAT_LIST_VIEW_CHATS, &rows, &window));
    auto deliver = [onUpdate = std::move(onUpdate), ownId = account.id](
                       const MarmotChatListWindowSnapshot& snapshot) {
        onUpdate(mapping::chats(snapshot, ownId));
    };
    return std::make_unique<ReaderSubscription>(
        runtime_,
        [window, deliver, onError = std::move(onError)](const std::atomic<bool>& stop) {
            Owned<MarmotChatListWindowSnapshot, marmot_chat_list_window_snapshot_free> first;
            if (marmot_chat_list_window_subscription_snapshot(window, first.out()) ==
                    MARMOT_STATUS_OK &&
                first)
                deliver(*first);
            readUpdates<MarmotChatListWindowSnapshot, marmot_chat_list_window_snapshot_free>(
                window, marmot_chat_list_window_subscription_next, stop, deliver, onError);
        },
        nullptr, [window] { marmot_chat_list_window_subscription_free(window); });
}

std::unique_ptr<Subscription> KannuClient::conversation(const std::string& groupId,
                                                        const Account& account,
                                                        std::function<void(Conversation)> onUpdate,
                                                        ErrorHandler onError) {
    MarmotConversationWindowSubscription* window = nullptr;
    const std::uint32_t rows = conversationRows;
    check(marmot_open_conversation_window(runtime_->client, account.reference.c_str(),
                                          groupId.c_str(), MARMOT_CONVERSATION_OPEN_MODE_LATEST,
                                          nullptr, &rows, 0, &window));
    const auto chat = std::make_shared<OpenChat>(
        groupId, account.id,
        [client = runtime_->client, reference = account.reference,
         groupId](const MessageHistory::Span& span) {
            return storedRows(client, reference, groupId, span);
        },
        std::move(onUpdate));
    {
        std::lock_guard lock(runtime_->chatsMutex);
        runtime_->chats.push_back(chat);
    }
    auto deliver = [chat](const MarmotConversationWindowSnapshot& snapshot) {
        chat->windowMoved(mapping::conversation(snapshot), mapping::rows(snapshot),
                          snapshot.has_more_before);
    };
    return std::make_unique<ReaderSubscription>(
        runtime_,
        [window, deliver, onError = std::move(onError)](const std::atomic<bool>& stop) {
            Owned<MarmotConversationWindowSnapshot, marmot_conversation_window_snapshot_free> first;
            if (marmot_conversation_window_subscription_snapshot(window, first.out()) ==
                    MARMOT_STATUS_OK &&
                first)
                deliver(*first);
            readUpdates<MarmotConversationWindowSnapshot, marmot_conversation_window_snapshot_free>(
                window, marmot_conversation_window_subscription_next, stop, deliver, onError);
        },
        [window] { marmot_conversation_window_subscription_cancel(window); },
        [window, chat, runtime = runtime_.get()] {
            marmot_conversation_window_subscription_free(window);
            chat->close();
            std::lock_guard lock(runtime->chatsMutex);
            std::erase(runtime->chats, chat);
        });
}

std::optional<int> KannuClient::loadOlder(const std::string& groupId, const Account& account) {
    std::optional<int> found;
    for (const auto& chat : runtime_->chatsOf(groupId, account.id)) found = chat->loadOlder();
    return found;
}

void KannuClient::sendText(const std::string& text, const std::string& groupId,
                           const Account& account) {
    // Marmot records the message before any relay answers and shows it in the open conversation
    // as pending, so the chat view needs no copy of its own.
    const std::string token = randomToken();
    Owned<MarmotLocalSendAcceptance, marmot_local_send_acceptance_free> accepted;
    check(marmot_send_text_with_client_token(runtime_->client, account.reference.c_str(),
                                             groupId.c_str(), text.c_str(), token.c_str(),
                                             accepted.out()));
}

bool KannuClient::discardFailedSend(const std::string& messageId, const std::string& groupId,
                                    const Account& account) {
    Owned<MarmotDiscardFailedSendResult, marmot_discard_failed_send_result_free> result;
    check(marmot_discard_failed_send(runtime_->client, account.reference.c_str(), groupId.c_str(),
                                     messageId.c_str(), result.out()));
    if (result->outcome == MARMOT_DISCARD_FAILED_SEND_OUTCOME_STILL_SENDING)
        throw Error(Error::Code::notReady, "Marmot may still publish the message");
    return result->outcome == MARMOT_DISCARD_FAILED_SEND_OUTCOME_DISCARDED;
}

std::string KannuClient::draft(const std::string& groupId, const Account& account) {
    OwnedDraft stored;
    check(marmot_selected_message_draft(runtime_->client, account.reference.c_str(),
                                        groupId.c_str(), stored.out()));
    return stored->draft ? stored->draft->content : "";
}

void KannuClient::saveDraft(const std::string& text, const std::string& groupId,
                            const Account& account) {
    OwnedDraft stored;
    check(marmot_selected_message_draft(runtime_->client, account.reference.c_str(),
                                        groupId.c_str(), stored.out()));
    OwnedDraft saved;
    if (text.find_first_not_of(" \t\n\r\f\v") == std::string::npos) {
        if (!stored->draft) return;
        check(marmot_clear_message_draft_if_revision(runtime_->client, account.reference.c_str(),
                                                     stored->revision, saved.out()));
    } else if (!stored->draft || text != stored->draft->content) {
        check(marmot_save_message_draft_if_revision(runtime_->client, account.reference.c_str(),
                                                    stored->revision, text.c_str(), nullptr,
                                                    nullptr, 0, saved.out()));
    }
}

void KannuClient::markRead(const std::string& messageId, const std::string& groupId,
                           const Account& account) {
    Owned<MarmotChatListRow, marmot_chat_list_row_free> row;
    check(marmot_mark_timeline_message_read(runtime_->client, account.reference.c_str(),
                                            groupId.c_str(), messageId.c_str(), row.out()));
}

// Group events

bool KannuClient::sendGroupEvent(std::uint64_t kind, const std::string& content,
                                 const std::vector<std::vector<std::string>>& tags,
                                 const std::string& groupId, const Account& account) {
    std::vector<CStrings> values;
    values.reserve(tags.size());
    std::vector<MarmotStringArray> rows;
    for (const auto& tag : tags) {
        values.emplace_back(tag);
        rows.push_back({values.back().data(), values.back().size()});
    }
    Owned<MarmotSendSummary, marmot_send_summary_free> summary;
    check(marmot_send_custom_event(runtime_->client, account.reference.c_str(), groupId.c_str(),
                                   kind, rows.empty() ? nullptr : rows.data(), rows.size(),
                                   content.c_str(), summary.out()));
    static constexpr const char* dispositions[] = {"published", "acceptedPending",
                                                   "completionUnknown"};
    const auto disposition = static_cast<std::size_t>(summary->accept_disposition);
    runtime_->note("Marmot took " + std::to_string(kind) + ": " +
                   (disposition < 3 ? dispositions[disposition] : "unknown") + ", published " +
                   std::to_string(summary->published));
    return summary->accept_disposition == MARMOT_SEND_ACCEPT_DISPOSITION_PUBLISHED;
}

std::unique_ptr<Subscription> KannuClient::groupEvents(
    std::function<void(const GroupEvent&)> onEvent) {
    return runtime_->listeners->add(std::move(onEvent));
}

std::vector<StoredGroupEvent> KannuClient::storedGroupEvents(
    const std::string& groupId, const std::vector<std::uint64_t>& kinds, const Account& account) {
    Owned<MarmotAppMessageRecordList, marmot_app_message_record_list_free> records;
    check(marmot_messages(runtime_->client, account.reference.c_str(), groupId.c_str(), 0, 0,
                          kinds.data(), kinds.size(), records.out()));
    return records ? mapping::storedGroupEvents(*records) : std::vector<StoredGroupEvent>();
}

}  // namespace kannu
