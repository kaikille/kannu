#pragma once

#include <ctime>
#include <filesystem>
#include <fstream>
#include <mutex>
#include <string>

namespace kannu {

// A file that VoiceRoom::setLog and KannuClient::setLog write to, for finding out why a link did
// not come up, as CallLog is on the Mac. For debug builds only: the lines name accounts by the
// first digits of their keys and the moments they joined. A file that cannot be written loses the
// lines and nothing else.
class CallLog {
public:
    explicit CallLog(const std::filesystem::path& file) {
        std::error_code ignored;
        std::filesystem::create_directories(file.parent_path(), ignored);
        stream_.open(file, std::ios::app);
        std::filesystem::permissions(
            file, std::filesystem::perms::owner_read | std::filesystem::perms::owner_write, ignored);
    }

    // From any thread.
    void note(const std::string& line) {
        const std::time_t now = std::time(nullptr);
        std::lock_guard lock(mutex_);
        std::tm* const utc = std::gmtime(&now);
        char stamp[32] = "";
        if (utc) std::strftime(stamp, sizeof stamp, "%Y-%m-%dT%H:%M:%SZ", utc);
        stream_ << stamp << ' ' << line << std::endl;
    }

private:
    std::mutex mutex_;
    std::ofstream stream_;
};

}  // namespace kannu
