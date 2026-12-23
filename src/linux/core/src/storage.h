#pragma once

#include <cstddef>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <optional>
#include <set>
#include <string>
#include <system_error>
#include <vector>

#include "json.h"
#include "kannu/models.h"

// Marmot C's storage directory as files, and the mark a sign-out leaves beside it. Header-only,
// so Windows needs no new source for it.
namespace kannu::storage {

namespace fs = std::filesystem;

// Marmot C reads paths as UTF-8, which on Windows is not the narrow encoding of fs::path.
inline std::string utf8(const fs::path& path) {
    const std::u8string text = path.u8string();
    return std::string(text.begin(), text.end());
}

inline fs::path fromUtf8(const std::string& text) {
    return fs::path(std::u8string(text.begin(), text.end()));
}

inline std::vector<fs::path> entries(const fs::path& directory) {
    std::vector<fs::path> found;
    std::error_code error;
    for (fs::directory_iterator at(directory, error), end; !error && at != end;
         at.increment(error))
        found.push_back(at->path());
    return found;
}

// Deletes all the directory holds, but not itself, and goes on past what cannot be deleted, such
// as a file another program holds open on Windows. The number of entries left.
inline std::size_t erase(const fs::path& directory) {
    std::size_t left = 0;
    for (const auto& entry : entries(directory)) {
        std::error_code error;
        if (fs::is_directory(fs::symlink_status(entry, error))) left += erase(entry);
        fs::remove(entry, error);
        if (error) ++left;
    }
    return left;
}

// What Marmot C keeps of an account lies in accounts/ under the account's id. Its list leaves out
// an account whose record it cannot read, and reports no error.
struct AccountFolders {
    // With a record or messages.
    std::set<std::string> whole;
    // Of an account that was being added when the app ended, with nothing of a chat. Marmot C
    // neither lists nor removes one, and its key may be in the keyring.
    std::set<std::string> halfMade;
};

// Throws where they cannot be read, so that nobody takes them for none.
inline AccountFolders accountFolders(const fs::path& root) {
    AccountFolders found;
    const fs::path accounts = root / "accounts";
    if (!fs::exists(accounts)) return found;
    for (const auto& folder : fs::directory_iterator(accounts)) {
        const std::string name = utf8(folder.path().filename());
        bool isHalfMade = folder.is_directory() && name.size() == 64 &&
                          name.find_first_not_of("0123456789abcdef") == std::string::npos;
        if (isHalfMade)
            for (const auto& entry : fs::directory_iterator(folder))
                isHalfMade = isHalfMade && entry.path().filename() == ".account-setup.json";
        (isHalfMade ? found.halfMade : found.whole).insert(name);
    }
    return found;
}

inline fs::path recordOf(const fs::path& root, const std::string& id) {
    return root / "accounts" / id / "account.json";
}

// Gives a half-made account the record it lacks, as one that is signed out, which Marmot C lists
// and can remove together with its key.
inline void writeSignedOutRecord(const fs::path& root, const std::string& id) {
    std::ofstream stream(recordOf(root, id), std::ios::binary | std::ios::trunc);
    stream << R"({"label":")" << id << R"(","account_id_hex":")" << id
           << R"(","local_signing":true,"external_signing":false,"signed_out":true,)"
           << R"("unlinked":false})";
}

// True when a record was still there. One that Marmot C did not take would make the account one
// that cannot be read.
inline bool removeRecord(const fs::path& root, const std::string& id) {
    std::error_code error;
    return fs::remove(recordOf(root, id), error);
}

// Marmot C lists a key its store did not delete here, and tries again when it opens.
inline bool hasKeyToDelete(const fs::path& root) {
    for (const auto& entry : entries(root)) {
        std::error_code error;
        if (!fs::is_directory(fs::symlink_status(entry, error))) continue;
        if (entry.filename() == ".pending-credential-cleanups" ? !entries(entry).empty()
                                                               : hasKeyToDelete(entry))
            return true;
    }
    return false;
}

// What signing out could not do, until the person has read it. The file lies beside the storage,
// which the sign-out deletes, and names no account. Nothing here throws, since the account may
// be gone by then.
class SignOutMark {
public:
    explicit SignOutMark(const std::string& rootPath) : file_(fromUtf8(rootPath + ".sign-out")) {}

    // Empty when no sign-out is unread. A mark that cannot be read counts as an interrupted one.
    std::optional<SignOutResult> read() const {
        std::error_code error;
        if (!fs::exists(file_, error)) return std::nullopt;
        std::ifstream stream(file_, std::ios::binary);
        const std::string text{std::istreambuf_iterator<char>(stream), {}};
        const auto fields = json::parse(text);
        if (!fields) return SignOutResult::interrupted();
        SignOutResult result;
        const auto count = [&](const char* name, int& value) {
            const auto* field = fields->member(name);
            const double* number = field ? field->number() : nullptr;
            if (!number || *number < 0 || *number > 1e6) return false;
            value = int(*number);
            return true;
        };
        const auto flag = [&](const char* name, bool& value) {
            const auto* field = fields->member(name);
            const bool* boolean = field ? field->boolean() : nullptr;
            if (boolean) value = *boolean;
            return boolean != nullptr;
        };
        const bool isWhole = count("groupsNotLeft", result.groupsNotLeft) &&
                             count("groupsOfOtherDevice", result.groupsOfOtherDevice) &&
                             flag("isKeyPackageLeft", result.isKeyPackageLeft) &&
                             flag("areDevicesNotReached", result.areDevicesNotReached) &&
                             flag("isRemoved", result.isRemoved) &&
                             flag("isInterrupted", result.isInterrupted);
        return isWhole ? result : SignOutResult::interrupted();
    }

    bool write(const SignOutResult& result) const {
        const auto flag = [](bool value) { return value ? "true" : "false"; };
        fs::path whole = file_;
        whole += ".new";
        std::error_code error;
        {
            std::ofstream stream(whole, std::ios::binary | std::ios::trunc);
            stream << "{\"groupsNotLeft\":" << result.groupsNotLeft
                   << ",\"groupsOfOtherDevice\":" << result.groupsOfOtherDevice
                   << ",\"isKeyPackageLeft\":" << flag(result.isKeyPackageLeft)
                   << ",\"areDevicesNotReached\":" << flag(result.areDevicesNotReached)
                   << ",\"isRemoved\":" << flag(result.isRemoved)
                   << ",\"isInterrupted\":" << flag(result.isInterrupted) << "}";
            stream.close();
            if (!stream) {
                fs::remove(whole, error);
                return false;
            }
        }
        fs::rename(whole, file_, error);
        return !error;
    }

    void clear() const {
        std::error_code error;
        fs::remove(file_, error);
    }

private:
    fs::path file_;
};

}  // namespace kannu::storage
