// kannu-member: one member of a group, driven by lines of JSON, for the web version's tests, where a
// browser member meets the apps' own library. It uses the app's KannuClient with keys kept in
// memory, and opens no window, microphone or keyring.
//
// kannu-member <folder> <relay>. Each line of the input is {"id": 1, "do": "invite", ...} and each
// gets one line back, {"id": 1, "ok": ...} or {"id": 1, "error": "..."}, in order. The folder holds
// the account's storage and is the caller's to remove. What Kannu has no call for, such as making an
// admin, Marmot C does on the same storage while the KannuClient is closed. The voice room runs with
// the app's rules and call engine, on this machine's loopback address alone, with the engine's hum in
// place of the microphone.

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <functional>
#include <iostream>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <stdexcept>
#include <string>
#include <thread>
#include <vector>

#include "json.h"
#include "kannu/kannu_client.h"
#include "kannu/voice_room.h"
#include "kannu/webrtc_call_engine.h"
#include "marmot_client.h"
#include "memory_secret_store.h"
#include "nsec.h"
#include "relay_test_support.h"

namespace kannu {
namespace {

using test::waitUntil;

std::string listed(const std::vector<std::string>& values) {
    std::string text = "[";
    for (const auto& value : values) text += (text.size() > 1 ? "," : "") + value;
    return text + "]";
}

std::string said(bool value) { return value ? "true" : "false"; }

class Request {
public:
    explicit Request(const std::string& line) : value_(json::parse(line)) {
        if (!value_ || !value_->object()) throw std::runtime_error("no request");
    }
    std::string text(const std::string& key) const {
        const auto found = maybe(key);
        if (!found) throw std::runtime_error("the request has no " + key);
        return *found;
    }
    std::optional<std::string> maybe(const std::string& key) const {
        const auto* found = value_->member(key);
        return found && found->string() ? std::optional(*found->string()) : std::nullopt;
    }
    std::uint64_t number(const std::string& key) const {
        const auto* found = value_->member(key);
        if (!found || !found->number()) throw std::runtime_error("the request has no " + key);
        return static_cast<std::uint64_t>(*found->number());
    }
    bool isSet(const std::string& key) const {
        const auto* found = value_->member(key);
        return found && found->boolean() && *found->boolean();
    }
    std::vector<std::vector<std::string>> tags() const {
        std::vector<std::vector<std::string>> tags;
        const auto* list = value_->member("tags");
        if (!list || !list->array()) return tags;
        for (const auto& tag : *list->array()) {
            tags.emplace_back();
            for (const auto& part : *tag.array()) tags.back().push_back(*part.string());
        }
        return tags;
    }

private:
    std::optional<json::Value> value_;
};

class MemberPeer {
public:
    MemberPeer(const std::string& folder, const std::string& relay) {
        configuration_.rootPath = Configuration::canonicalPath(folder);
        configuration_.relays = {relay};
        configuration_.inboxRelays = configuration_.relays;
        configuration_.discoveryRelays = configuration_.relays;
        configuration_.allowsLoopbackRelays = Configuration::isOnThisDevice(relay);
        open();
    }

    std::string perform(const Request& request) {
        static const std::map<std::string, std::string (MemberPeer::*)(const Request&)> commands = {
            {"start", &MemberPeer::start},
            {"create", &MemberPeer::create},
            {"invite", &MemberPeer::invite},
            {"invitations", &MemberPeer::invitations},
            {"accept", &MemberPeer::accept},
            {"send", &MemberPeer::send},
            {"event", &MemberPeer::sendEvent},
            {"events", &MemberPeer::events},
            {"roster", &MemberPeer::roster},
            {"names", &MemberPeer::names},
            {"remove", &MemberPeer::remove},
            {"promote", &MemberPeer::promote},
            {"rename", &MemberPeer::rename},
            {"self-update", &MemberPeer::selfUpdate},
            {"activation", &MemberPeer::activation},
            {"enable-devices", &MemberPeer::enableDevices},
            {"restart", &MemberPeer::restart},
            {"link-open", &MemberPeer::linkOpen},
            {"link-start", &MemberPeer::linkStart},
            {"link-step", &MemberPeer::linkStep},
            {"link-remove", &MemberPeer::linkRemove},
            {"link-close", &MemberPeer::linkClose},
            {"room-join", &MemberPeer::roomJoin},
            {"room-choose", &MemberPeer::roomChoose},
            {"room-leave", &MemberPeer::roomLeave},
            {"room-hear", &MemberPeer::roomHear},
            {"room", &MemberPeer::room},
        };
        const auto found = commands.find(request.text("do"));
        if (found == commands.end()) throw std::runtime_error("no such command");
        return (this->*found->second)(request);
    }

    void close() {
        voiceRoom_.reset();
        engine_.reset();
        chats_.reset();
        feed_.reset();
        client_.reset();
    }

private:
    void open() {
        client_ = std::make_shared<KannuClient>(
            configuration_, secrets_, [this](const std::string& line) { log(line); });
        feed_ = client_->groupEvents([this](const GroupEvent& event) {
            const auto* message = std::get_if<GroupMessage>(&event.payload);
            if (!message) return;
            std::lock_guard lock(mutex_);
            if (std::ranges::any_of(events_, [&](const auto& known) {
                    return std::get<GroupMessage>(known.payload).id == message->id;
                }))
                return;
            events_.push_back(event);
        });
        client_->start();
    }

    static void log(const std::string& line) { std::fprintf(stderr, "Marmot: %s\n", line.c_str()); }

    // The call on Marmot C, on the storage of the closed KannuClient.
    void withMarmot(const std::function<void(MarmotClient*)>& call) {
        close();
        try {
            test::MarmotCClient marmot(configuration_, secrets_);
            marmot.check(marmot_client_start(marmot.get()));
            call(marmot.get());
        } catch (...) {
            open();
            throw;
        }
        open();
    }

    static void check(MarmotStatus status) { test::MarmotCClient::check(status); }
    const char* reference() const { return account_.reference.c_str(); }

    std::string start(const Request& request) {
        if (const auto key = request.maybe("key")) {
            signIn(test::nsec(*key));
        } else {
            account_ = client_->createAccount();
            waitUntil("the account is published", [&] {
                return client_->setupState(account_) == AccountSetupState::networkReady;
            });
        }
        return "{\"account\":" + json::quoted(account_.id) +
               ",\"npub\":" + json::quoted(account_.npub) +
               ",\"key\":" + json::quoted(secrets_->secretKeyHex(account_.id).value()) + "}";
    }

    void signIn(const std::string& key) {
        SignInProgress progress = client_->beginSignIn(key);
        for (int round = 0; round < 12 && !progress.isReady; ++round) {
            progress = client_->continueSignIn(progress.accountId);
            if (progress.isReady) break;
            for (const auto& step : progress.steps) {
                if (step.status != SignInProgress::Status::needsInput &&
                    step.status != SignInProgress::Status::failed)
                    continue;
                const auto offers = [&](SignInProgress::Action action) {
                    return std::ranges::find(step.actions, action) != step.actions.end();
                };
                const auto action = offers(SignInProgress::Action::continueAnyway)
                                        ? SignInProgress::Action::continueAnyway
                                    : offers(SignInProgress::Action::continueWithout)
                                        ? SignInProgress::Action::continueWithout
                                        : SignInProgress::Action::retry;
                progress = client_->performSignIn(SignInCommand::forAction(action, step.kind),
                                                  progress);
                break;
            }
        }
        if (!progress.isReady) throw std::runtime_error("the sign-in did not finish");
        account_ = client_->accounts().at(0);
    }

    static std::string name(MemberOutcome::Status status) {
        static constexpr const char* names[] = {"added", "notReachable", "needsAppUpdate",
                                                "noInboxRelay", "lookupIncomplete"};
        return names[int(status)];
    }

    std::string create(const Request& request) {
        std::vector<Member> members;
        if (const auto member = request.maybe("member"))
            members.push_back(client_->resolveMember(*member));
        const auto creation = client_->createGroup(request.text("name"), members, account_);
        return json::quoted(creation.groupId.value());
    }

    std::string invite(const Request& request) {
        const auto outcomes = client_->invite({client_->resolveMember(request.text("member"))},
                                              request.text("group"), account_);
        return json::quoted(name(outcomes.at(0).status));
    }

    std::string invitations(const Request&) {
        if (!chats_)
            chats_ = client_->chats(
                account_,
                [this](std::vector<Chat> chats) {
                    std::lock_guard lock(mutex_);
                    invitations_.clear();
                    for (const auto& chat : chats)
                        if (chat.isInvitation) invitations_.push_back(json::quoted(chat.id));
                },
                [](const Error& error) { log(std::string("the chats failed: ") + error.what()); });
        std::lock_guard lock(mutex_);
        return listed(invitations_);
    }

    std::string accept(const Request& request) {
        client_->acceptInvitation(request.text("group"), account_);
        return "true";
    }

    std::string send(const Request& request) {
        client_->sendText(request.text("text"), request.text("group"), account_);
        return "true";
    }

    std::string sendEvent(const Request& request) {
        return said(client_->sendGroupEvent(request.number("kind"), request.text("content"),
                                            request.tags(), request.text("group"), account_));
    }

    // Every message that arrived in the group while a client was open, chat texts included.
    std::string events(const Request& request) {
        const std::string group = request.text("group");
        std::vector<std::string> rows;
        std::lock_guard lock(mutex_);
        for (const auto& event : events_) {
            if (event.groupId != group) continue;
            const auto& message = std::get<GroupMessage>(event.payload);
            std::vector<std::string> tags;
            for (const auto& tag : message.tags) {
                std::vector<std::string> parts;
                for (const auto& part : tag) parts.push_back(json::quoted(part));
                tags.push_back(listed(parts));
            }
            rows.push_back("{\"id\":" + json::quoted(message.id) +
                           ",\"sender\":" + json::quoted(message.senderId) +
                           ",\"kind\":" + std::to_string(message.kind) +
                           ",\"content\":" + json::quoted(message.content) +
                           ",\"tags\":" + listed(tags) + "}");
        }
        return listed(rows);
    }

    std::string roster(const Request& request) {
        const auto roster = client_->roster(request.text("group"), account_);
        std::string devices = "{";
        for (const auto& [id, count] : roster.devices)
            devices += (devices.size() > 1 ? "," : "") + json::quoted(id) + ":" +
                       std::to_string(count);
        return "{\"isIn\":" + said(roster.isThisDeviceIn) +
               ",\"epoch\":" + std::to_string(roster.epoch) + ",\"devices\":" + devices + "}}";
    }

    // What the app calls each account in the group.
    std::string names(const Request& request) {
        std::string names = "{";
        for (const auto& member : client_->members(request.text("group"), account_))
            names += (names.size() > 1 ? "," : "") + json::quoted(member.id) + ":" +
                     json::quoted(member.displayName);
        return names + "}";
    }

    std::string remove(const Request& request) {
        const std::string member = request.text("member");
        withMarmot([&](MarmotClient* marmot) {
            const char* id = member.c_str();
            MarmotSendSummary* summary = nullptr;
            check(marmot_remove_members(marmot, reference(), request.text("group").c_str(), &id, 1,
                                        &summary));
            marmot_send_summary_free(summary);
        });
        return "true";
    }

    std::string promote(const Request& request) {
        withMarmot([&](MarmotClient* marmot) {
            MarmotSendSummary* summary = nullptr;
            check(marmot_promote_admin(marmot, reference(), request.text("group").c_str(),
                                       request.text("member").c_str(), &summary));
            marmot_send_summary_free(summary);
        });
        return "true";
    }

    std::string rename(const Request& request) {
        withMarmot([&](MarmotClient* marmot) {
            MarmotSendSummary* summary = nullptr;
            check(marmot_update_group_profile(marmot, reference(), request.text("group").c_str(),
                                              request.text("name").c_str(), nullptr, &summary));
            marmot_send_summary_free(summary);
        });
        return "true";
    }

    std::string selfUpdate(const Request& request) {
        const std::string group = request.text("group");
        withMarmot([&](MarmotClient* marmot) {
            const auto epoch = epochOf(marmot, group);
            char* job = nullptr;
            check(marmot_schedule_group_self_update(marmot, reference(), group.c_str(), &job));
            marmot_string_free(job);
            waitUntil("the group has the new epoch",
                      [&] { return epochOf(marmot, group) > epoch; });
        });
        return "true";
    }

    std::uint64_t epochOf(MarmotClient* marmot, const std::string& group) {
        MarmotGroupDetails* details = nullptr;
        check(marmot_group_details(marmot, reference(), group.c_str(), &details));
        const auto epoch = details->mls_state.epoch;
        marmot_group_details_free(details);
        return epoch;
    }

    // What the component account-devices waits on in the group.
    std::string activation(const Request& request) {
        static constexpr const char* names[] = {
            "eligible",         "not admin",          "already enabled",
            "legacy group",     "members need update", "devices need replacement",
            "too many devices",
        };
        std::string found;
        withMarmot([&](MarmotClient* marmot) {
            MarmotAccountDevicesReadiness* readiness = nullptr;
            check(marmot_account_devices_activation(marmot, reference(),
                                                    request.text("group").c_str(), &readiness));
            found = names[int(readiness->activation)];
            marmot_account_devices_readiness_free(readiness);
        });
        return json::quoted(found);
    }

    std::string enableDevices(const Request& request) {
        withMarmot([&](MarmotClient* marmot) {
            MarmotGroupMutationResult* result = nullptr;
            check(marmot_enable_account_devices(marmot, reference(), request.text("group").c_str(),
                                                &result));
            marmot_group_mutation_result_free(result);
        });
        return "true";
    }

    std::string restart(const Request&) {
        close();
        open();
        return "true";
    }

    // The link of a second device takes both devices' Marmot open at once, for longer than one
    // command, so Marmot C stays open from link-open to link-close.
    std::string linkOpen(const Request&) {
        close();
        link_ = std::make_unique<test::MarmotCClient>(configuration_, secrets_);
        check(marmot_client_start(link_->get()));
        return "true";
    }

    std::string linkStart(const Request&) {
        MarmotDeviceLinkSnapshot* snapshot = nullptr;
        check(marmot_start_device_link(link_->get(), reference(), &snapshot));
        marmot_device_link_snapshot_free(snapshot);
        return "true";
    }

    // Reads where the link stands and answers it when it waits for the person: both agree that the
    // emoji match.
    std::string linkStep(const Request&) {
        MarmotDeviceLinkSnapshot* snapshot = nullptr;
        check(marmot_device_link_snapshot(link_->get(), reference(), &snapshot));
        std::string state = "nothing";
        std::string prompt;
        bool isComparing = false;
        if (snapshot->new_device) {
            state = "new device " + std::to_string(int(snapshot->new_device->tag));
            isComparing = snapshot->new_device->tag == MARMOT_NEW_DEVICE_LINK_STATE_COMPARING;
            if (snapshot->new_device->tag == MARMOT_NEW_DEVICE_LINK_STATE_LINKED) state = "linked";
        } else if (snapshot->prompts_len > 0) {
            const auto& first = snapshot->prompts[0];
            state = "prompt " + std::to_string(int(first.state.tag));
            if (first.state.tag == MARMOT_DEVICE_LINK_PROMPT_STATE_COMPARING)
                prompt = first.prompt_id;
            if (first.state.tag == MARMOT_DEVICE_LINK_PROMPT_STATE_LINKED) state = "linked";
        }
        marmot_device_link_snapshot_free(snapshot);
        snapshot = nullptr;
        if (isComparing)
            check(marmot_confirm_device_link_match(link_->get(), reference(), &snapshot));
        if (!prompt.empty())
            check(marmot_link_device(link_->get(), reference(), prompt.c_str(), "second", 1, 0,
                                     &snapshot));
        marmot_device_link_snapshot_free(snapshot);
        return json::quoted(state);
    }

    // Takes this account's other device out of the account and of every chat.
    std::string linkRemove(const Request&) {
        MarmotLinkedDeviceList* devices = nullptr;
        check(marmot_linked_devices(link_->get(), reference(), &devices));
        std::string slot;
        for (std::size_t i = 0; i < devices->len; ++i)
            if (!devices->items[i].is_this_device) slot = devices->items[i].slot_id_hex;
        marmot_linked_device_list_free(devices);
        if (slot.empty()) throw std::runtime_error("no other device");
        check(marmot_remove_linked_device(link_->get(), reference(), slot.c_str()));
        return "true";
    }

    std::string linkClose(const Request&) {
        link_.reset();
        open();
        return "true";
    }

    // The room follows the group's events from the first command that names it.
    VoiceRoom& voiceRoom() {
        if (!voiceRoom_) {
            WebRTCCallEngine::Options options;
            options.audio = WebRTCCallEngine::Options::Audio::silent;
            options.stunServers = {};
            options.loopbackOnly = true;
            options.screen = nullptr;
            engine_ = std::make_shared<WebRTCCallEngine>(options);
            voiceRoom_ = std::make_unique<VoiceRoom>(account_, client_, engine_);
            voiceRoom_->setLog(
                [](const std::string& line) { std::fprintf(stderr, "room: %s\n", line.c_str()); });
            // Noise suppression takes a steady hum for noise.
            voiceRoom_->choices()->setSuppressesNoise(false);
        }
        return *voiceRoom_;
    }

    std::string roomJoin(const Request& request) {
        voiceRoom().join(request.text("group"));
        return "true";
    }

    // Milliseconds of the clock that a page on the same computer reads too.
    static std::int64_t clock() {
        return std::chrono::duration_cast<std::chrono::milliseconds>(
                   std::chrono::system_clock::now().time_since_epoch())
            .count();
    }

    // Gives the time at which it was chosen.
    std::string roomChoose(const Request& request) {
        const auto at = clock();
        voiceRoom().choices()->setMuted(request.isSet("muted"));
        voiceRoom().choices()->setDeafened(request.isSet("deafened"));
        return std::to_string(at);
    }

    // Listens to the one open link for some seconds and gives the times at which it began to play a
    // sound after a quiet of at least 100 ms, by what each packet's sender says of its loudness.
    std::string roomHear(const Request& request) {
        voiceRoom();
        const auto links = engine_->openLinks();
        if (links.size() != 1) throw std::runtime_error("not one open link");
        const auto loudest = int(request.number("loudness"));
        const auto end = clock() + std::int64_t(request.number("seconds")) * 1000;
        std::vector<std::string> beginnings;
        std::uint64_t packets = 0;
        std::int64_t heardAt = 0;
        for (auto now = clock(); now < end; now = clock()) {
            const auto sound = engine_->sound(links[0]);
            if (sound && sound->packets != packets && sound->loudness.value_or(127) <= loudest) {
                if (now - heardAt >= 100) beginnings.push_back(std::to_string(now));
                heardAt = now;
            }
            if (sound) packets = sound->packets;
            std::this_thread::sleep_for(std::chrono::milliseconds(2));
        }
        return listed(beginnings);
    }

    std::string roomLeave(const Request&) {
        voiceRoom().leave();
        return "true";
    }

    static std::string described(const std::vector<VoiceRoom::Participant>& people) {
        static constexpr const char* states[] = {"connecting", "connected", "failed"};
        std::vector<std::string> rows;
        for (const auto& person : people)
            rows.push_back("{\"account\":" + json::quoted(person.id.accountId) + ",\"link\":" +
                           (person.link ? json::quoted(states[int(*person.link)]) : "null") +
                           ",\"isMuted\":" + said(person.isMuted) +
                           ",\"isSpeaking\":" + said(person.isSpeaking) +
                           ",\"isDeafened\":" + said(person.isDeafened) +
                           ",\"isConnectingAgain\":" + said(person.isConnectingAgain) + "}");
        return listed(rows);
    }

    // Who is in the room of `group` and what each open link has sent, received and played.
    std::string room(const Request& request) {
        const auto state = voiceRoom().state();
        const bool isIn = state.joinedGroupId == request.text("group");
        const auto seen = state.seen.find(request.text("group"));
        std::vector<std::string> links;
        for (const auto& link : engine_->openLinks()) {
            const auto counted = engine_->audioCounters(link);
            if (!counted) continue;
            links.push_back("{\"id\":" + json::quoted(link) +
                            ",\"sent\":" + std::to_string(counted->packetsSent) +
                            ",\"received\":" + std::to_string(counted->packetsReceived) +
                            ",\"played\":" + std::to_string(counted->played) + "}");
        }
        return "{\"isIn\":" + said(isIn) + ",\"people\":" +
               described(isIn                       ? state.participants
                         : seen != state.seen.end() ? seen->second
                                                    : std::vector<VoiceRoom::Participant>()) +
               ",\"links\":" + listed(links) + "}";
    }

    Configuration configuration_;
    const std::shared_ptr<test::MemorySecretStore> secrets_ =
        std::make_shared<test::MemorySecretStore>();
    std::mutex mutex_;
    std::vector<GroupEvent> events_;
    std::vector<std::string> invitations_;
    Account account_;
    std::shared_ptr<KannuClient> client_;
    std::unique_ptr<Subscription> feed_;
    std::unique_ptr<Subscription> chats_;
    std::unique_ptr<test::MarmotCClient> link_;
    std::shared_ptr<WebRTCCallEngine> engine_;
    std::unique_ptr<VoiceRoom> voiceRoom_;
};

int run(const std::string& folder, const std::string& relay) {
    MemberPeer peer(folder, relay);
    for (std::string line; std::getline(std::cin, line);) {
        std::string id = "0";
        std::string answer;
        try {
            const Request request(line);
            id = std::to_string(request.number("id"));
            answer = "\"ok\":" + peer.perform(request);
        } catch (const std::exception& error) {
            answer = "\"error\":" + json::quoted(error.what());
        }
        std::cout << "{\"id\":" << id << "," << answer << "}" << std::endl;
    }
    peer.close();
    return 0;
}

}  // namespace
}  // namespace kannu

int main(int argc, char** argv) {
    if (argc != 3) {
        std::fprintf(stderr, "usage: kannu-member <folder> <relay>\n");
        return 2;
    }
    return kannu::run(argv[1], argv[2]);
}
