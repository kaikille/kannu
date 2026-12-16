#pragma once

#include <cstdlib>
#include <filesystem>
#include <random>
#include <stdexcept>
#include <string>

#include "kannu/configuration.h"

namespace kannu::test {

// A new folder under the system's temporary folder, of mode 700 where the system has modes,
// removed with everything in it.
class TemporaryFolder {
public:
    TemporaryFolder() {
#ifdef _WIN32
        std::random_device random;
        for (int attempt = 0; path_.empty(); ++attempt) {
            const std::filesystem::path candidate = std::filesystem::temp_directory_path() /
                                                    ("kannu-test-" + std::to_string(random()));
            if (std::filesystem::create_directory(candidate)) {
                path_ = Configuration::canonicalPath(candidate.string());
            } else if (attempt == 100) {
                throw std::runtime_error("no new temporary folder");
            }
        }
#else
        std::string pattern =
            (std::filesystem::temp_directory_path() / "kannu-test-XXXXXX").string();
        if (!mkdtemp(pattern.data())) throw std::runtime_error("mkdtemp failed");
        path_ = Configuration::canonicalPath(pattern);
#endif
    }
    ~TemporaryFolder() {
        std::error_code ignored;
        std::filesystem::remove_all(path_, ignored);
    }
    TemporaryFolder(const TemporaryFolder&) = delete;
    TemporaryFolder& operator=(const TemporaryFolder&) = delete;

    const std::filesystem::path& path() const { return path_; }

    // A configuration whose storage root is a new folder in here.
    Configuration configuration(const std::string& name) const {
        Configuration configuration;
        configuration.rootPath = (path_ / name).string();
        std::filesystem::create_directory(configuration.rootPath);
        return configuration;
    }

private:
    std::filesystem::path path_;
};

}  // namespace kannu::test
