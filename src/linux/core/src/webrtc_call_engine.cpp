#include "kannu/webrtc_call_engine.h"

#include <chrono>
#include <condition_variable>
#include <cstring>
#include <deque>
#include <exception>
#include <thread>

#include "kannu_webrtc.h"
#include "kannu/listeners.h"

namespace kannu {

// Who hears of the engine's changes. libkannu_webrtc calls in on threads of WebRTC's own.
struct WebRTCCallEngine::Listeners {
    std::shared_ptr<kannu::Listeners<CallLinkUpdate>> links =
        std::make_shared<kannu::Listeners<CallLinkUpdate>>();
    std::shared_ptr<kannu::Listeners<CallScreenUpdate>> screens =
        std::make_shared<kannu::Listeners<CallScreenUpdate>>();

    // Held while a link's watching changes, which hands over a picture at once. Taken before
    // framesMutex, never after it.
    std::mutex engineMutex;
    // Null once the engine is gone.
    KannuCallEngine* engine = nullptr;
    std::mutex framesMutex;
    std::map<std::string, std::shared_ptr<kannu::Listeners<ScreenFrame>>> frames;

    static void onLink(void* context, const char* link, KannuCallLinkState state) {
        CallLinkUpdate update{link, CallLinkState::connecting};
        if (state == KANNU_CALL_LINK_CONNECTED) update.state = CallLinkState::connected;
        if (state == KANNU_CALL_LINK_FAILED) update.state = CallLinkState::failed;
        static_cast<Listeners*>(context)->links->deliver(update);
    }

    static void onScreen(void* context, const char* link, int on) {
        static_cast<Listeners*>(context)->screens->deliver(
            {CallScreenUpdate::Kind::screen, link, on != 0});
    }

    static void onPicture(void* context, const char* link, const KannuCallPicture* picture) {
        auto* self = static_cast<Listeners*>(context);
        std::shared_ptr<kannu::Listeners<ScreenFrame>> readers;
        {
            std::lock_guard lock(self->framesMutex);
            if (auto found = self->frames.find(link); found != self->frames.end())
                readers = found->second;
        }
        if (!readers || readers->count() == 0) return;
        const std::size_t row = std::size_t(picture->width) * 4;
        auto pixels = std::make_shared<std::vector<std::uint8_t>>(row * picture->height);
        for (std::uint32_t y = 0; y < picture->height; ++y)
            std::memcpy(pixels->data() + y * row,
                        picture->pixels + std::size_t(y) * picture->stride, row);
        readers->deliver({int(picture->width), int(picture->height), std::move(pixels)});
    }
};

struct WebRTCCallEngine::Handle {
    KannuCallEngine* engine = nullptr;

    ~Handle() { kannu_call_engine_free(engine); }
};

// A share from the moment the person picks: the source's pictures go to the engine once it is
// live, and the first that comes before is kept until then.
struct WebRTCCallEngine::Share {
    std::mutex mutex;
    bool isLive = false;
    bool hasEnded = false;
    std::optional<ScreenFrame> early;
};

// One thread that runs what is posted to it, in order.
class WebRTCCallEngine::Worker {
public:
    Worker() : thread_([this] { run(); }) {}

    ~Worker() {
        {
            std::lock_guard lock(mutex_);
            stopping_ = true;
        }
        ready_.notify_all();
        thread_.join();
    }

    void post(std::function<void()> work) {
        {
            std::lock_guard lock(mutex_);
            queue_.push_back(std::move(work));
        }
        ready_.notify_all();
    }

private:
    void run() {
        std::unique_lock lock(mutex_);
        while (true) {
            ready_.wait(lock, [this] { return stopping_ || !queue_.empty(); });
            if (queue_.empty()) return;
            auto work = std::move(queue_.front());
            queue_.pop_front();
            lock.unlock();
            work();
            lock.lock();
        }
    }

    std::mutex mutex_;
    std::condition_variable ready_;
    std::deque<std::function<void()>> queue_;
    bool stopping_ = false;
    std::thread thread_;
};

namespace {

// Takes ownership of a string the engine handed out.
std::string taken(char* text) {
    std::string out = text ? text : "";
    kannu_call_string_free(text);
    return out;
}

// Runs a call that may leave an error text, and throws what it reports.
void check(const std::function<KannuCallStatus(char** error)>& call) {
    char* error = nullptr;
    const KannuCallStatus status = call(&error);
    std::string detail = taken(error);
    switch (status) {
    case KANNU_CALL_OK:
        return;
    case KANNU_CALL_NO_MICROPHONE:
        throw Error(Error::Code::microphoneUnavailable, detail);
    case KANNU_CALL_NOT_STARTED:
        throw Error(Error::Code::other, "the call engine is not started");
    case KANNU_CALL_NO_SUCH_LINK:
        throw Error(Error::Code::other, "no such link");
    case KANNU_CALL_NOTHING_PICKED:
        throw Error(Error::Code::screenNotPicked, "nothing was picked");
    case KANNU_CALL_NO_SCREEN:
        throw Error(Error::Code::screenUnavailable, detail);
    case KANNU_CALL_FAILED:
        break;
    }
    throw Error(Error::Code::other, detail.empty() ? "WebRTC failed" : detail);
}

void addDevice(void* context, KannuCallDeviceKind kind, const char* id, const char* name) {
    auto* list = static_cast<AudioDeviceList*>(context);
    (kind == KANNU_CALL_MICROPHONE ? list->microphones : list->speakers).push_back({id, name});
}

KannuCallShareQuality engineQuality(ShareSettings::Quality quality) {
    switch (quality) {
    case ShareSettings::Quality::lighter:
        return KANNU_CALL_SHARE_LIGHTER;
    case ShareSettings::Quality::higher:
        return KANNU_CALL_SHARE_HIGHER;
    case ShareSettings::Quality::normal:
        break;
    }
    return KANNU_CALL_SHARE_NORMAL;
}

void send(KannuCallEngine* engine, int width, int height, int stride, const std::uint8_t* pixels) {
    const KannuCallPicture picture{std::uint32_t(width), std::uint32_t(height),
                                   std::uint32_t(stride), pixels};
    kannu_call_engine_share_picture(engine, &picture);
}

// Ends a reader of a link's pictures, and the watching of the link with its last reader.
class Watching final : public Subscription {
public:
    Watching(std::unique_ptr<Subscription> reader,
             std::shared_ptr<WebRTCCallEngine::Listeners> listeners, std::string link)
        : reader_(std::move(reader)), listeners_(std::move(listeners)), link_(std::move(link)) {}

    ~Watching() override {
        reader_.reset();
        std::lock_guard watching(listeners_->engineMutex);
        {
            std::lock_guard lock(listeners_->framesMutex);
            auto found = listeners_->frames.find(link_);
            if (found == listeners_->frames.end() || found->second->count() > 0) return;
            listeners_->frames.erase(found);
        }
        if (listeners_->engine)
            kannu_call_engine_watch_screen(listeners_->engine, link_.c_str(), 0);
    }

private:
    std::unique_ptr<Subscription> reader_;
    std::shared_ptr<WebRTCCallEngine::Listeners> listeners_;
    std::string link_;
};

}  // namespace

AudioDeviceList WebRTCAudioDeviceSource::devices() {
    AudioDeviceList list;
    check([&](char** error) { return kannu_call_devices_list(&addDevice, &list, error); });
    return list;
}

WebRTCCallEngine::WebRTCCallEngine(Options options)
    : screen_(std::move(options.screen)),
      listeners_(std::make_shared<Listeners>()),
      handle_(std::make_unique<Handle>()),
      audioDevices_(std::move(options.audioDevices)),
      worker_(std::make_unique<Worker>()) {
    std::vector<const char*> stun;
    for (const auto& server : options.stunServers) stun.push_back(server.c_str());
    std::vector<const char*> turn;
    for (const auto& address : options.turnServer.addresses) turn.push_back(address.c_str());
    KannuCallOptions made{};
    made.audio = options.audio == Options::Audio::silent ? KANNU_CALL_AUDIO_SILENT
                                                         : KANNU_CALL_AUDIO_DEVICES;
    made.loopback_only = options.loopbackOnly ? 1 : 0;
    made.stun_servers = stun.data();
    made.stun_server_count = stun.size();
    made.turn_servers = turn.data();
    made.turn_server_count = turn.size();
    made.turn_user = options.turnServer.user.c_str();
    made.turn_password = options.turnServer.password.c_str();
    made.turn_only = options.turnOnly ? 1 : 0;
    made.gathering_timeout_ms = static_cast<std::uint32_t>(options.gatheringTimeout.count());
    made.screen_refresh_ms = static_cast<std::uint32_t>(options.screenRefresh.count());
    made.screen_timeout_ms = static_cast<std::uint32_t>(options.screenTimeout.count());
    const KannuCallCallbacks callbacks{&Listeners::onLink, &Listeners::onScreen,
                                       &Listeners::onPicture};
    handle_->engine = kannu_call_engine_new(&made, &callbacks, listeners_.get());
    if (!handle_->engine) throw Error(Error::Code::other, "WebRTC's threads did not start");
    listeners_->engine = handle_->engine;
    if (audioDevices_)
        deviceChanges_ = audioDevices_->changes([this](const AudioDevices::State&) {
            worker_->post([this] { useDevices(); });
        });
}

WebRTCCallEngine::WebRTCCallEngine() : WebRTCCallEngine(Options()) {}

WebRTCCallEngine::~WebRTCCallEngine() {
    deviceChanges_.reset();
    if (endShare()) screen_->stop();
    worker_.reset();
    if (audioDevices_) audioDevices_->ended(this);
    std::lock_guard lock(listeners_->engineMutex);
    listeners_->engine = nullptr;
}

void WebRTCCallEngine::start() {
    useDevices();
    check([&](char** error) { return kannu_call_engine_start(handle_->engine, error); });
    std::lock_guard lock(mutex_);
    isStarted_ = true;
}

void WebRTCCallEngine::stop() {
    {
        std::lock_guard lock(mutex_);
        isStarted_ = false;
        ++generation_;
        open_.clear();
    }
    const bool wasSharing = endShare();
    kannu_call_engine_stop(handle_->engine);
    if (wasSharing) screen_->stop();
    endPick();
    if (!audioDevices_) return;
    std::lock_guard lock(devicesMutex_);
    audioDevices_->ended(this);
}

void WebRTCCallEngine::setMuted(bool muted) {
    kannu_call_engine_set_muted(handle_->engine, muted ? 1 : 0);
}

void WebRTCCallEngine::setPlaying(bool playing, const std::string& link) {
    kannu_call_engine_set_playing(handle_->engine, link.c_str(), playing ? 1 : 0);
}

void WebRTCCallEngine::setVolume(int percent, const std::string& link) {
    kannu_call_engine_set_volume(handle_->engine, link.c_str(), percent);
}

void WebRTCCallEngine::setTalking(bool isTalking, std::chrono::milliseconds delay) {
    kannu_call_engine_set_talking(handle_->engine, isTalking ? 1 : 0,
                                  static_cast<std::uint32_t>(delay.count()));
}

void WebRTCCallEngine::setSending(const CallSending& sending) {
    const auto kind = [&] {
        switch (sending.kind) {
            case CallSending::Kind::speech: return KANNU_CALL_SEND_SPEECH;
            case CallSending::Kind::loud: return KANNU_CALL_SEND_LOUD;
            case CallSending::Kind::all: break;
        }
        return KANNU_CALL_SEND_ALL;
    }();
    kannu_call_engine_set_sending(handle_->engine, kind, sending.quietest);
}

void WebRTCCallEngine::setNoiseSuppression(bool isOn) {
    kannu_call_engine_set_noise_suppression(handle_->engine, isOn ? 1 : 0);
}

void WebRTCCallEngine::play(CallChime chime) {
    const auto kind = [&] {
        switch (chime) {
            case CallChime::went: return KANNU_CALL_CHIME_WENT;
            case CallChime::keyDown: return KANNU_CALL_CHIME_KEY_DOWN;
            case CallChime::keyUp: return KANNU_CALL_CHIME_KEY_UP;
            case CallChime::came: break;
        }
        return KANNU_CALL_CHIME_CAME;
    }();
    kannu_call_engine_play_chime(handle_->engine, kind);
}

std::optional<CallSound> WebRTCCallEngine::sound(const std::string& link) {
    KannuCallSound heard{};
    if (kannu_call_engine_sound(handle_->engine, link.c_str(), &heard) != KANNU_CALL_OK)
        return std::nullopt;
    CallSound sound{heard.sounds, heard.signs, std::nullopt};
    if (heard.loudness >= 0) sound.loudness = heard.loudness;
    return sound;
}

std::optional<LinkRoute> WebRTCCallEngine::route(const std::string& link) {
    KannuCallRoute route = KANNU_CALL_ROUTE_NONE;
    if (kannu_call_engine_route(handle_->engine, link.c_str(), &route) != KANNU_CALL_OK)
        return std::nullopt;
    switch (route) {
        case KANNU_CALL_ROUTE_DIRECT: return LinkRoute::direct;
        case KANNU_CALL_ROUTE_TURN: return LinkRoute::turn;
        case KANNU_CALL_ROUTE_TURN_TCP: return LinkRoute::turnOverTcp;
        case KANNU_CALL_ROUTE_NONE: break;
    }
    return std::nullopt;
}

MicrophoneLevel WebRTCCallEngine::microphone() {
    const int loudness = kannu_call_engine_own_loudness(handle_->engine);
    if (loudness < 0) return {};
    return {loudness, kannu_call_engine_is_sending(handle_->engine) != 0};
}

void WebRTCCallEngine::sayBack(const std::string& link) {
    check([&](char**) { return kannu_call_engine_say_back(handle_->engine, link.c_str()); });
}

SayBack WebRTCCallEngine::sayBackState() {
    switch (kannu_call_engine_say_back_state(handle_->engine)) {
        case KANNU_CALL_SAY_BACK_KEEPING: return SayBack::keeping;
        case KANNU_CALL_SAY_BACK_PLAYING: return SayBack::playing;
        case KANNU_CALL_SAY_BACK_WAITING: break;
    }
    return SayBack::waiting;
}

std::string WebRTCCallEngine::offer(const std::string& link) {
    char* sdp = nullptr;
    check([&](char** error) {
        return kannu_call_engine_offer(handle_->engine, link.c_str(), &sdp, error);
    });
    std::lock_guard lock(mutex_);
    open_.insert(link);
    return taken(sdp);
}

std::string WebRTCCallEngine::answer(const std::string& link, const std::string& offer) {
    char* sdp = nullptr;
    check([&](char** error) {
        return kannu_call_engine_answer(handle_->engine, link.c_str(), offer.c_str(), &sdp, error);
    });
    std::lock_guard lock(mutex_);
    open_.insert(link);
    return taken(sdp);
}

void WebRTCCallEngine::accept(const std::string& answer, const std::string& link) {
    check([&](char** error) {
        return kannu_call_engine_accept(handle_->engine, link.c_str(), answer.c_str(), error);
    });
}

void WebRTCCallEngine::close(const std::string& link) {
    kannu_call_engine_close(handle_->engine, link.c_str());
    std::lock_guard lock(mutex_);
    open_.erase(link);
}

void WebRTCCallEngine::useDevices() {
    if (!audioDevices_) return;
    std::lock_guard lock(devicesMutex_);
    const auto state = audioDevices_->state();
    kannu_call_engine_set_devices(handle_->engine, state.microphone.used().c_str(),
                                  state.speaker.used().c_str());
    {
        std::lock_guard starting(mutex_);
        if (!isStarted_) return;
    }
    audioDevices_->report(this, state, usedDevices());
}

WebRTCCallEngine::UsedDevices WebRTCCallEngine::usedDevices() {
    char* microphone = nullptr;
    char* speaker = nullptr;
    kannu_call_engine_devices(handle_->engine, &microphone, &speaker);
    UsedDevices used;
    if (microphone) used.microphone = taken(microphone);
    if (speaker) used.speaker = taken(speaker);
    return used;
}

std::unique_ptr<Subscription> WebRTCCallEngine::updates(
    std::function<void(const CallLinkUpdate&)> onUpdate) {
    return listeners_->links->add(std::move(onUpdate));
}

bool WebRTCCallEngine::canShareScreen() {
    return screen_ != nullptr;
}

bool WebRTCCallEngine::startScreenShare() {
    if (!screen_) return false;
    auto share = std::make_shared<Share>();
    int generation = 0;
    {
        std::lock_guard lock(mutex_);
        if (!isStarted_) return false;
        if (share_ || isPicking_) return share_ != nullptr;
        isPicking_ = true;
        generation = generation_;
    }
    KannuCallEngine* engine = handle_->engine;
    bool picked = false;
    std::exception_ptr failure;
    try {
        picked = screen_->start(
            [share, engine](const ScreenPicture& picture) {
                std::lock_guard lock(share->mutex);
                if (share->isLive) {
                    send(engine, picture.width, picture.height, picture.stride, picture.pixels);
                } else if (!share->hasEnded && picture.width > 0 && picture.height > 0) {
                    const std::size_t row = std::size_t(picture.width) * 4;
                    auto pixels = std::make_shared<std::vector<std::uint8_t>>(row * picture.height);
                    for (int y = 0; y < picture.height; ++y)
                        std::memcpy(pixels->data() + y * row,
                                    picture.pixels + std::size_t(y) * picture.stride, row);
                    share->early = ScreenFrame{picture.width, picture.height, std::move(pixels)};
                }
            },
            [this, share] { worker_->post([this, share] { sourceEnded(share); }); });
    } catch (...) {
        failure = std::current_exception();
    }
    bool callEnded = false;
    {
        std::lock_guard lock(mutex_);
        isPicking_ = false;
        callEnded = generation != generation_;
        if (!callEnded && picked && !failure) share_ = share;
    }
    pickEnded_.notify_all();
    if (callEnded) {
        if (picked) screen_->stop();
        return false;
    }
    if (failure) std::rethrow_exception(failure);
    if (!picked) throw Error(Error::Code::screenNotPicked, "nothing was picked");
    kannu_call_engine_share_start(engine);
    bool ended = false;
    {
        std::lock_guard lock(share->mutex);
        ended = share->hasEnded;
        if (!ended) {
            share->isLive = true;
            if (share->early)
                send(engine, share->early->width, share->early->height, share->early->width * 4,
                     share->early->pixels->data());
            share->early.reset();
        }
    }
    if (!ended) return true;
    // The source ended before the share went out.
    {
        std::lock_guard lock(mutex_);
        if (share_ == share) share_.reset();
    }
    kannu_call_engine_share_stop(engine);
    screen_->stop();
    return false;
}

void WebRTCCallEngine::stopScreenShare() {
    if (endShare()) screen_->stop();
}

void WebRTCCallEngine::setShareSettings(const ShareSettings& settings) {
    const auto quality = engineQuality(settings.quality);
    std::lock_guard lock(settingsMutex_);
    kannu_call_engine_set_share(handle_->engine, quality,
                                settings.priority == ShareSettings::Priority::sharpness
                                    ? KANNU_CALL_SHARE_SHARPNESS
                                    : KANNU_CALL_SHARE_MOVEMENT);
    if (screen_) screen_->setRate(int(kannu_call_share_limits(quality).pictures_per_second));
}

// A stop that reaches the source before its start has begun ends nothing there, so it is told
// until the start has returned.
void WebRTCCallEngine::endPick() {
    std::unique_lock lock(mutex_);
    while (isPicking_) {
        lock.unlock();
        screen_->stop();
        lock.lock();
        pickEnded_.wait_for(lock, std::chrono::milliseconds(50), [this] { return !isPicking_; });
    }
}

bool WebRTCCallEngine::endShare() {
    std::shared_ptr<Share> ended;
    {
        std::lock_guard lock(mutex_);
        ended = std::move(share_);
    }
    if (!ended) return false;
    {
        std::lock_guard lock(ended->mutex);
        ended->isLive = false;
        ended->hasEnded = true;
    }
    kannu_call_engine_share_stop(handle_->engine);
    return true;
}

void WebRTCCallEngine::sourceEnded(const std::shared_ptr<Share>& share) {
    {
        std::lock_guard lock(share->mutex);
        if (share->hasEnded) return;
        share->hasEnded = true;
        // A share not yet live is ended where it would go live.
        if (!share->isLive) return;
        share->isLive = false;
    }
    {
        std::lock_guard lock(mutex_);
        if (share_ != share) return;
        share_.reset();
    }
    kannu_call_engine_share_stop(handle_->engine);
    screen_->stop();
    listeners_->screens->deliver({CallScreenUpdate::Kind::shareEnded, "", false});
}

std::unique_ptr<Subscription> WebRTCCallEngine::screenUpdates(
    std::function<void(const CallScreenUpdate&)> onUpdate) {
    return listeners_->screens->add(std::move(onUpdate));
}

std::unique_ptr<Subscription> WebRTCCallEngine::screenFrames(
    const std::string& link, std::function<void(const ScreenFrame&)> onFrame) {
    std::lock_guard watching(listeners_->engineMutex);
    std::shared_ptr<kannu::Listeners<ScreenFrame>> readers;
    {
        std::lock_guard lock(listeners_->framesMutex);
        auto& slot = listeners_->frames[link];
        if (!slot) slot = std::make_shared<kannu::Listeners<ScreenFrame>>();
        readers = slot;
    }
    auto reader = readers->add(std::move(onFrame));
    // Hands over the newest picture at once, through onPicture, which takes framesMutex.
    kannu_call_engine_watch_screen(handle_->engine, link.c_str(), 1);
    return std::make_unique<Watching>(std::move(reader), listeners_, link);
}

std::optional<WebRTCCallEngine::AudioCounters> WebRTCCallEngine::audioCounters(
    const std::string& link) {
    AudioCounters counters;
    if (kannu_call_engine_audio_counters(handle_->engine, link.c_str(), &counters.packetsSent,
                                         &counters.packetsReceived,
                                         &counters.played) != KANNU_CALL_OK)
        return std::nullopt;
    return counters;
}

std::optional<WebRTCCallEngine::ShareCounters> WebRTCCallEngine::shareCounters(
    const std::string& link) {
    KannuCallShareCounters counted{};
    if (kannu_call_engine_share_counters(handle_->engine, link.c_str(), &counted) != KANNU_CALL_OK)
        return std::nullopt;
    return ShareCounters{counted.pictures, int(counted.width), int(counted.height),
                         int(counted.bits_per_second),
                         counted.priority == KANNU_CALL_SHARE_SHARPNESS
                             ? ShareSettings::Priority::sharpness
                             : ShareSettings::Priority::movement,
                         int(counted.most.pictures_per_second),
                         int(counted.most.bits_per_second), counted.keeps_rate != 0};
}

std::optional<bool> WebRTCCallEngine::isPlaying(const std::string& link) {
    int playing = 0;
    if (kannu_call_engine_is_playing(handle_->engine, link.c_str(), &playing) != KANNU_CALL_OK)
        return std::nullopt;
    return playing != 0;
}

std::vector<std::string> WebRTCCallEngine::openLinks() {
    std::lock_guard lock(mutex_);
    return {open_.begin(), open_.end()};
}

}  // namespace kannu
