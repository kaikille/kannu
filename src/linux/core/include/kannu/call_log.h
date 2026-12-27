#pragma once

#include <cstdint>
#include <filesystem>
#include <fstream>
#include <functional>
#include <memory>
#include <mutex>
#include <string>

namespace kannu {

// A file that VoiceRoom::setLog and KannuClient::setLog write to, for finding out why a link did
// not come up, as CallLog is on the Mac. The lines name accounts by the first digits of their keys
// and the moments they joined, so src/docs/development.md says which builds keep one. A file that
// cannot be written loses the lines and nothing else.
class CallLog {
public:
    // A file longer than that is cut to its last half as it is opened.
    static constexpr std::uintmax_t mostBytes = 2'000'000;

    explicit CallLog(const std::filesystem::path& file, std::uintmax_t longest = mostBytes);

    // Both from any thread.
    void note(const std::string& line);
    // Empties the file. Lines that come later are kept again.
    void forget();

    // For setLog: writes to that log, and is empty without one.
    static std::function<void(const std::string&)> lines(std::shared_ptr<CallLog> log);

private:
    const std::filesystem::path file_;
    std::mutex mutex_;
    std::ofstream stream_;
};

}  // namespace kannu
