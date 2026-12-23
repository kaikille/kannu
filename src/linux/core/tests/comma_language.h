#pragma once

#include <clocale>
#include <cstring>
#include <string>

namespace kannu::test {

// Sets a language that writes a decimal comma for as long as it lives, as Qt sets the system's for
// the whole process, when the system has one.
class CommaLanguage {
public:
    CommaLanguage() : before_(std::setlocale(LC_ALL, nullptr)) {
        for (const char* name : {"fi_FI.UTF-8", "de_DE.UTF-8", "fr_FR.UTF-8", "fi-FI", "de-DE"}) {
            isSet_ = std::setlocale(LC_ALL, name) &&
                     std::strcmp(std::localeconv()->decimal_point, ",") == 0;
            if (isSet_) return;
        }
        std::setlocale(LC_ALL, before_.c_str());
    }
    ~CommaLanguage() { std::setlocale(LC_ALL, before_.c_str()); }
    CommaLanguage(const CommaLanguage&) = delete;
    CommaLanguage& operator=(const CommaLanguage&) = delete;

    bool isSet() const { return isSet_; }

private:
    std::string before_;
    bool isSet_ = false;
};

}  // namespace kannu::test
