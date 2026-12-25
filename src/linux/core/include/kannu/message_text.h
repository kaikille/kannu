#pragma once

#include <cstddef>
#include <string>
#include <string_view>
#include <vector>

#include "kannu/models.h"

namespace kannu {

// A stretch of a message's text. One with an address is a link that opens it.
struct MessagePart {
    std::string text;
    std::string address;

    bool operator==(const MessagePart&) const = default;
};

// Past these an address is no link, as on the Mac.
inline constexpr std::size_t mostLinks = 100;

// A message's text as it was written, in parts. The text is another person's, so only an http or
// https address that is written out in full and opens as it reads becomes a link.
std::vector<MessagePart> messageParts(std::string_view text);

// A message as the chat shows it.
struct MessageRow : ChatMessage {
    // Whether the date stands above it: it is the first of a day later than every day above it, in
    // this device's time zone. The group's own events begin none, since their time is when this
    // device saw them.
    bool startsDay = false;

    bool operator==(const MessageRow&) const = default;
};

// The messages from the one with this id on, or all of them when it is not there.
std::vector<MessageRow> messageRows(const std::vector<ChatMessage>& messages,
                                    const std::string& first = "");

}  // namespace kannu
