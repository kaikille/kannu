#include "kannu/win/win_http_picture_fetcher.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <cstdlib>
#include <memory>
#include <mutex>
#include <optional>
#include <utility>

#include "wide.h"
#include "win_http.h"

namespace kannu::win {

namespace {

// Empty when the answer has no such header.
std::string header(HINTERNET request, DWORD which) {
    DWORD size = 0;
    WinHttpQueryHeaders(request, which, WINHTTP_HEADER_NAME_BY_INDEX, WINHTTP_NO_OUTPUT_BUFFER,
                        &size, WINHTTP_NO_HEADER_INDEX);
    if (GetLastError() != ERROR_INSUFFICIENT_BUFFER) return {};
    std::wstring text(size / sizeof(wchar_t), L'\0');
    if (!WinHttpQueryHeaders(request, which, WINHTTP_HEADER_NAME_BY_INDEX, text.data(), &size,
                             WINHTTP_NO_HEADER_INDEX))
        return {};
    // Without the zero at the end.
    text.resize(size / sizeof(wchar_t));
    std::string narrow;
    // What is no ASCII has no meaning in any of the headers read here.
    for (const wchar_t each : text) narrow += each < 0x80 ? static_cast<char>(each) : '?';
    return narrow;
}

// Empty for what is no whole number.
std::optional<long long> number(const std::string& text) {
    char* end = nullptr;
    const long long value = std::strtoll(text.c_str(), &end, 10);
    if (text.empty() || *end || value < 0) return std::nullopt;
    return value;
}

class Download final : public std::enable_shared_from_this<Download> {
public:
    explicit Download(std::function<void(PictureAnswer)> onAnswer)
        : onAnswer_(std::move(onAnswer)) {}

    void start(const PictureRequest& asked) {
        bool isSent = false;
        if (const auto address = httpAddress(asked.address))
            use([&](const Handles&) { isSent = send(*address, asked); });
        if (!isSent) finish();
    }
    void cancel() { end(); }

private:
    // The context of the request's handle: it keeps the download until WinHTTP has closed it.
    using Keeper = std::shared_ptr<Download>;

    // How far the read under way is.
    enum class Reading {
        // The call has not returned.
        called,
        // It has, and the callback is still to come.
        waits,
        // The callback came before the call returned.
        completed,
    };

    struct Handles {
        HINTERNET connection = nullptr;
        HINTERNET request = nullptr;
    };

    static HINTERNET session();
    static void CALLBACK onStatus(HINTERNET handle, DWORD_PTR context, DWORD status, void* info,
                                  DWORD length);
    static void close(const Handles& handles) {
        for (const HINTERNET handle : {handles.request, handles.connection})
            if (handle) WinHttpCloseHandle(handle);
    }

    bool send(const HttpAddress& address, const PictureRequest& asked);
    bool readHeaders();
    void read();
    void hasRead(DWORD count);
    // Whether another read has to follow.
    bool take(DWORD count);
    // Hands over the answer as far as it came.
    void finish() {
        if (end()) onAnswer_(std::move(answer_));
    }
    // False when it had ended already.
    bool end();
    // Runs body with the handles, unless the download has ended. No lock is held meanwhile, since
    // WinHTTP may call back before a call returns, so an end during body leaves closing the
    // handles to this.
    template <typename Body>
    void use(Body body);
    // Stores a handle made inside use, before the first call that may call back. Null for null.
    HINTERNET keep(HINTERNET Handles::* place, HINTERNET made) {
        std::lock_guard lock(mutex_);
        handles_.*place = made;
        return made;
    }

    const std::function<void(PictureAnswer)> onAnswer_;
    std::mutex mutex_;
    Handles handles_;
    int uses_ = 0;
    bool isOver_ = false;
    std::atomic<Reading> reading_ = Reading::waits;
    // Touched by the one call under way.
    DWORD count_ = 0;
    std::array<char, 16384> buffer_{};
    PictureAnswer answer_;
    // As the server announced it, empty when it did not.
    std::optional<long long> length_;
};

HINTERNET Download::session() {
    static const HINTERNET shared =
        openHttpSession(wide(MapPictures::userAgent).c_str(), onStatus);
    return shared;
}

// Whether the request is on its way.
bool Download::send(const HttpAddress& address, const PictureRequest& asked) {
    if (!session()) return false;
    const HINTERNET connection = keep(
        &Handles::connection, WinHttpConnect(session(), address.host.c_str(), address.port, 0));
    if (!connection) return false;
    const HINTERNET request =
        keep(&Handles::request,
             WinHttpOpenRequest(connection, L"GET", address.path.c_str(), nullptr,
                                WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES,
                                address.isSecure ? WINHTTP_FLAG_SECURE : 0));
    if (!request) return false;
    auto keeper = std::make_unique<Keeper>(shared_from_this());
    auto context = reinterpret_cast<DWORD_PTR>(keeper.get());
    if (!WinHttpSetOption(request, WINHTTP_OPTION_CONTEXT_VALUE, &context, sizeof context))
        return false;
    keeper.release();
    if (!turnExtrasOff(request)) return false;
    // The first is for each piece of the answer, the second for all of its headers.
    DWORD limit = static_cast<DWORD>(asked.answerLimit.count());
    WinHttpSetOption(request, WINHTTP_OPTION_RECEIVE_TIMEOUT, &limit, sizeof limit);
    WinHttpSetOption(request, WINHTTP_OPTION_RECEIVE_RESPONSE_TIMEOUT, &limit, sizeof limit);
    for (const auto& [name, value] : {std::pair("If-None-Match: ", asked.etag),
                                      std::pair("If-Modified-Since: ", asked.lastModified)})
        if (!value.empty() &&
            !WinHttpAddRequestHeaders(request, wide(name + value).c_str(), static_cast<DWORD>(-1),
                                      WINHTTP_ADDREQ_FLAG_ADD))
            return false;
    return WinHttpSendRequest(request, WINHTTP_NO_ADDITIONAL_HEADERS, 0, WINHTTP_NO_REQUEST_DATA, 0,
                              0, context);
}

bool Download::readHeaders() {
    bool isRead = false;
    use([&](const Handles& handles) {
        DWORD status = 0;
        DWORD size = sizeof status;
        isRead = WinHttpQueryHeaders(handles.request,
                                     WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
                                     WINHTTP_HEADER_NAME_BY_INDEX, &status, &size,
                                     WINHTTP_NO_HEADER_INDEX);
        if (!isRead) return;
        answer_.status = static_cast<int>(status);
        answer_.headers.cacheControl = header(handles.request, WINHTTP_QUERY_CACHE_CONTROL);
        answer_.headers.etag = header(handles.request, WINHTTP_QUERY_ETAG);
        answer_.headers.lastModified = header(handles.request, WINHTTP_QUERY_LAST_MODIFIED);
        // The other form of it, a date, counts as none.
        if (const auto wait = number(header(handles.request, WINHTTP_QUERY_RETRY_AFTER)))
            answer_.retryAfter = static_cast<int>(std::min<long long>(*wait, 86'400));
        length_ = number(header(handles.request, WINHTTP_QUERY_CONTENT_LENGTH));
    });
    return isRead;
}

// Reads until the answer is whole or WinHTTP has to wait for more. A callback that comes before the
// call returns only leaves its count here: reading again from inside it would put every piece on
// the stack.
void Download::read() {
    do {
        reading_ = Reading::called;
        bool isCalled = false;
        use([&](const Handles& handles) {
            isCalled = WinHttpReadData(handles.request, buffer_.data(),
                                       static_cast<DWORD>(buffer_.size()), nullptr);
        });
        if (!isCalled) return finish();
        if (reading_.exchange(Reading::waits) != Reading::completed) return;
    } while (take(count_));
}

void Download::hasRead(DWORD count) {
    count_ = count;
    if (reading_.exchange(Reading::completed) == Reading::called) return;
    if (take(count)) read();
}

bool Download::take(DWORD count) {
    if (count == 0) {
        // WinHTTP says nothing of a connection that closed early. An answer of 304 may give the
        // length of the picture it does not send.
        answer_.isWhole = answer_.status == HTTP_STATUS_NOT_MODIFIED || !length_ ||
                          *length_ == static_cast<long long>(answer_.bytes.size());
        finish();
        return false;
    }
    if (answer_.bytes.size() + count > MapPictures::maxBytes) {
        answer_.isTooBig = true;
        answer_.bytes.clear();
        finish();
        return false;
    }
    answer_.bytes.append(buffer_.data(), count);
    return true;
}

bool Download::end() {
    Handles ended;
    {
        std::lock_guard lock(mutex_);
        if (isOver_) return false;
        isOver_ = true;
        if (uses_ == 0) ended = std::exchange(handles_, {});
    }
    close(ended);
    return true;
}

template <typename Body>
void Download::use(Body body) {
    Handles handles;
    {
        std::lock_guard lock(mutex_);
        if (isOver_) return;
        ++uses_;
        handles = handles_;
    }
    body(handles);
    Handles ended;
    {
        std::lock_guard lock(mutex_);
        --uses_;
        if (isOver_ && uses_ == 0) ended = std::exchange(handles_, {});
    }
    close(ended);
}

void CALLBACK Download::onStatus(HINTERNET, DWORD_PTR context, DWORD status, void*, DWORD length) {
    // The session and a connection have no context.
    auto* keeper = reinterpret_cast<Keeper*>(context);
    if (!keeper) return;
    if (status == WINHTTP_CALLBACK_STATUS_HANDLE_CLOSING) {
        delete keeper;
        return;
    }
    const Keeper self = *keeper;
    switch (status) {
    case WINHTTP_CALLBACK_STATUS_SENDREQUEST_COMPLETE: {
        bool isCalled = false;
        self->use([&](const Handles& handles) {
            isCalled = WinHttpReceiveResponse(handles.request, nullptr);
        });
        if (!isCalled) self->finish();
        break;
    }
    case WINHTTP_CALLBACK_STATUS_HEADERS_AVAILABLE:
        if (self->readHeaders())
            self->read();
        else
            self->finish();
        break;
    case WINHTTP_CALLBACK_STATUS_READ_COMPLETE:
        self->hasRead(length);
        break;
    case WINHTTP_CALLBACK_STATUS_REQUEST_ERROR:
        self->finish();
        break;
    default:
        break;
    }
}

}  // namespace

PictureFetcher winHttpPictureFetcher() {
    return [](PictureRequest request, auto onAnswer) -> std::shared_ptr<void> {
        const auto download = std::make_shared<Download>(std::move(onAnswer));
        download->start(request);
        // Its last owner ends the request.
        return {nullptr, [download](void*) { download->cancel(); }};
    };
}

}  // namespace kannu::win
