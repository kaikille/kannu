#include "win_http.h"

#include "wide.h"

namespace kannu::win {

namespace {

constexpr int stepTimeout = 10000;
// Short enough that a relay whose first address stays silent is reached at its second within the
// time the transport gives a connection.
constexpr int connectTimeout = 3000;

}  // namespace

std::optional<HttpAddress> httpAddress(const std::string& url) {
    const std::wstring text = wide(url);
    URL_COMPONENTS parts{};
    parts.dwStructSize = sizeof parts;
    parts.dwHostNameLength = parts.dwUrlPathLength = parts.dwExtraInfoLength =
        static_cast<DWORD>(-1);
    if (!WinHttpCrackUrl(text.c_str(), 0, 0, &parts)) return std::nullopt;
    HttpAddress address;
    address.isSecure = parts.nScheme == INTERNET_SCHEME_HTTPS;
    address.host.assign(parts.lpszHostName, parts.dwHostNameLength);
    address.port = parts.nPort;
    address.path.assign(parts.lpszUrlPath, parts.dwUrlPathLength);
    address.path.append(parts.lpszExtraInfo, parts.dwExtraInfoLength);
    return address;
}

HINTERNET openHttpSession(const wchar_t* userAgent, WINHTTP_STATUS_CALLBACK onStatus) {
    const HINTERNET made =
        WinHttpOpen(userAgent, WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY, WINHTTP_NO_PROXY_NAME,
                    WINHTTP_NO_PROXY_BYPASS, WINHTTP_FLAG_ASYNC);
    if (!made) return made;
    // A connection cancelled in its TLS handshake ends only at the limit on receiving, though its
    // handle is freed at once. An open WebSocket may stay silent for longer than that.
    WinHttpSetTimeouts(made, stepTimeout, connectTimeout, stepTimeout, stepTimeout);
    // Tries IPv4 beside an IPv6 address that does not answer. Windows before 1903 has no such
    // option and tries one after the other.
    BOOL isFallbackFast = TRUE;
    WinHttpSetOption(made, WINHTTP_OPTION_IPV6_FAST_FALLBACK, &isFallbackFast,
                     sizeof isFallbackFast);
    // Where Windows knows no TLS 1.3 the call fails, and 1.2 goes alone.
    DWORD protocols = WINHTTP_FLAG_SECURE_PROTOCOL_TLS1_2 | WINHTTP_FLAG_SECURE_PROTOCOL_TLS1_3;
    if (!WinHttpSetOption(made, WINHTTP_OPTION_SECURE_PROTOCOLS, &protocols, sizeof protocols)) {
        protocols = WINHTTP_FLAG_SECURE_PROTOCOL_TLS1_2;
        WinHttpSetOption(made, WINHTTP_OPTION_SECURE_PROTOCOLS, &protocols, sizeof protocols);
    }
    WinHttpSetStatusCallback(
        made, onStatus, WINHTTP_CALLBACK_FLAG_ALL_COMPLETIONS | WINHTTP_CALLBACK_FLAG_HANDLES, 0);
    return made;
}

bool turnExtrasOff(HINTERNET request) {
    DWORD disabled =
        WINHTTP_DISABLE_COOKIES | WINHTTP_DISABLE_REDIRECTS | WINHTTP_DISABLE_AUTHENTICATION;
    return WinHttpSetOption(request, WINHTTP_OPTION_DISABLE_FEATURE, &disabled, sizeof disabled);
}

}  // namespace kannu::win
