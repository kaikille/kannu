#include "kannu/win/win_http_relay_socket.h"

#include <windows.h>
#include <winhttp.h>

#include <array>
#include <atomic>
#include <deque>
#include <mutex>
#include <optional>
#include <utility>

namespace kannu::win {

namespace {

constexpr int stepTimeout = 10000;
// Short enough that a relay whose first address stays silent is reached at its second within the
// time the transport gives a connection.
constexpr int connectTimeout = 3000;
constexpr std::size_t maxMessageSize = 1 << 20;

std::string failure(const char* what, DWORD error) {
    return std::string(what) + " failed with Windows error " + std::to_string(error);
}

std::wstring wide(const std::string& utf8) {
    const int size = static_cast<int>(utf8.size());
    std::wstring text(MultiByteToWideChar(CP_UTF8, 0, utf8.data(), size, nullptr, 0), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, utf8.data(), size, text.data(), static_cast<int>(text.size()));
    return text;
}

struct Address {
    bool isSecure = false;
    std::wstring host;
    INTERNET_PORT port = 0;
    std::wstring path;
};

std::optional<Address> read(const std::string& url) {
    Address address;
    std::string rest;
    if (url.starts_with("wss://")) {
        address.isSecure = true;
        rest = "https" + url.substr(3);
    } else if (url.starts_with("ws://")) {
        rest = "http" + url.substr(2);
    } else {
        return std::nullopt;
    }
    const std::wstring text = wide(rest);
    URL_COMPONENTS parts{};
    parts.dwStructSize = sizeof parts;
    parts.dwHostNameLength = parts.dwUrlPathLength = parts.dwExtraInfoLength =
        static_cast<DWORD>(-1);
    if (!WinHttpCrackUrl(text.c_str(), 0, 0, &parts)) return std::nullopt;
    address.host.assign(parts.lpszHostName, parts.dwHostNameLength);
    address.port = parts.nPort;
    address.path.assign(parts.lpszUrlPath, parts.dwUrlPathLength);
    address.path.append(parts.lpszExtraInfo, parts.dwExtraInfoLength);
    return address;
}

class WinHttpRelaySocket final : public RelaySocket,
                                 public std::enable_shared_from_this<WinHttpRelaySocket> {
public:
    explicit WinHttpRelaySocket(Events events) : events_(std::move(events)) {}

    void open(const std::string& url);
    void send(std::string text) override;
    void next() override { receive(); }
    void cancel() override { end(std::nullopt); }

private:
    // The context of a handle: it keeps the socket until WinHTTP has closed the handle.
    using Keeper = std::shared_ptr<WinHttpRelaySocket>;

    // How far the receive under way is.
    enum class Receiving {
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
        HINTERNET webSocket = nullptr;
    };

    static HINTERNET session();
    static void CALLBACK onStatus(HINTERNET handle, DWORD_PTR context, DWORD status, void* info,
                                  DWORD length);
    static void close(const Handles& handles);

    std::string start(const Address& address);
    void upgrade();
    void receive();
    void received(const WINHTTP_WEB_SOCKET_STATUS& status);
    // Whether the message goes on, so that another receive has to follow. After false the next
    // receive may already be under way on another thread.
    bool take(const WINHTTP_WEB_SOCKET_STATUS& status);
    void write();
    void written();
    void end(std::optional<std::string> reason);
    // Runs body with the handles, unless the socket has ended. No lock is held meanwhile,
    // since WinHTTP may call back before a call returns, so an end during body leaves closing
    // the handles to this.
    template <typename Body>
    void use(Body body);
    // Stores a handle made inside use, before the first call that may call back. Null for null.
    HINTERNET keep(HINTERNET Handles::* place, HINTERNET made);

    const Events events_;
    std::mutex mutex_;
    Handles handles_;
    int uses_ = 0;
    bool isOver_ = false;
    // What is still to be sent, the message WinHTTP is sending first. It sends one at a time.
    std::deque<std::string> outgoing_;
    std::atomic<Receiving> receiving_ = Receiving::waits;
    // Touched by the one receive under way.
    WINHTTP_WEB_SOCKET_STATUS status_{};
    std::array<char, 16384> buffer_{};
    std::string message_;
};

// One for the program and never closed, so no socket outlives it.
HINTERNET WinHttpRelaySocket::session() {
    static const HINTERNET shared = [] {
        const HINTERNET made =
            WinHttpOpen(nullptr, WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY, WINHTTP_NO_PROXY_NAME,
                        WINHTTP_NO_PROXY_BYPASS, WINHTTP_FLAG_ASYNC);
        if (!made) return made;
        // A connection cancelled in its TLS handshake ends only at the limit on receiving, though
        // its handle is freed at once. An open WebSocket may stay silent for longer than that.
        WinHttpSetTimeouts(made, stepTimeout, connectTimeout, stepTimeout, stepTimeout);
        // Tries IPv4 beside an IPv6 address that does not answer. Windows before 1903 has no such
        // option and tries one after the other.
        BOOL isFallbackFast = TRUE;
        WinHttpSetOption(made, WINHTTP_OPTION_IPV6_FAST_FALLBACK, &isFallbackFast,
                         sizeof isFallbackFast);
        // Where Windows knows no TLS 1.3 the call fails, and 1.2 goes alone.
        DWORD protocols = WINHTTP_FLAG_SECURE_PROTOCOL_TLS1_2 | WINHTTP_FLAG_SECURE_PROTOCOL_TLS1_3;
        if (!WinHttpSetOption(made, WINHTTP_OPTION_SECURE_PROTOCOLS, &protocols,
                              sizeof protocols)) {
            protocols = WINHTTP_FLAG_SECURE_PROTOCOL_TLS1_2;
            WinHttpSetOption(made, WINHTTP_OPTION_SECURE_PROTOCOLS, &protocols, sizeof protocols);
        }
        WinHttpSetStatusCallback(
            made, onStatus, WINHTTP_CALLBACK_FLAG_ALL_COMPLETIONS | WINHTTP_CALLBACK_FLAG_HANDLES,
            0);
        return made;
    }();
    return shared;
}

void WinHttpRelaySocket::open(const std::string& url) {
    const auto address = read(url);
    if (!address) return end("not the address of a relay");
    const std::string problem = start(*address);
    if (!problem.empty()) end(problem);
}

// Sends the request that asks for a WebSocket. Empty when it is on its way.
std::string WinHttpRelaySocket::start(const Address& address) {
    std::string problem;
    use([&](const Handles&) {
        const auto failed = [&](const char* what) { problem = failure(what, GetLastError()); };
        if (!session()) return failed("WinHttpOpen");
        const HINTERNET connection =
            keep(&Handles::connection,
                 WinHttpConnect(session(), address.host.c_str(), address.port, 0));
        if (!connection) return failed("WinHttpConnect");
        const HINTERNET request =
            keep(&Handles::request,
                 WinHttpOpenRequest(connection, L"GET", address.path.c_str(), nullptr,
                                    WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES,
                                    address.isSecure ? WINHTTP_FLAG_SECURE : 0));
        if (!request) return failed("WinHttpOpenRequest");
        auto keeper = std::make_unique<Keeper>(shared_from_this());
        auto context = reinterpret_cast<DWORD_PTR>(keeper.get());
        if (!WinHttpSetOption(request, WINHTTP_OPTION_CONTEXT_VALUE, &context, sizeof context))
            return failed("Setting the context");
        keeper.release();
        DWORD disabled =
            WINHTTP_DISABLE_COOKIES | WINHTTP_DISABLE_REDIRECTS | WINHTTP_DISABLE_AUTHENTICATION;
        if (!WinHttpSetOption(request, WINHTTP_OPTION_DISABLE_FEATURE, &disabled, sizeof disabled))
            return failed("Turning cookies, redirects and logins off");
        if (!WinHttpSetOption(request, WINHTTP_OPTION_UPGRADE_TO_WEB_SOCKET, nullptr, 0))
            return failed("Asking for a WebSocket");
        if (!WinHttpSendRequest(request, WINHTTP_NO_ADDITIONAL_HEADERS, 0, WINHTTP_NO_REQUEST_DATA,
                                0, 0, context))
            return failed("WinHttpSendRequest");
    });
    return problem;
}

void WinHttpRelaySocket::upgrade() {
    std::string problem;
    bool isConnected = false;
    use([&](const Handles& handles) {
        DWORD status = 0;
        DWORD size = sizeof status;
        if (!WinHttpQueryHeaders(handles.request,
                                 WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
                                 WINHTTP_HEADER_NAME_BY_INDEX, &status, &size,
                                 WINHTTP_NO_HEADER_INDEX)) {
            problem = failure("Reading the answer", GetLastError());
            return;
        }
        if (status != HTTP_STATUS_SWITCH_PROTOCOLS) {
            problem = "it answered with HTTP status " + std::to_string(status);
            return;
        }
        auto keeper = std::make_unique<Keeper>(shared_from_this());
        if (!keep(&Handles::webSocket,
                  WinHttpWebSocketCompleteUpgrade(handles.request,
                                                  reinterpret_cast<DWORD_PTR>(keeper.get())))) {
            problem = failure("WinHttpWebSocketCompleteUpgrade", GetLastError());
            return;
        }
        keeper.release();
        isConnected = true;
    });
    if (!problem.empty()) return end(problem);
    if (isConnected) events_.onConnected();
}

// Receives until a whole text message came or WinHTTP has to wait for more. A callback that comes
// before the call returns only leaves its status here: receiving again from inside it would put
// every piece of a message, or every binary message, on the stack.
void WinHttpRelaySocket::receive() {
    do {
        receiving_ = Receiving::called;
        DWORD error = NO_ERROR;
        use([&](const Handles& handles) {
            // Set only on a handle that is not asynchronous. The callback has them here.
            DWORD count = 0;
            WINHTTP_WEB_SOCKET_BUFFER_TYPE type{};
            error = WinHttpWebSocketReceive(handles.webSocket, buffer_.data(),
                                            static_cast<DWORD>(buffer_.size()), &count, &type);
        });
        if (error != NO_ERROR) return end(failure("WinHttpWebSocketReceive", error));
        if (receiving_.exchange(Receiving::waits) != Receiving::completed) return;
    } while (take(status_));
}

void WinHttpRelaySocket::received(const WINHTTP_WEB_SOCKET_STATUS& status) {
    status_ = status;
    if (receiving_.exchange(Receiving::completed) == Receiving::called) return;
    if (take(status)) receive();
}

bool WinHttpRelaySocket::take(const WINHTTP_WEB_SOCKET_STATUS& status) {
    if (status.eBufferType == WINHTTP_WEB_SOCKET_CLOSE_BUFFER_TYPE) {
        end("it closed the connection");
        return false;
    }
    if (message_.size() + status.dwBytesTransferred > maxMessageSize) {
        end("it sent a message over 1 MB");
        return false;
    }
    message_.append(buffer_.data(), status.dwBytesTransferred);
    if (status.eBufferType == WINHTTP_WEB_SOCKET_UTF8_MESSAGE_BUFFER_TYPE) {
        events_.onText(std::exchange(message_, {}));
        return false;
    }
    if (status.eBufferType == WINHTTP_WEB_SOCKET_BINARY_MESSAGE_BUFFER_TYPE) message_.clear();
    return true;
}

void WinHttpRelaySocket::send(std::string text) {
    {
        std::lock_guard lock(mutex_);
        if (isOver_) return;
        outgoing_.push_back(std::move(text));
        if (outgoing_.size() > 1) return;
    }
    write();
}

void WinHttpRelaySocket::write() {
    DWORD error = NO_ERROR;
    use([&](const Handles& handles) {
        std::string* text = nullptr;
        {
            std::lock_guard lock(mutex_);
            text = &outgoing_.front();
        }
        error = WinHttpWebSocketSend(handles.webSocket, WINHTTP_WEB_SOCKET_UTF8_MESSAGE_BUFFER_TYPE,
                                     text->data(), static_cast<DWORD>(text->size()));
    });
    if (error != NO_ERROR) end(failure("WinHttpWebSocketSend", error));
}

void WinHttpRelaySocket::written() {
    {
        std::lock_guard lock(mutex_);
        outgoing_.pop_front();
        if (outgoing_.empty()) return;
    }
    write();
}

void WinHttpRelaySocket::end(std::optional<std::string> reason) {
    Handles ended;
    {
        std::lock_guard lock(mutex_);
        if (isOver_) return;
        isOver_ = true;
        if (uses_ == 0) ended = std::exchange(handles_, {});
    }
    close(ended);
    if (reason) events_.onClosed(std::move(*reason));
}

template <typename Body>
void WinHttpRelaySocket::use(Body body) {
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

HINTERNET WinHttpRelaySocket::keep(HINTERNET Handles::* place, HINTERNET made) {
    std::lock_guard lock(mutex_);
    handles_.*place = made;
    return made;
}

void WinHttpRelaySocket::close(const Handles& handles) {
    for (const HINTERNET handle : {handles.webSocket, handles.request, handles.connection})
        if (handle) WinHttpCloseHandle(handle);
}

void CALLBACK WinHttpRelaySocket::onStatus(HINTERNET, DWORD_PTR context, DWORD status, void* info,
                                           DWORD) {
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
        DWORD error = NO_ERROR;
        self->use([&](const Handles& handles) {
            if (!WinHttpReceiveResponse(handles.request, nullptr)) error = GetLastError();
        });
        if (error != NO_ERROR) self->end(failure("WinHttpReceiveResponse", error));
        break;
    }
    case WINHTTP_CALLBACK_STATUS_HEADERS_AVAILABLE:
        self->upgrade();
        break;
    case WINHTTP_CALLBACK_STATUS_READ_COMPLETE:
        self->received(*static_cast<const WINHTTP_WEB_SOCKET_STATUS*>(info));
        break;
    case WINHTTP_CALLBACK_STATUS_WRITE_COMPLETE:
        self->written();
        break;
    case WINHTTP_CALLBACK_STATUS_REQUEST_ERROR:
        self->end(failure("The connection",
                          static_cast<const WINHTTP_ASYNC_RESULT*>(info)->dwError));
        break;
    default:
        break;
    }
}

}  // namespace

RelaySocketFactory winHttpRelaySockets() {
    return [](const std::string& url, RelaySocket::Events events) -> std::shared_ptr<RelaySocket> {
        auto socket = std::make_shared<WinHttpRelaySocket>(std::move(events));
        socket->open(url);
        return socket;
    };
}

}  // namespace kannu::win
