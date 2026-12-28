#pragma once

#include <cstdint>
#include <filesystem>
#include <functional>
#include <optional>
#include <string>

#include "kannu/map_place.h"

namespace kannu {

// The map's pictures on this device, in a folder that only the user can read, as the server of the
// pictures asks: each for the time its headers gave, and with what asks for it anew. The pictures
// used the longest ago go once there are too many. A folder that is empty or cannot be read or
// written keeps nothing and says nothing. Used from one thread at a time.
class MapPictureStore {
public:
    static constexpr std::uintmax_t defaultLimit = 50'000'000;
    // How long one is kept without a longer time from the server, in seconds.
    static constexpr std::int64_t minLifetime = 7 * 24 * 3600;
    static constexpr std::int64_t maxLifetime = 365 * 24 * 3600;
    // OpenStreetMap's own server.
    static constexpr const char* defaultAddress = "https://tile.openstreetmap.org/{z}/{x}/{y}.png";

    // What a server says of a picture in the headers of its answer, each empty for one it left out.
    struct Headers {
        std::string cacheControl;
        std::string etag;
        std::string lastModified;
    };
    struct Kept {
        std::string bytes;
        std::string etag;
        std::string lastModified;
        // False once the server is to be asked whether there is a newer one.
        bool isFresh = false;
    };
    // Seconds since 1970.
    using Clock = std::function<std::int64_t()>;

    // address has {z}, {x} and {y} for the picture. What was kept from another one is not found.
    MapPictureStore(const std::string& folder, std::string address,
                    std::uintmax_t limit = defaultLimit, Clock now = {});

    std::string address(const MapPicture& picture) const;
    std::optional<Kept> find(const MapPicture& picture);
    void keep(const MapPicture& picture, const std::string& bytes, const Headers& headers);
    // The server has no newer one than the one kept here.
    void renew(const MapPicture& picture, const Headers& headers);
    // Deletes every picture.
    void clear();

private:
    std::filesystem::path file(const MapPicture& picture) const;
    void write(const MapPicture& picture, const Kept& kept, const std::string& cacheControl);
    void makeRoom();

    const std::filesystem::path folder_;
    const std::string address_;
    const std::uintmax_t limit_;
    const Clock now_;
    // How much the folder holds. Empty until it was looked at.
    std::optional<std::uintmax_t> used_;
};

}  // namespace kannu
