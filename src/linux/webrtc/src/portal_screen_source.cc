// The desktop's screen picker and capture behind kannu_call_portal_*: xdg-desktop-portal's
// ScreenCast through WebRTC's PipeWire capturer. The portal shows the desktop's own picker, so
// Kannu never lists windows itself, as SystemScreenSource.swift does with the Mac's picker.

#include <gio/gio.h>

#include <condition_variable>
#include <cstdlib>
#include <cstring>
#include <functional>
#include <memory>
#include <mutex>
#include <string>
#include <thread>

#include "kannu_webrtc.h"
#include "modules/desktop_capture/desktop_capture_options.h"
#include "modules/desktop_capture/desktop_capturer.h"
#include "modules/desktop_capture/desktop_frame.h"
#include "modules/desktop_capture/linux/wayland/base_capturer_pipewire.h"
#include "modules/desktop_capture/linux/wayland/shared_screencast_stream.h"
#include "modules/portal/portal_request_response.h"

#define KANNU_EXPORT extern "C" __attribute__((visibility("default")))

namespace {

using webrtc::DesktopCapturer;
using webrtc::xdg_portal::RequestResponse;


enum class Answer { none, picked, nothingPicked, failed };

class PortalCapturer;

}  // namespace

struct KannuCallPortal final : DesktopCapturer::Callback {
    void (*onPicture)(void* context, const KannuCallPicture* picture) = nullptr;
    void (*onEnd)(void* context) = nullptr;
    void* context = nullptr;

    KannuCallStatus start(char** error);
    void stop();
    void setRate(uint32_t rate);
    void close();

    // On the portal's thread.
    void answered(RequestResponse result);
    void ended();
    void OnCaptureResult(DesktopCapturer::Result result,
                         std::unique_ptr<webrtc::DesktopFrame> frame) override;

private:
    void run();
    // Runs work on the portal's thread and waits for it.
    void onThread(const std::function<void()>& work);
    void begin();
    void teardown();
    bool probeFailed();
    static gboolean probeEnd(gpointer self);

    // Guards answer_, detail_, hasEnded_, rate_ and the making of thread_.
    std::mutex mutex_;
    std::condition_variable answeredCondition_;
    Answer answer_ = Answer::none;
    std::string detail_;
    bool hasEnded_ = false;
    uint32_t rate_ = 30;

    // The portal's thread runs a GLib loop of its own, so the portal's D-Bus answers arrive
    // whatever the app's main loop is. It runs from the first start to close.
    GMainContext* mainContext_ = nullptr;
    GMainLoop* loop_ = nullptr;
    std::thread thread_;

    // Only on the portal's thread.
    webrtc::scoped_refptr<webrtc::SharedScreenCastStream> stream_;
    std::unique_ptr<PortalCapturer> capturer_;
    GSource* watchdog_ = nullptr;
    bool isProbing_ = false;
    DesktopCapturer::Result probed_ = DesktopCapturer::Result::SUCCESS;
};

namespace {

// WebRTC's capturer, which also tells the portal object the picker's answer and the end of the
// session, such as when the person stops the share from the desktop's own controls.
class PortalCapturer final : public webrtc::BaseCapturerPipeWire {
public:
    PortalCapturer(const webrtc::DesktopCaptureOptions& options, KannuCallPortal& portal)
        : BaseCapturerPipeWire(options, webrtc::CaptureType::kAnyScreenContent),
          portal_(portal) {}

    void OnScreenCastRequestResult(RequestResponse result, uint32_t stream_node_id,
                                   int fd) override {
        BaseCapturerPipeWire::OnScreenCastRequestResult(result, stream_node_id, fd);
        portal_.answered(result);
    }

    void OnScreenCastSessionClosed() override {
        BaseCapturerPipeWire::OnScreenCastSessionClosed();
        portal_.ended();
    }

private:
    KannuCallPortal& portal_;
};

char* copied(const std::string& text) {
    char* out = static_cast<char*>(std::malloc(text.size() + 1));
    if (out) std::memcpy(out, text.c_str(), text.size() + 1);
    return out;
}

}  // namespace

KannuCallStatus KannuCallPortal::start(char** error) {
    stop();
    if (!DesktopCapturer::IsRunningUnderWayland()) {
        if (error) *error = copied("the desktop is not a Wayland session");
        return KANNU_CALL_NO_SCREEN;
    }
    {
        std::lock_guard lock(mutex_);
        if (!thread_.joinable()) {
            mainContext_ = g_main_context_new();
            loop_ = g_main_loop_new(mainContext_, FALSE);
            thread_ = std::thread([this] { run(); });
        }
        answer_ = Answer::none;
        detail_.clear();
        hasEnded_ = false;
    }
    onThread([this] { begin(); });
    Answer answer;
    std::string detail;
    {
        std::unique_lock lock(mutex_);
        answeredCondition_.wait(lock, [this] { return answer_ != Answer::none; });
        answer = answer_;
        detail = detail_;
    }
    if (answer == Answer::picked) return KANNU_CALL_OK;
    stop();
    if (answer == Answer::nothingPicked) return KANNU_CALL_NOTHING_PICKED;
    if (error) *error = copied(detail);
    return KANNU_CALL_NO_SCREEN;
}

void KannuCallPortal::stop() {
    {
        // Another thread's start may be making it.
        std::lock_guard lock(mutex_);
        if (!thread_.joinable()) return;
    }
    onThread([this] { teardown(); });
}

void KannuCallPortal::setRate(uint32_t rate) {
    {
        std::lock_guard lock(mutex_);
        rate_ = rate;
        if (answer_ != Answer::picked) return;
    }
    onThread([this, rate] {
        if (capturer_) capturer_->SetMaxFrameRate(rate);
    });
}

void KannuCallPortal::close() {
    stop();
    if (!thread_.joinable()) return;
    g_main_context_invoke(
        mainContext_,
        [](gpointer loop) -> gboolean {
            g_main_loop_quit(static_cast<GMainLoop*>(loop));
            return G_SOURCE_REMOVE;
        },
        loop_);
    thread_.join();
    g_main_loop_unref(loop_);
    g_main_context_unref(mainContext_);
}

void KannuCallPortal::run() {
    g_main_context_push_thread_default(mainContext_);
    g_main_loop_run(loop_);
    g_main_context_pop_thread_default(mainContext_);
}

void KannuCallPortal::onThread(const std::function<void()>& work) {
    if (std::this_thread::get_id() == thread_.get_id()) return work();
    struct Call {
        const std::function<void()>* work;
        std::mutex mutex;
        std::condition_variable doneCondition;
        bool done = false;
    } call{&work};
    g_main_context_invoke(
        mainContext_,
        [](gpointer data) -> gboolean {
            auto* call = static_cast<Call*>(data);
            (*call->work)();
            std::lock_guard lock(call->mutex);
            call->done = true;
            call->doneCondition.notify_all();
            return G_SOURCE_REMOVE;
        },
        &call);
    std::unique_lock lock(call.mutex);
    call.doneCondition.wait(lock, [&call] { return call.done; });
}

// Makes the capturer and brings up the picker.
void KannuCallPortal::begin() {
    webrtc::DesktopCaptureOptions options;
    options.set_allow_pipewire(true);
    options.set_prefer_cursor_embedded(true);
    stream_ = webrtc::SharedScreenCastStream::CreateDefault();
    options.set_screencast_stream(stream_);
    capturer_ = std::make_unique<PortalCapturer>(options, *this);
    // Each picture as PipeWire delivers it, so a screen that stands still sends none.
    capturer_->SendFramesImmediately(true);
    capturer_->Start(this);
}

// The stream first, so no picture arrives while the capturer goes.
void KannuCallPortal::teardown() {
    {
        std::lock_guard lock(mutex_);
        hasEnded_ = true;
        if (answer_ == Answer::none) {
            answer_ = Answer::nothingPicked;
            answeredCondition_.notify_all();
        }
    }
    if (watchdog_) {
        g_source_destroy(watchdog_);
        g_source_unref(watchdog_);
        watchdog_ = nullptr;
    }
    if (stream_) stream_->StopScreenCastStream();
    capturer_.reset();
    stream_ = nullptr;
}

void KannuCallPortal::answered(RequestResponse result) {
    Answer answer = Answer::failed;
    std::string detail = "the desktop portal refused the screen cast";
    if (result == RequestResponse::kSuccess) {
        if (probeFailed()) {
            detail = "the screen cast's PipeWire stream did not start";
        } else {
            answer = Answer::picked;
            // The capturer tells of a closed session but not of a stream that failed, which a
            // capture it makes shows.
            watchdog_ = g_timeout_source_new_seconds(1);
            g_source_set_callback(watchdog_, &KannuCallPortal::probeEnd, this, nullptr);
            g_source_attach(watchdog_, mainContext_);
        }
    } else if (result == RequestResponse::kUserCancelled) {
        answer = Answer::nothingPicked;
    }
    std::lock_guard lock(mutex_);
    if (answer_ != Answer::none) return;
    answer_ = answer;
    detail_ = detail;
    if (answer == Answer::picked) capturer_->SetMaxFrameRate(rate_);
    answeredCondition_.notify_all();
}

void KannuCallPortal::ended() {
    {
        std::lock_guard lock(mutex_);
        if (hasEnded_ || answer_ != Answer::picked) return;
        hasEnded_ = true;
    }
    if (onEnd) onEnd(context);
}

bool KannuCallPortal::probeFailed() {
    isProbing_ = true;
    capturer_->CaptureFrame();
    isProbing_ = false;
    return probed_ == DesktopCapturer::Result::ERROR_PERMANENT;
}

gboolean KannuCallPortal::probeEnd(gpointer self) {
    auto* portal = static_cast<KannuCallPortal*>(self);
    if (portal->capturer_ && portal->probeFailed()) portal->ended();
    return G_SOURCE_CONTINUE;
}

void KannuCallPortal::OnCaptureResult(DesktopCapturer::Result result,
                                      std::unique_ptr<webrtc::DesktopFrame> frame) {
    // A capture the portal's thread asks for only tells whether the stream still runs; the
    // pictures come from PipeWire's thread.
    if (std::this_thread::get_id() == thread_.get_id()) {
        if (isProbing_) probed_ = result;
        return;
    }
    if (result != DesktopCapturer::Result::SUCCESS || !frame || !frame->data() || !onPicture)
        return;
    const KannuCallPicture picture{uint32_t(frame->size().width()),
                                   uint32_t(frame->size().height()), uint32_t(frame->stride()),
                                   frame->data()};
    onPicture(context, &picture);
}

KANNU_EXPORT KannuCallPortal* kannu_call_portal_new(void (*on_picture)(void* context,
                                                                       const KannuCallPicture*),
                                                    void (*on_end)(void* context),
                                                    void* context) {
    auto* portal = new KannuCallPortal();
    portal->onPicture = on_picture;
    portal->onEnd = on_end;
    portal->context = context;
    return portal;
}

KANNU_EXPORT KannuCallStatus kannu_call_portal_start(KannuCallPortal* portal, char** error) {
    return portal->start(error);
}

KANNU_EXPORT void kannu_call_portal_stop(KannuCallPortal* portal) {
    portal->stop();
}

KANNU_EXPORT void kannu_call_portal_set_rate(KannuCallPortal* portal,
                                             uint32_t pictures_per_second) {
    portal->setRate(pictures_per_second);
}

KANNU_EXPORT void kannu_call_portal_free(KannuCallPortal* portal) {
    if (!portal) return;
    portal->close();
    delete portal;
}
