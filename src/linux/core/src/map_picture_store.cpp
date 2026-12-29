#include "kannu/map_picture_store.h"

#include <algorithm>
#include <charconv>
#include <chrono>
#include <fstream>
#include <iterator>
#include <system_error>
#include <utility>
#include <vector>

#include "storage.h"

namespace kannu {

namespace {

namespace fs = std::filesystem;

constexpr const char* firstLine = "kannu map picture 1";

std::int64_t systemSeconds() {
    return std::chrono::duration_cast<std::chrono::seconds>(
               std::chrono::system_clock::now().time_since_epoch())
        .count();
}

std::optional<std::int64_t> number(std::string_view text) {
    std::int64_t value = 0;
    const auto [end, error] = std::from_chars(text.data(), text.data() + text.size(), value);
    if (error == std::errc::result_out_of_range) return MapPictureStore::maxLifetime;
    return error == std::errc() ? std::optional(value) : std::nullopt;
}

// By the header's max-age.
std::int64_t lifetime(std::string cacheControl) {
    std::ranges::transform(cacheControl, cacheControl.begin(), [](char letter) {
        return letter >= 'A' && letter <= 'Z' ? static_cast<char>(letter - 'A' + 'a') : letter;
    });
    constexpr std::string_view name = "max-age=";
    auto at = cacheControl.find(name);
    // Not the end of s-maxage's, which is for a server between.
    while (at != std::string::npos && at > 0 && cacheControl[at - 1] != ' ' &&
           cacheControl[at - 1] != ',')
        at = cacheControl.find(name, at + 1);
    if (at == std::string::npos) return MapPictureStore::minLifetime;
    const auto age = number(std::string_view(cacheControl).substr(at + name.size()));
    return std::clamp(age.value_or(0), MapPictureStore::minLifetime, MapPictureStore::maxLifetime);
}

// A header's value takes one line of the file.
std::string line(std::string text) {
    std::erase_if(text, [](char letter) { return letter == '\n' || letter == '\r'; });
    return text;
}

void replace(std::string& text, std::string_view name, int value) {
    if (const auto at = text.find(name); at != std::string::npos)
        text.replace(at, name.size(), std::to_string(value));
}

}  // namespace

MapPictureStore::MapPictureStore(const std::string& folder, std::string address,
                                 std::uintmax_t limit, Clock now)
    : folder_(storage::fromUtf8(folder)),
      address_(std::move(address)),
      limit_(limit),
      now_(now ? std::move(now) : systemSeconds) {}

std::string MapPictureStore::address(const MapPicture& picture) const {
    std::string address = address_;
    replace(address, "{z}", picture.zoom);
    replace(address, "{x}", picture.x);
    replace(address, "{y}", picture.y);
    return address;
}

fs::path MapPictureStore::file(const MapPicture& picture) const {
    return folder_ / (std::to_string(picture.zoom) + "-" + std::to_string(picture.x) + "-" +
                      std::to_string(picture.y));
}

std::optional<MapPictureStore::Kept> MapPictureStore::find(const MapPicture& picture) {
    if (folder_.empty()) return std::nullopt;
    const fs::path path = file(picture);
    std::ifstream stream(path, std::ios::binary);
    std::string first;
    std::string address;
    std::string until;
    Kept kept;
    if (!std::getline(stream, first) || first != firstLine || !std::getline(stream, address) ||
        address != line(address_) || !std::getline(stream, until) ||
        !std::getline(stream, kept.etag) || !std::getline(stream, kept.lastModified))
        return std::nullopt;
    kept.bytes.assign(std::istreambuf_iterator<char>(stream), {});
    // A clock that was ahead does not keep it for longer.
    const std::int64_t left = number(until).value_or(0) - now_();
    kept.isFresh = left > 0 && left <= maxLifetime;
    std::error_code error;
    fs::last_write_time(path, fs::file_time_type::clock::now(), error);
    return kept;
}

void MapPictureStore::keep(const MapPicture& picture, const std::string& bytes,
                           const Headers& headers) {
    write(picture, {bytes, headers.etag, headers.lastModified, true}, headers.cacheControl);
}

void MapPictureStore::renew(const MapPicture& picture, const Headers& headers) {
    auto kept = find(picture);
    if (!kept) return;
    if (!headers.etag.empty()) kept->etag = headers.etag;
    if (!headers.lastModified.empty()) kept->lastModified = headers.lastModified;
    write(picture, *kept, headers.cacheControl);
}

void MapPictureStore::write(const MapPicture& picture, const Kept& kept,
                            const std::string& cacheControl) {
    if (folder_.empty()) return;
    std::error_code error;
    fs::create_directories(folder_, error);
#ifndef _WIN32
    fs::permissions(folder_, fs::perms::owner_all, fs::perm_options::replace, error);
#endif
    const fs::path path = file(picture);
    fs::path whole = path;
    whole += ".new";
    {
        std::ofstream stream(whole, std::ios::binary | std::ios::trunc);
        stream << firstLine << "\n"
               << line(address_) << "\n"
               << now_() + lifetime(cacheControl) << "\n"
               << line(kept.etag) << "\n"
               << line(kept.lastModified) << "\n"
               << kept.bytes;
        stream.close();
        if (!stream) {
            fs::remove(whole, error);
            return;
        }
    }
    const auto before = fs::file_size(path, error);
    const std::uintmax_t replaced = error ? 0 : before;
    const auto after = fs::file_size(whole, error);
    fs::rename(whole, path, error);
    if (error) {
        fs::remove(whole, error);
        return;
    }
    if (used_) used_ = *used_ - std::min(replaced, *used_) + after;
    makeRoom();
}

void MapPictureStore::makeRoom() {
    if (used_ && *used_ <= limit_) return;
    struct File {
        fs::file_time_type usedAt;
        std::uintmax_t size;
        fs::path path;
    };
    std::vector<File> files;
    std::uintmax_t used = 0;
    for (const auto& path : storage::entries(folder_)) {
        std::error_code error;
        const auto size = fs::file_size(path, error);
        if (error) continue;
        files.push_back({fs::last_write_time(path, error), size, path});
        used += size;
    }
    if (used > limit_) {
        std::ranges::sort(files, {}, &File::usedAt);
        // Some room to spare, so that the next picture does not look at them all again.
        for (const auto& each : files) {
            if (used <= limit_ / 10 * 9) break;
            std::error_code error;
            if (fs::remove(each.path, error)) used -= each.size;
        }
    }
    used_ = used;
}

void MapPictureStore::clear() {
    storage::erase(folder_);
    used_.reset();
}

}  // namespace kannu
