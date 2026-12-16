#include "kannu/configuration.h"

#include <cstdlib>
#include <filesystem>
#include <stdexcept>

namespace kannu {

std::vector<std::string> Configuration::defaultRelays() {
    return {"wss://relay.primal.net"};
}

std::vector<std::string> Configuration::defaultDiscoveryRelays() {
    auto relays = defaultRelays();
    relays.insert(relays.end(), {"wss://relay.damus.io", "wss://nos.lol", "wss://purplepag.es"});
    return relays;
}

std::vector<std::string> Configuration::defaultStunServers() {
    return {"stun:stun.cloudflare.com:3478"};
}

std::vector<std::string> Configuration::defaultGuestRelays() {
    return {"wss://relay.primal.net", "wss://nos.lol", "wss://nostr.mom",
            "wss://raspi5.tailfe8ffc.ts.net"};
}

namespace {

namespace fs = std::filesystem;

// Marmot C reads paths as UTF-8, which on Windows is not the narrow encoding of fs::path.
std::string utf8(const fs::path& path) {
    const std::u8string text = path.u8string();
    return std::string(text.begin(), text.end());
}

fs::path fromUtf8(const std::string& text) {
    return fs::path(std::u8string(text.begin(), text.end()));
}

}  // namespace

Configuration Configuration::standard(const std::string& testRelay) {
    fs::path data;
#ifdef _WIN32
    // Windows lets only its user, SYSTEM and administrators into a user's LOCALAPPDATA.
    if (const wchar_t* local = _wgetenv(L"LOCALAPPDATA"); local && fs::path(local).is_absolute()) {
        data = local;
    } else {
        throw std::runtime_error("LOCALAPPDATA is not an absolute path");
    }
#else
    // The XDG Base Directory spec ignores a relative XDG_DATA_HOME.
    if (const char* xdg = std::getenv("XDG_DATA_HOME"); xdg && xdg[0] == '/') {
        data = xdg;
    } else if (const char* home = std::getenv("HOME"); home && home[0] == '/') {
        data = fs::path(home) / ".local" / "share";
    } else {
        throw std::runtime_error("neither XDG_DATA_HOME nor HOME is an absolute path");
    }
#endif
    const fs::path kannu = data / "kannu";
    const fs::path root = kannu / (testRelay.empty() ? "marmot" : "marmot-test");
    fs::create_directories(root);
#ifndef _WIN32
    fs::permissions(kannu, fs::perms::owner_all, fs::perm_options::replace);
    fs::permissions(root, fs::perms::owner_all, fs::perm_options::replace);
#endif
    Configuration configuration;
    configuration.rootPath = canonicalPath(utf8(root));
    if (!testRelay.empty()) {
        configuration.relays = {testRelay};
        configuration.inboxRelays = {testRelay};
        configuration.discoveryRelays = {testRelay};
        configuration.guestRelays = {testRelay};
        configuration.keychainService = std::string(keychainServiceName) + ".test";
        configuration.allowsLoopbackRelays = isOnThisDevice(testRelay);
    }
    return configuration;
}

bool Configuration::isOnThisDevice(const std::string& relay) {
    const auto scheme = relay.find("://");
    if (scheme == std::string::npos) return false;
    const auto start = scheme + 3;
    const auto end = relay.find_first_of(":/?#", start);
    const std::string host = relay.substr(start, end == std::string::npos ? end : end - start);
    return host == "127.0.0.1" || host == "localhost";
}

std::string Configuration::canonicalPath(const std::string& path) {
    std::error_code error;
    const fs::path resolved = fs::canonical(fromUtf8(path), error);
    return error ? path : utf8(resolved);
}

}  // namespace kannu
