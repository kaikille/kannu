#include "kannu/call_log.h"

#include <ctime>
#include <iterator>
#include <utility>

namespace kannu {

namespace fs = std::filesystem;

namespace {

void shorten(const fs::path& file, std::uintmax_t longest) {
    std::error_code error;
    const auto size = fs::file_size(file, error);
    if (error || size <= longest) return;
    std::string rest;
    {
        std::ifstream stream(file, std::ios::binary);
        stream.seekg(static_cast<std::streamoff>(size - longest / 2));
        // The cut goes through a line.
        std::getline(stream, rest);
        rest.assign(std::istreambuf_iterator<char>(stream), {});
    }
    std::ofstream(file, std::ios::binary | std::ios::trunc) << rest;
}

}  // namespace

CallLog::CallLog(const fs::path& file, std::uintmax_t longest) : file_(file) {
    std::error_code ignored;
    fs::create_directories(file.parent_path(), ignored);
    shorten(file, longest);
    stream_.open(file, std::ios::app);
    fs::permissions(file, fs::perms::owner_read | fs::perms::owner_write, ignored);
}

void CallLog::note(const std::string& line) {
    const std::time_t now = std::time(nullptr);
    std::lock_guard lock(mutex_);
    std::tm* const utc = std::gmtime(&now);
    char stamp[32] = "";
    if (utc) std::strftime(stamp, sizeof stamp, "%Y-%m-%dT%H:%M:%SZ", utc);
    stream_ << stamp << ' ' << line << std::endl;
}

// Not deleted: Windows deletes no file that is open, here or in a Kannu that is closing.
void CallLog::forget() {
    std::lock_guard lock(mutex_);
    std::ofstream(file_, std::ios::trunc);
}

std::function<void(const std::string&)> CallLog::lines(std::shared_ptr<CallLog> log) {
    if (!log) return {};
    return [log = std::move(log)](const std::string& line) { log->note(line); };
}

}  // namespace kannu
