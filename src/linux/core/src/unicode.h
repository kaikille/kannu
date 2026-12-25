#pragma once

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <iterator>
#include <string_view>

// What the library reads of Unicode by itself, since Linux and Windows share no library for it.
namespace kannu::unicode {

struct Range {
    std::uint32_t first;
    std::uint32_t last;
};

// The ranges are in order.
template <std::size_t count>
bool isIn(const Range (&ranges)[count], std::uint32_t code) {
    const auto range = std::ranges::lower_bound(ranges, code, {}, &Range::last);
    return range != std::end(ranges) && range->first <= code;
}

struct Character {
    static constexpr std::uint32_t invalid = 0xffffffff;

    std::uint32_t code = invalid;
    std::size_t length = 1;
};

// The character that begins at this byte of a UTF-8 text, as RFC 3629 has it: no overlong form, no
// surrogate, nothing past U+10FFFF.
inline Character characterAt(std::string_view text, std::size_t at) {
    const auto byte = [&](std::size_t index) {
        return at + index < text.size() ? static_cast<unsigned char>(text[at + index]) : 0u;
    };
    const std::uint32_t first = byte(0);
    if (first < 0x80) return {first, 1};
    if (first < 0xc2 || first > 0xf4) return {};
    const std::size_t length = first < 0xe0 ? 2 : first < 0xf0 ? 3 : 4;
    std::uint32_t code = first & (0x7f >> length);
    for (std::size_t index = 1; index < length; ++index) {
        if ((byte(index) & 0xc0) != 0x80) return {};
        code = code << 6 | (byte(index) & 0x3f);
    }
    const bool isOverlong = code < (length == 3 ? 0x800u : length == 4 ? 0x10000u : 0x80u);
    if (isOverlong || (code >= 0xd800 && code <= 0xdfff) || code > 0x10ffff) return {};
    return {code, length};
}

inline bool isUtf8(std::string_view text) {
    for (std::size_t at = 0; at < text.size();) {
        const Character character = characterAt(text, at);
        if (character.code == Character::invalid) return false;
        at += character.length;
    }
    return true;
}

}  // namespace kannu::unicode
