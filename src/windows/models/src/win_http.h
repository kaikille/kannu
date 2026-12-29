#pragma once

#include <windows.h>
#include <winhttp.h>

#include <optional>
#include <string>

namespace kannu::win {

// Where a request goes, out of an http:// or https:// address.
struct HttpAddress {
    bool isSecure = false;
    std::wstring host;
    INTERNET_PORT port = 0;
    std::wstring path;
};

// Empty for what is no such address.
std::optional<HttpAddress> httpAddress(const std::string& url);

// Opens a session for requests that call back, one for the program and never closed, so that no
// request outlives it. Null when Windows refuses, with the reason in GetLastError. The name, which
// may be null, is what a request says it comes from.
HINTERNET openHttpSession(const wchar_t* userAgent, WINHTTP_STATUS_CALLBACK onStatus);

// No cookies, no redirects and no logins.
bool turnExtrasOff(HINTERNET request);

}  // namespace kannu::win
