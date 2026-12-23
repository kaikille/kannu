#pragma once

#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>
#include <vector>

namespace kannu::test {

// Every file under the folder whose name or bytes hold one of the texts, with the text's number.
inline std::vector<std::string> filesNaming(const std::filesystem::path& folder,
                                            const std::vector<std::string>& texts) {
    std::vector<std::string> found;
    for (const auto& entry : std::filesystem::recursive_directory_iterator(folder)) {
        const std::string name = entry.path().filename().string();
        std::string held = name + '\n';
        if (entry.is_regular_file()) {
            std::ifstream stream(entry.path(), std::ios::binary);
            held.append(std::istreambuf_iterator<char>(stream), {});
        }
        for (std::size_t i = 0; i < texts.size(); ++i)
            if (held.find(texts[i]) != std::string::npos)
                found.push_back(name + " holds text " + std::to_string(i));
    }
    return found;
}

}  // namespace kannu::test
