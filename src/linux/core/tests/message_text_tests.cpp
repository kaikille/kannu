#include <gtest/gtest.h>

#include <algorithm>
#include <chrono>
#include <cstddef>
#include <cstdlib>
#include <map>
#include <string>
#include <utility>
#include <vector>

#include "kannu/message_text.h"

namespace kannu {
namespace {

using Links = std::map<std::string, std::string>;

Links links(const std::string& text) {
    std::string shown;
    Links links;
    for (const auto& part : messageParts(text)) {
        shown += part.text;
        if (!part.address.empty()) links[part.text] = part.address;
    }
    EXPECT_EQ(shown, text);
    return links;
}

// The addresses, the look-alikes and the marks are those of the Mac's MessageTextTests.
TEST(MessageText, anAddressWrittenOutOpensAsItReads) {
    const std::vector<std::pair<std::string, std::string>> texts = {
        {"see https://example.com/a?b=c&d=e#f.", "https://example.com/a?b=c&d=e#f"},
        {"(http://example.com:8080/x)", "http://example.com:8080/x"},
        {"Https://example.com", "Https://example.com"},
        {"https://en.wikipedia.org/wiki/Foo_(bar)", "https://en.wikipedia.org/wiki/Foo_(bar)"},
        {"👩‍👩‍👧 https://example.com\nmoi", "https://example.com"},
        {"have you seen (https://example.com/a?b=(c))?!", "https://example.com/a?b=(c)"},
        {"”https://example.com/a/”, sanoi hän…", "https://example.com/a/"},
        {"<https://example.com/a>", "https://example.com/a"},
        {"[x](https://example.com/a).", "https://example.com/a"},
        {"say \"https://example.com/a\" now", "https://example.com/a"},
        {"https://example.com/%E4", "https://example.com/%E4"},
        {"(https://example.com/a).Moi", "https://example.com/a"},
        {"(https://a.fi/x_(y))-z", "https://a.fi/x_(y)"},
        {"https://a.fi/x_(y)_z", "https://a.fi/x_(y)_z"},
        {"_https://example.com/a_", "https://example.com/a"},
        {"https://example.com/a_", "https://example.com/a_"},
        {"見てhttps://example.com", "https://example.com"},
        {"https://example.com/a、次", "https://example.com/a"},
        {"https://example.com/a。次", "https://example.com/a"},
        {"「https://example.com/a」を見て", "https://example.com/a"},
        {"http://[2001:db8::1]:8080/a", "http://[2001:db8::1]:8080/a"},
        {"https://my_host.example-1.com?q", "https://my_host.example-1.com?q"},
    };
    for (const auto& [text, address] : texts) EXPECT_EQ(links(text), (Links{{address, address}}));
}

TEST(MessageText, anAddressBesideAnotherIsALinkOfItsOwn) {
    EXPECT_EQ(messageParts("[eka](https://a.fi/x),[toka](https://a.fi/y)"),
              (std::vector<MessagePart>{{"[eka](", ""},
                                        {"https://a.fi/x", "https://a.fi/x"},
                                        {"),[toka](", ""},
                                        {"https://a.fi/y", "https://a.fi/y"},
                                        {")", ""}}));
}

TEST(MessageText, whatAnAddressCannotHoldIsShownAsWritten) {
    const std::vector<std::pair<std::string, std::string>> texts = {
        {"https://example.com/pää", "https://example.com/p%C3%A4%C3%A4"},
        {"https://example.com/s?q=pää%20kipu", "https://example.com/s?q=p%C3%A4%C3%A4%20kipu"},
        {"https://example.com/list?filter[]=a%20b", "https://example.com/list?filter%5B%5D=a%20b"},
        {"https://example.com/#a#b", "https://example.com/#a%23b"},
        {"https://example.com/\u2764\uFE0F", "https://example.com/%E2%9D%A4%EF%B8%8F"},
        {"https://example.com/a\\b", "https://example.com/a%5Cb"},
    };
    for (const auto& [text, address] : texts) EXPECT_EQ(links(text), (Links{{text, address}}));
}

TEST(MessageText, nothingButAWebAddressIsALink) {
    for (const std::string text :
         {"", "example.com", "www.example.com", "a@example.com", "mailto:a@example.com",
          "ftp://example.com/a", "javascript:alert(1)", "file:///etc/hosts", "kannu://x",
          "tel:+358401234567", "example.com/%FF", "www.example.com/%E4", "https://", "https:///a",
          "https://...", "https:example.com", "xhttps://example.com", "ähttps://example.com",
          "7https://example.com", "٣https://example.com", "https://example.com/%zz",
          "https://example.com/100%", "https://example.com:x", "https://example.com:65536",
          "https://:80/a", "https://[]/a", "https://[::1", "https://[::1]a"})
        EXPECT_EQ(links(text), Links{}) << text;
}

// The first one's e is the Cyrillic letter, and those after it lead to evil.example.
TEST(MessageText, anAddressThatMayReadAsAnotherIsNoLink) {
    for (const std::string text :
         {"https://\u0435xample.com", "https://bank.example@evil.example/x",
          "https://bank.example:x@evil.example", "https://bank.example\\@evil.example",
          "https://bank.example%2F@evil.example", "https://bank.example%2Fx.evil.example",
          "https://example.com/a\u202Emoc", "https://example.com/a\u200Fmoc", "http://exämple.com",
          "https://\u0435xample.com/%FF", "http://p\u0430ypal.com/%C3%28",
          "https://example.com/ä%FF", "https://\u0435xample.com/ä%20"})
        EXPECT_EQ(links(text), Links{}) << text;
}

// Drawn, one that opens evil.example can read as an address of bank.com.
TEST(MessageText, whatTurnsOrHidesTheTextLeavesNoLink) {
    for (const std::string text :
         {"see \u202Ehttps://evil.example/moc.knab//:sptth", "\u2067moi\nhttps://evil.example",
          "https://evil.example \u2069",
          "\u200Fhttps://evil.example/\u05BE/https://bank.com/login",
          "\u200Fhttps://evil.example/\u07FA/https://bank.com/login",
          "\u200Fhttps://evil.example/\u0627/https://bank.com",
          "\u200Fhttps://evil.example/\uFB1D/https://bank.com",
          "\u200Fhttps://evil.example/\uFE8D/https://bank.com",
          "\u200Fhttps://evil.example/\U00010900/https://bank.com",
          "\u200Fhttps://evil.example/\U0001E900/https://bank.com",
          "https://evil.example/\u3164https://bank.com",
          "https://evil.example/\uFFF9https://bank.com",
          "https://evil.example/\x01https://bank.com",
          "https://evil.example/\u2800https://bank.com",
          "https://evil.example/\uFFFChttps://bank.com",
          "https://evil.example/a\uFE0Fhttps://bank.com",
          "https://evil.example/1\uFE0Fhttps://bank.com"})
        EXPECT_EQ(links(text), Links{}) << text;
}

// They turn the line they begin, and the address still reads as it is.
TEST(MessageText, aMarkThatTurnsOnlyItsLineLeavesTheLink) {
    for (const std::string mark : {"\u200E", "\u200F", "\u061C"})
        EXPECT_EQ(links(mark + "https://example.com/a"),
                  (Links{{"https://example.com/a", "https://example.com/a"}}));
}

TEST(MessageText, bytesThatAreNoTextStayAndOpenNothing) {
    EXPECT_EQ(links("\xff https://a.fi/x \xe4"), (Links{{"https://a.fi/x", "https://a.fi/x"}}));
    EXPECT_EQ(links("https://a.fi/\xe4"), Links{});
    EXPECT_EQ(links("https://a\xff.fi"), Links{});
}

// The longest text the default relay lets through is about 750000 bytes.
TEST(MessageText, noTextHoldsTheViewUp) {
    const auto start = std::chrono::steady_clock::now();
    for (const std::string part :
         {"https://a.bc/(", "https://a.bc/)", "https://", "https://a@", "https://ä",
          "https://a.bc/\u0301", "http://a ", "https://ä.fi ", "http:/", "%FF)", "_https://a_",
          "%20", ".", "https://a.bc/... "}) {
        std::string text = "https://a.bc/";
        while (text.size() < 750000) text += part;
        links(text);
    }
    EXPECT_LT(std::chrono::steady_clock::now() - start, std::chrono::seconds(20));
}

TEST(MessageText, onlyTheFirstAddressesOfALongListAreLinks) {
    std::string text;
    for (std::size_t i = 0; i < mostLinks + 50; ++i) text += "http://a ";
    const auto parts = messageParts(text);
    EXPECT_EQ(std::ranges::count_if(parts, [](const auto& part) { return !part.address.empty(); }),
              std::ptrdiff_t(mostLinks));
    EXPECT_EQ(parts.front().address, "http://a");
}

TEST(MessageText, markdownStaysAsItWasWritten) {
    EXPECT_EQ(links("**bold** _it_ `code` [bank](https://evil.example/x) # one\n1. two"),
              (Links{{"https://evil.example/x", "https://evil.example/x"}}));
}

// Puts this program in a time zone, written as POSIX has it, which Windows reads too.
class TimeZone {
public:
    explicit TimeZone(const char* zone) {
        const char* before = std::getenv("TZ");
        if (before) before_ = before;
        set(zone);
    }
    ~TimeZone() { set(before_.c_str()); }

private:
    static void set(const char* zone) {
#ifdef _WIN32
        _putenv_s("TZ", zone);
        _tzset();
#else
        if (*zone) setenv("TZ", zone, 1);
        else unsetenv("TZ");
        tzset();
#endif
    }

    std::string before_;
};

ChatMessage message(const std::string& id, Timestamp sentAt, MessageContent content = "hello") {
    ChatMessage message;
    message.id = id;
    message.sentAt = sentAt;
    message.content = std::move(content);
    return message;
}

using Ids = std::vector<std::string>;

Ids dayStarts(const std::vector<MessageRow>& rows) {
    Ids ids;
    for (const auto& row : rows)
        if (row.startsDay) ids.push_back(row.id);
    return ids;
}

TEST(MessageRows, eachDayOfTheReadersOwnTimeZoneBeginsOnce) {
    constexpr Timestamp noon = 1798027200;  // 2026-12-23T12:00:00Z
    constexpr Timestamp hour = 3600;
    const std::vector<ChatMessage> messages = {
        message("s", noon, SystemEvent{SystemEvent::Kind::memberLeft, "Bob", {}, {}}),
        message("a", noon - 15 * hour), message("b", noon - 14 * hour - 60),
        message("c", noon - 14 * hour), message("d", noon - hour)};
    {
        const TimeZone helsinki("EET-2");
        EXPECT_EQ(dayStarts(messageRows(messages)), (Ids{"a", "c"}));
    }
    const TimeZone greenwich("GMT0");
    EXPECT_EQ(dayStarts(messageRows(messages)), (Ids{"a", "d"}));
    EXPECT_TRUE(messageRows({}).empty());
}

// Marmot keeps a message that failed below all that came after it.
TEST(MessageRows, aDayBeginsOnceAndNeverBelowALaterOne) {
    const TimeZone greenwich("GMT0");
    constexpr Timestamp day = 86400;
    EXPECT_EQ(dayStarts(messageRows({message("monday", day), message("tuesday", 2 * day),
                                     message("failed on sunday", 0),
                                     message("sent on tuesday", 2 * day)})),
              (Ids{"monday", "tuesday"}));
}

TEST(MessageRows, theFirstDayOfAYearIsLaterThanTheLastOfTheOneBefore) {
    const TimeZone greenwich("GMT0");
    constexpr Timestamp newYear = 1735689600;  // 2025-01-01T00:00:00Z, after a leap year
    EXPECT_EQ(dayStarts(messageRows({message("eve", newYear - 1), message("day", newYear)})),
              (Ids{"eve", "day"}));
}

TEST(MessageRows, theChatIsShownFromTheMessageItStoodAt) {
    const std::vector<ChatMessage> messages = {message("a", 0), message("b", 0), message("c", 0)};
    const auto ids = [](const std::vector<MessageRow>& rows) {
        Ids ids;
        for (const auto& row : rows) ids.push_back(row.id);
        return ids;
    };
    EXPECT_EQ(ids(messageRows(messages, "b")), (Ids{"b", "c"}));
    EXPECT_EQ(dayStarts(messageRows(messages, "b")), (Ids{"b"}));
    EXPECT_EQ(ids(messageRows(messages)), (Ids{"a", "b", "c"}));
    EXPECT_EQ(ids(messageRows(messages, "gone")), (Ids{"a", "b", "c"}));
}

}  // namespace
}  // namespace kannu
