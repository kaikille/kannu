#include <mutex>
#include <string>
#include <utility>

#include "kannu/models.h"
#include "kannu/screen_source.h"
#include "kannu_webrtc.h"

namespace kannu {

// What the portal calls back into, set by start and cleared by stop.
struct PortalScreenSource::Handlers {
    std::mutex mutex;
    std::function<void(const ScreenPicture&)> onPicture;
    std::function<void()> onEnded;

    static void picture(void* context, const KannuCallPicture* picture) {
        auto* handlers = static_cast<Handlers*>(context);
        std::lock_guard lock(handlers->mutex);
        if (handlers->onPicture)
            handlers->onPicture({int(picture->width), int(picture->height), int(picture->stride),
                                 picture->pixels});
    }

    static void ended(void* context) {
        auto* handlers = static_cast<Handlers*>(context);
        std::function<void()> onEnded;
        {
            std::lock_guard lock(handlers->mutex);
            onEnded = std::move(handlers->onEnded);
        }
        if (onEnded) onEnded();
    }
};

PortalScreenSource::PortalScreenSource()
    : handlers_(std::make_unique<Handlers>()),
      portal_(kannu_call_portal_new(&Handlers::picture, &Handlers::ended, handlers_.get())) {}

PortalScreenSource::~PortalScreenSource() {
    kannu_call_portal_free(portal_);
}

bool PortalScreenSource::start(std::function<void(const ScreenPicture&)> onPicture,
                               std::function<void()> onEnded) {
    stop();
    {
        std::lock_guard lock(handlers_->mutex);
        handlers_->onPicture = std::move(onPicture);
        handlers_->onEnded = std::move(onEnded);
    }
    char* error = nullptr;
    const KannuCallStatus status = kannu_call_portal_start(portal_, &error);
    std::string detail = error ? error : "";
    kannu_call_string_free(error);
    if (status == KANNU_CALL_OK) return true;
    stop();
    if (status == KANNU_CALL_NOTHING_PICKED) return false;
    throw Error(Error::Code::screenUnavailable, detail);
}

void PortalScreenSource::stop() {
    kannu_call_portal_stop(portal_);
    std::lock_guard lock(handlers_->mutex);
    handlers_->onPicture = nullptr;
    handlers_->onEnded = nullptr;
}

void PortalScreenSource::setRate(int picturesPerSecond) {
    kannu_call_portal_set_rate(portal_, std::uint32_t(picturesPerSecond));
}

}  // namespace kannu
