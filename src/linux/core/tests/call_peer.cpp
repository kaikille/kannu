// kannu-peer: one person in a call, without a window. It uses the app's own KannuClient, room
// rules and call engine, with the engine's hum in place of the microphone and keys kept in memory.
// src/docs/call-tests.md says what one run does, and src/apple/KannuCore/Sources/KannuPeer is the
// same peer for the Mac: the steps, the texts between the peers and the result are the same in both.
//
// The first line of the output is "npub" with the account's, for the peer of order 0 to invite, and
// the last one the result in JSON. The log goes to the error output. No line has an address.

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <filesystem>
#include <functional>
#include <iostream>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <set>
#include <sstream>
#include <stdexcept>
#include <string>
#include <thread>
#include <utility>
#include <vector>

#include "kannu/call_choices.h"
#include "kannu/kannu_client.h"
#include "kannu/voice_room.h"
#include "kannu/webrtc_call_engine.h"
#include "memory_secret_store.h"

namespace kannu {
namespace {

using Clock = std::chrono::steady_clock;
using std::chrono::seconds;

enum class Break { nothing, fingerprint, silent };

struct Arguments {
    std::string name = "peer";
    // Holds the storage of the account, which goes with it.
    std::string folder;
    std::vector<std::string> relays;
    std::vector<std::string> stunServers;
    TurnServer turnServer;
    bool turnOnly = false;
    std::vector<std::string> invited;
    std::size_t peers = 2;
    // Of joining in the first round; the second goes the other way round.
    std::size_t order = 0;
    bool loopbackOnly = false;
    // Where the loopback address of a peer on the machine around this one's container is reached.
    std::string reach;
    // For the network lab. The peer says "ready" before it joins and goes on once this file is there.
    std::string gate;
    // It says "in call" in the first round and waits until its links are lost and back.
    bool hasOutage = false;
    Break broken = Break::nothing;
};

struct Failure : std::runtime_error {
    Failure(std::string reason, const std::string& detail, bool isTold = false)
        : std::runtime_error(detail), reason(std::move(reason)), isTold(isTold) {}
    std::string reason;
    // Whether another peer found it and said so.
    bool isTold;
};

double secondsSince(Clock::time_point start) {
    return std::chrono::duration<double>(Clock::now() - start).count();
}

class Log {
public:
    explicit Log(std::string name) : name_(std::move(name)) {}
    void operator()(const std::string& line) {
        std::lock_guard lock(mutex_);
        std::fprintf(stderr, "[%s +%.1fs] %s\n", name_.c_str(), secondsSince(start_), line.c_str());
    }

private:
    const std::string name_;
    const Clock::time_point start_ = Clock::now();
    std::mutex mutex_;
};

// The description with the last digit of its certificate's fingerprint changed, in each section.
std::string withAnotherFingerprint(std::string sdp) {
    const std::string name = "a=fingerprint:";
    for (auto at = sdp.find(name); at != std::string::npos; at = sdp.find(name, at + 1)) {
        char& digit = sdp[sdp.find_first_of("\r\n", at) - 1];
        digit = digit == '0' ? '1' : '0';
    }
    return sdp;
}

// The description with each loopback address under this one too. The first stays, since another peer
// may be in the same container, and the description does not say which of the two sent it.
std::string withLoopbackAlsoAt(const std::string& address, const std::string& sdp) {
    std::string result;
    std::stringstream lines(sdp);
    for (std::string line; std::getline(lines, line);) {
        result += line + "\n";
        if (line.rfind("a=candidate:", 0) != 0) continue;
        if (const auto at = line.find(" 127.0.0.1 "); at != std::string::npos)
            result += line.replace(at + 1, 9, address) + "\n";
    }
    return result;
}

// The app's engine, with a note of how far each link's descriptions came, which tells a call that
// got no answer from one whose networks do not reach each other.
class WatchedEngine final : public CallEngine {
public:
    struct Descriptions {
        bool isOffered = false;
        bool isComplete = false;
    };

    WatchedEngine(std::shared_ptr<WebRTCCallEngine> engine, const Arguments& arguments)
        : engine_(std::move(engine)), arguments_(arguments) {}

    std::map<std::string, Descriptions> descriptions() {
        std::lock_guard lock(mutex_);
        return descriptions_;
    }

    void start() override {
        {
            std::lock_guard lock(mutex_);
            descriptions_.clear();
        }
        engine_->start();
    }
    void stop() override { engine_->stop(); }
    void setMuted(bool muted) override { engine_->setMuted(muted); }
    void setPlaying(bool playing, const std::string& link) override {
        engine_->setPlaying(playing, link);
    }
    void setVolume(int percent, const std::string& link) override {
        engine_->setVolume(percent, link);
    }
    void setTalking(bool isTalking, std::chrono::milliseconds delay) override {
        engine_->setTalking(isTalking, delay);
    }
    void setSending(const CallSending& sending) override { engine_->setSending(sending); }
    void setNoiseSuppression(bool isOn) override { engine_->setNoiseSuppression(isOn); }
    std::optional<CallSound> sound(const std::string& link) override {
        return engine_->sound(link);
    }
    std::optional<LinkRoute> route(const std::string& link) override {
        return engine_->route(link);
    }
    MicrophoneLevel microphone() override { return engine_->microphone(); }

    std::string offer(const std::string& link) override {
        const std::string sdp = sent(engine_->offer(link));
        std::lock_guard lock(mutex_);
        descriptions_[link].isOffered = true;
        return sdp;
    }
    std::string answer(const std::string& link, const std::string& offer) override {
        const std::string sdp = sent(engine_->answer(link, received(offer)));
        std::lock_guard lock(mutex_);
        descriptions_[link].isComplete = true;
        return sdp;
    }
    void accept(const std::string& answer, const std::string& link) override {
        engine_->accept(received(answer), link);
        std::lock_guard lock(mutex_);
        descriptions_[link].isComplete = true;
    }
    void close(const std::string& link) override { engine_->close(link); }
    std::unique_ptr<Subscription> updates(
        std::function<void(const CallLinkUpdate&)> onUpdate) override {
        return engine_->updates(std::move(onUpdate));
    }

    bool canShareScreen() override { return false; }
    bool startScreenShare() override { return false; }
    void stopScreenShare() override {}
    void setShareSettings(const ShareSettings&) override {}
    std::unique_ptr<Subscription> screenUpdates(
        std::function<void(const CallScreenUpdate&)> onUpdate) override {
        return engine_->screenUpdates(std::move(onUpdate));
    }
    std::unique_ptr<Subscription> screenFrames(
        const std::string& link, std::function<void(const ScreenFrame&)> onFrame) override {
        return engine_->screenFrames(link, std::move(onFrame));
    }

private:
    std::string sent(std::string sdp) const {
        return arguments_.broken == Break::fingerprint ? withAnotherFingerprint(std::move(sdp))
                                                       : sdp;
    }
    std::string received(const std::string& sdp) const {
        return arguments_.reach.empty() ? sdp : withLoopbackAlsoAt(arguments_.reach, sdp);
    }

    const std::shared_ptr<WebRTCCallEngine> engine_;
    const Arguments arguments_;
    std::mutex mutex_;
    std::map<std::string, Descriptions> descriptions_;
};

// The texts of the group, by which the peers wait for each other.
class Texts {
public:
    static constexpr const char* mark = "kannu-peer ";

    void take(const Conversation& conversation) {
        std::lock_guard lock(mutex_);
        canSend_ = conversation.canSend;
        for (const auto& message : conversation.messages) {
            const auto* text = std::get_if<std::string>(&message.content);
            if (!text || text->rfind(mark, 0) != 0) continue;
            const std::string said = text->substr(std::string(mark).size());
            if (!message.isOwn) {
                heard_[said].insert(message.senderId);
            } else if (message.delivery == Delivery::sent) {
                sent_.insert(said);
            }
        }
    }
    bool canSend() {
        std::lock_guard lock(mutex_);
        return canSend_;
    }
    bool isSent(const std::string& text) {
        std::lock_guard lock(mutex_);
        return sent_.contains(text);
    }
    std::size_t heard(const std::string& text) {
        std::lock_guard lock(mutex_);
        const auto found = heard_.find(text);
        return found == heard_.end() ? 0 : found->second.size();
    }
    // The reason another peer gave for giving up.
    std::optional<std::string> failure() {
        std::lock_guard lock(mutex_);
        for (const auto& [text, senders] : heard_)
            if (text.rfind("failed ", 0) == 0) return text.substr(7);
        return std::nullopt;
    }

private:
    std::mutex mutex_;
    bool canSend_ = false;
    std::map<std::string, std::set<std::string>> heard_;
    std::set<std::string> sent_;
};

struct LinkResult {
    double packetsPerSecond = 0;
    double energy = 0;
    std::string route;
};

struct RoundResult {
    std::size_t offered = 0;
    double connectedAfter = 0;
    std::vector<LinkResult> links;
};

class Peer {
public:
    explicit Peer(const Arguments& arguments) : arguments_(arguments), log_(arguments.name) {}

    // 0 when the run passed.
    int run() {
        std::optional<Failure> failure;
        try {
            call();
        } catch (const Failure& found) {
            failure = found;
        } catch (const std::exception& error) {
            failure = Failure(stage_, error.what());
        }
        if (failure) {
            log_("failed at " + failure->reason + ": " + failure->what());
            if (!failure->isTold) tell("failed " + failure->reason);
        }
        room_.reset();
        conversation_.reset();
        chats_.reset();
        try {
            if (client_) client_->close();
        } catch (const std::exception& error) {
            log_(std::string("closing failed: ") + error.what());
        }
        print(failure);
        return failure ? 1 : 0;
    }

private:
    using Condition = std::function<bool()>;

    // Waits for something seen. The failure names the stage the run is at.
    void wait(const std::string& what, const Condition& condition, seconds limit = seconds(60)) {
        const auto deadline = Clock::now() + limit;
        while (!condition()) {
            if (const auto told = texts_.failure())
                throw Failure(*told, "another peer said so while this one waited for " + what, true);
            if (Clock::now() > deadline) throw Failure(stage_, "no " + what + " in time");
            std::this_thread::sleep_for(std::chrono::milliseconds(50));
        }
        log_(what);
    }

    void say(const std::string& text) {
        client_->sendText(Texts::mark + text, *groupId_, account_);
    }
    void waitForAll(const std::string& text) {
        wait("\"" + text + "\" from every other peer",
             [&] { return texts_.heard(text) == arguments_.peers - 1; });
    }
    void meet(const std::string& text) {
        say(text);
        waitForAll(text);
    }
    // The last text of a run, which has to go out before this peer does.
    void tell(const std::string& text) {
        if (!groupId_) return;
        try {
            say(text);
            const auto deadline = Clock::now() + seconds(5);
            while (!texts_.isSent(text) && Clock::now() < deadline)
                std::this_thread::sleep_for(std::chrono::milliseconds(50));
        } catch (const std::exception& error) {
            log_(std::string("could not tell the others: ") + error.what());
        }
    }

    void call() {
        stage_ = "relay";
        Configuration configuration;
        configuration.rootPath =
            Configuration::canonicalPath(arguments_.folder) + "/" + arguments_.name;
        std::filesystem::create_directory(configuration.rootPath);
        std::filesystem::permissions(configuration.rootPath, std::filesystem::perms::owner_all);
        configuration.relays = arguments_.relays;
        configuration.inboxRelays = arguments_.relays;
        configuration.discoveryRelays = arguments_.relays;
        configuration.allowsLoopbackRelays = std::all_of(
            arguments_.relays.begin(), arguments_.relays.end(), Configuration::isOnThisDevice);
        client_ = std::make_shared<KannuClient>(
            configuration, std::make_shared<test::MemorySecretStore>(),
            [this](const std::string& line) { log_("Marmot: " + line); });
        client_->start();
        account_ = client_->createAccount();
        wait("a published account",
             [&] { return client_->setupState(account_) == AccountSetupState::networkReady; });
        std::cout << "npub " << account_.npub << std::endl;

        stage_ = "invite";
        arguments_.order == 0 ? makeGroup() : acceptInvitation();
        conversation_ = client_->conversation(
            *groupId_, account_, [this](Conversation next) { texts_.take(next); },
            [this](const Error& error) { log_(std::string("the chat failed: ") + error.what()); });
        wait("a group that takes texts", [&] { return texts_.canSend(); });
        wait("every peer in the group", [&] {
            return client_->members(*groupId_, account_).size() == arguments_.peers;
        });

        WebRTCCallEngine::Options options;
        options.audio = WebRTCCallEngine::Options::Audio::silent;
        options.stunServers = arguments_.stunServers;
        options.turnServer = arguments_.turnServer;
        options.turnOnly = arguments_.turnOnly;
        options.loopbackOnly = arguments_.loopbackOnly;
        options.screen = nullptr;
        engine_ = std::make_shared<WebRTCCallEngine>(options);
        watched_ = std::make_shared<WatchedEngine>(engine_, arguments_);
        room_ = std::make_unique<VoiceRoom>(account_, client_, watched_);
        room_->setLog([this](const std::string& line) { log_("room: " + line); });
        if (arguments_.broken == Break::silent) room_->choices()->setMuted(true);
        meet("hello");
        if (!arguments_.gate.empty()) {
            std::cout << "ready" << std::endl;
            wait("the gate", [&] { return std::filesystem::exists(arguments_.gate); });
        }

        for (std::size_t round = 1; round <= 2; ++round) hold(round);
        tell("done");
        waitForAll("done");
    }

    void makeGroup() {
        const GroupCreation creation = client_->createGroup("Kannu call test", {}, account_);
        if (!creation.groupId) throw Failure(stage_, "no group was made");
        groupId_ = creation.groupId;
        std::vector<Member> members;
        for (const auto& npub : arguments_.invited) members.push_back(client_->resolveMember(npub));
        for (const auto& outcome : client_->invite(members, *groupId_, account_))
            if (outcome.status != MemberOutcome::Status::added)
                throw Failure(stage_, "a peer could not be added, status " +
                                          std::to_string(int(outcome.status)));
        log_("every peer is invited");
    }

    void acceptInvitation() {
        std::mutex mutex;
        std::optional<std::string> invitation;
        chats_ = client_->chats(
            account_,
            [&](std::vector<Chat> chats) {
                std::lock_guard lock(mutex);
                for (const auto& chat : chats)
                    if (chat.isInvitation) invitation = chat.id;
            },
            [this](const Error& error) {
                log_(std::string("the chat list failed: ") + error.what());
            });
        try {
            wait(
                "an invitation",
                [&] {
                    std::lock_guard lock(mutex);
                    return invitation.has_value();
                },
                seconds(180));
        } catch (...) {
            chats_.reset();
            throw;
        }
        // Its handler uses what is local here.
        chats_.reset();
        client_->acceptInvitation(*invitation, account_);
        groupId_ = invitation;
    }

    // The other devices that are in the room now and were in no round before.
    std::size_t othersInRoom() {
        const auto state = room_->state();
        const auto found = state.seen.find(*groupId_);
        if (found == state.seen.end()) return 0;
        return std::count_if(found->second.begin(), found->second.end(),
                             [&](const auto& other) { return !met_.contains(other.id); });
    }

    void hold(std::size_t round) {
        const std::string number = std::to_string(round);
        const std::size_t others = arguments_.peers - 1;
        const std::size_t place = round == 1 ? arguments_.order : others - arguments_.order;
        RoundResult result;

        stage_ = "signalling";
        wait("the peers before this one in the room, round " + number,
             [&] { return othersInRoom() >= place; });
        const auto joined = Clock::now();
        room_->join(*groupId_);
        connect(number, joined);
        result.connectedAfter = secondsSince(joined);
        for (const auto& [link, description] : watched_->descriptions())
            if (description.isOffered) ++result.offered;
        for (const auto& other : room_->state().participants) met_.insert(other.id);

        stage_ = "sound";
        result.links = listen();
        if (round == 1 && arguments_.hasOutage) {
            loseAndRegain();
            result.links = listen();
        }
        rounds_.push_back(result);
        meet("heard " + number);
        if (round == 1) arguments_.order == others ? muteAndUnmute() : hearTheMute();

        stage_ = "signalling";
        meet("leaving " + number);
        room_->leave();
        meet("left " + number);
    }

    bool allConnected() {
        const auto participants = room_->state().participants;
        return participants.size() == arguments_.peers - 1 &&
               std::all_of(participants.begin(), participants.end(),
                           [](const auto& it) { return it.link == CallLinkState::connected; });
    }

    void loseAndRegain() {
        stage_ = "connection";
        std::cout << "in call" << std::endl;
        wait("a lost link", [&] { return !allConnected(); });
        wait("every link back", [&] { return allConnected(); }, seconds(150));
        stage_ = "sound";
    }

    void connect(const std::string& number, Clock::time_point joined) {
        const std::size_t others = arguments_.peers - 1;
        try {
            wait(
                "a connected link to every other peer, round " + number,
                [&] {
                    for (const auto& other : room_->state().participants) {
                        if (other.link != CallLinkState::failed) continue;
                        failedAfter_ = secondsSince(joined);
                        throw Failure("connection", "a link failed");
                    }
                    return allConnected();
                },
                // A room gives a link 30 seconds, from an offer that may come late.
                seconds(90));
        } catch (const Failure& failure) {
            if (failure.isTold) throw;
            const auto descriptions = watched_->descriptions();
            const std::size_t complete =
                std::count_if(descriptions.begin(), descriptions.end(),
                              [](const auto& entry) { return entry.second.isComplete; });
            throw Failure(complete >= others ? "connection" : "signalling", failure.what());
        }
    }

    WebRTCCallEngine::AudioCounters counters(const std::string& link) {
        return engine_->audioCounters(link).value_or(WebRTCCallEngine::AudioCounters());
    }

    std::string routeOf(const std::string& link) {
        const auto route = engine_->route(link);
        return route ? routeName(*route) : "no route";
    }

    // Those whose two descriptions are there. An offer that the other device's own one replaced leaves
    // a link that the engine still finishes before the room closes it, and nothing is heard on that.
    std::vector<std::string> openLinks() {
        const auto descriptions = watched_->descriptions();
        auto links = engine_->openLinks();
        std::erase_if(links, [&](const auto& link) {
            const auto found = descriptions.find(link);
            return found == descriptions.end() || !found->second.isComplete;
        });
        return links;
    }

    // Counts 10 seconds of sound on each link: 50 packets go out each second.
    std::vector<LinkResult> listen() {
        constexpr std::uint64_t counted = 500;
        std::vector<LinkResult> results;
        std::vector<std::string> links;
        wait("the open link to every other peer", [&] {
            links = openLinks();
            return links.size() == arguments_.peers - 1;
        });
        wait(
            "the first sound on every link",
            [&] {
                return std::all_of(links.begin(), links.end(), [&](const auto& link) {
                    return counters(link).packetsReceived >= 50;
                });
            },
            seconds(20));
        struct Start {
            Clock::time_point at;
            WebRTCCallEngine::AudioCounters counters;
        };
        std::map<std::string, Start> starts;
        for (const auto& link : links) starts[link] = {Clock::now(), counters(link)};
        std::map<std::string, LinkResult> done;
        wait(
            "10 seconds of sound on every link",
            [&] {
                for (const auto& link : links) {
                    if (done.contains(link)) continue;
                    const auto now = counters(link);
                    const auto& start = starts[link];
                    const auto packets = now.packetsReceived - start.counters.packetsReceived;
                    if (packets < counted) continue;
                    done[link] = {double(packets) / secondsSince(start.at),
                                  now.played - start.counters.played, routeOf(link)};
                }
                return done.size() == links.size();
            },
            seconds(20));
        for (const auto& [link, result] : done) {
            char text[100];
            std::snprintf(text, sizeof text, "%.1f packets a second, energy %.6f, %s",
                          result.packetsPerSecond, result.energy, result.route.c_str());
            log_(text);
            if (result.packetsPerSecond < 45 || result.packetsPerSecond > 55)
                throw Failure(stage_, std::string("not about 50 packets a second: ") + text);
            if (result.energy <= 0) throw Failure(stage_, std::string("only silence: ") + text);
            results.push_back(result);
        }
        return results;
    }

    void muteAndUnmute() {
        room_->choices()->setMuted(true);
        waitForAll("muted");
        room_->choices()->setMuted(false);
        waitForAll("unmuted");
    }

    void hearTheMute() {
        const auto muted = [&] {
            const auto participants = room_->state().participants;
            return std::count_if(participants.begin(), participants.end(),
                                 [](const auto& other) { return other.isMuted; });
        };
        wait("one peer shown as muted", [&] { return muted() == 1; });
        say("muted");
        wait("no peer shown as muted", [&] { return muted() == 0; });
        say("unmuted");
    }

    void print(const std::optional<Failure>& failure) {
#ifdef _WIN32
        const char* platform = "windows";
#else
        const char* platform = "linux";
#endif
        std::ostringstream json;
        json << "{\"name\":\"" << arguments_.name << "\",\"platform\":\"" << platform
             << "\",\"passed\":" << (failure ? "false" : "true");
        if (failure)
            json << ",\"failure\":\"" << failure->reason
                 << "\",\"foundHere\":" << (failure->isTold ? "false" : "true");
        if (failedAfter_) json << ",\"failedAfter\":" << *failedAfter_;
        json << ",\"rounds\":[";
        for (std::size_t i = 0; i < rounds_.size(); ++i) {
            const auto& round = rounds_[i];
            json << (i ? "," : "") << "{\"offered\":" << round.offered
                 << ",\"connectedAfter\":" << round.connectedAfter << ",\"links\":[";
            for (std::size_t j = 0; j < round.links.size(); ++j)
                json << (j ? "," : "") << "{\"packetsPerSecond\":" << round.links[j].packetsPerSecond
                     << ",\"energy\":" << round.links[j].energy << ",\"route\":\""
                     << round.links[j].route << "\"}";
            json << "]}";
        }
        json << "]}";
        std::cout << json.str() << std::endl;
    }

    const Arguments arguments_;
    Log log_;
    std::string stage_ = "relay";
    Account account_;
    std::optional<std::string> groupId_;
    Texts texts_;
    std::set<CallPeer> met_;
    std::vector<RoundResult> rounds_;
    // From the join to a link that failed.
    std::optional<double> failedAfter_;
    std::shared_ptr<KannuClient> client_;
    std::unique_ptr<Subscription> chats_;
    std::unique_ptr<Subscription> conversation_;
    std::shared_ptr<WebRTCCallEngine> engine_;
    std::shared_ptr<WatchedEngine> watched_;
    std::unique_ptr<VoiceRoom> room_;
};

Arguments parsed(int count, char** values) {
    Arguments arguments;
    for (int i = 1; i < count; ++i) {
        const std::string option = values[i];
        if (option == "--loopback") {
            arguments.loopbackOnly = true;
            continue;
        }
        if (option == "--turn-only") {
            arguments.turnOnly = true;
            continue;
        }
        if (option == "--outage") {
            arguments.hasOutage = true;
            continue;
        }
        if (++i == count) throw std::invalid_argument(option + " needs a value");
        const std::string value = values[i];
        if (option == "--name") {
            arguments.name = value;
        } else if (option == "--folder") {
            arguments.folder = value;
        } else if (option == "--relay") {
            arguments.relays.push_back(value);
        } else if (option == "--stun") {
            arguments.stunServers.push_back(value);
        } else if (option == "--turn") {
            arguments.turnServer.addresses.push_back(value);
        } else if (option == "--turn-user") {
            arguments.turnServer.user = value;
        } else if (option == "--turn-password") {
            arguments.turnServer.password = value;
        } else if (option == "--gate") {
            arguments.gate = value;
        } else if (option == "--invite") {
            arguments.invited.push_back(value);
        } else if (option == "--peers") {
            arguments.peers = std::stoul(value);
        } else if (option == "--order") {
            arguments.order = std::stoul(value);
        } else if (option == "--reach") {
            arguments.reach = value;
        } else if (option == "--break" && value == "fingerprint") {
            arguments.broken = Break::fingerprint;
        } else if (option == "--break" && value == "silent") {
            arguments.broken = Break::silent;
        } else {
            throw std::invalid_argument("unknown: " + option + " " + value);
        }
    }
    if (arguments.folder.empty() || arguments.relays.empty() || arguments.peers < 2 ||
        arguments.order >= arguments.peers ||
        arguments.invited.size() != (arguments.order == 0 ? arguments.peers - 1 : 0))
        throw std::invalid_argument(
            "it needs --folder, --relay, --peers of 2 or more, an --order below that, and for order "
            "0 an --invite with the npub of each other peer");
    return arguments;
}

}  // namespace
}  // namespace kannu

int main(int argc, char** argv) {
    try {
        return kannu::Peer(kannu::parsed(argc, argv)).run();
    } catch (const std::invalid_argument& error) {
        std::fprintf(stderr, "kannu-peer: %s\n", error.what());
        return 2;
    }
}
