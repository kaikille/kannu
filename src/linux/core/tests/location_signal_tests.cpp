#include <gtest/gtest.h>

#include <cmath>
#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "comma_language.h"
#include "guest_test_rooms.h"
#include "kannu/location_signal.h"

// The events of a location share: the two in the group and the one on the relays, with the two
// position events src/docs/design.md gives every platform, which Node made.
namespace kannu {
namespace {

using test::numberedKey;
using Type = LocationShareNotice::Type;

const std::string share = "a1000000000000000000000000000001";
const std::string key = "000102030405060708090a0b0c0d0e0f101112131415161718191a1b1c1d1e1f";
const std::string author = "f9308a019258c31049344f85f89d5229b531c845836f99b08601f113bce036f9";
const Position place{60.169856, 24.938379, 12, 1'766'480'000};
constexpr std::int64_t sent = 1'766'480'005;

const std::string positionJson =
    R"({"content":"oKGio6SlpqeoqaqrnTodTibpOI5QSaW/Zg7i5EacdyGkjnpZqiIE6hDFVzvgQmnGnBpgCmawJrx6)"
    R"(WLnIcC1wfFrgKk5xcikohkq0zZScpU8QhcTA1MLfOK/u7JrtK4uE5eG5Ws5VHrqRum20r6QLiyOOr7u++yZwpajNC)"
    R"(ARwQY7+FbscD+/+hJR10m3lMZBf82KgNxd53qsyarH2qPmNS57w2qzd7Z3Vj+cUC+Y4P5GWSmA2oioLAk/ylsFXBt)"
    R"(24IkaOHqKiVhl8oj93FBZs6UDxm83TfWDvaQQSlXLJxMgfQ/iYzeF4xX3m+kdIcRIBmU35H+CcYn9iK2BfK53iH6l)"
    R"(yUKdLjY1KRRMIsso70VWfmPqYysel6GpM15A=","created_at":1766480005,"id":"b672e529a87f8f566256a1)"
    R"(020a909d9d6697a140e5236c18f31b811e32bae78b","kind":34830,"pubkey":"f9308a019258c31049344f85)"
    R"(f89d5229b531c845836f99b08601f113bce036f9","sig":"63e7c45612a53f568cd26a1a90f8ad8d37efae0776)"
    R"(b7b3b25650317f28a7c0fc4e14910f72c6e0ca90d80e03c243165afb7647127ad01fe7271009ee22274aa7","ta)"
    R"(gs":[["d","position"],["expiration","1766566405"]]})";
const std::string closingJson =
    R"({"content":"oKGio6SlpqeoqaqrnToZQyHpOMsQEOL/JQzi5EHReTCyl2JMvC4Gpl+LVSHyVmffjwJzHX+8JOgp)"
    R"(WqPZZztmaELwOl5hfit+hFClkJScpU8QhcTA1MLfOK/u7JrtK4uE5eG5Ws5VHrqRum20r6QLiyOOr7u++yZwpajNC)"
    R"(ARwQY7+FbscD+/+hJR10m3lMZBf82KgNxd53qsyarH2qPmNS57w2qzd7Z3Vj+cUC+Y4P5GWSmA2oioLAk/ylsFXBt)"
    R"(24IkaOHqKiVhl8oj93FBZs6UDxm83TfWDvaQQSlXLJxMgfQ/iYzeF4xX3m+kdIcRIBmU35H+CcYn9iK2BfK53iH6l)"
    R"(yUKdLjY1KRRMIsg9o82mGapdkW8SNe6aBqmU=","created_at":1766480006,"id":"ed7fa35d4745c04a9bb19a)"
    R"(770250d149885ea01b66732b5b7bd4f6ab30a2f7d4","kind":34830,"pubkey":"f9308a019258c31049344f85)"
    R"(f89d5229b531c845836f99b08601f113bce036f9","sig":"d5818f186909e8228c7fd175468032758ad0d4a667)"
    R"(c73fe89d13af7eaa63f2d278dcb945ff4ec0555dcebfa9718229746c7271bfc33f5bdec836a4719d906707","ta)"
    R"(gs":[["d","position"],["expiration","1766566406"]]})";

// Gives an event the id and the signature of what it holds, whatever that is.
PositionEvent signedAgain(PositionEvent event, const GuestKey& by = numberedKey(3)) {
    std::string tags;
    for (const auto& tag : event.tags) {
        std::string values;
        for (const auto& value : tag) values += (values.empty() ? "\"" : ",\"") + value + "\"";
        tags += (tags.empty() ? "[" : ",[") + values + "]";
    }
    const Bytes hash = guest_crypto::sha256(guest_crypto::bytes(
        "[0,\"" + event.pubkey + "\"," + std::to_string(event.createdAt) + "," +
        std::to_string(event.kind) + ",[" + tags + "],\"" + event.content + "\"]"));
    event.id = guest_crypto::hex(hash);
    event.sig = guest_crypto::hex(*by.signature(hash));
    return event;
}

// A position's event around any text, filled up with spaces.
PositionEvent holding(std::string text, std::size_t length = PositionEvent::textBytes) {
    text.resize(length, ' ');
    PositionEvent event;
    event.pubkey = author;
    event.createdAt = sent;
    event.tags = {{"d", "position"}, {"expiration", std::to_string(sent + 86400)}};
    event.content = guest_crypto::base64(*guest_crypto::seal(
        guest_crypto::bytes(text), *guest_crypto::fromHex(key), *guest_crypto::fromHex(author)));
    return signedAgain(event);
}

std::string textOf(const PositionEvent& event) {
    const auto text =
        guest_crypto::open(*guest_crypto::fromBase64(event.content), *guest_crypto::fromHex(key),
                           *guest_crypto::fromHex(event.pubkey));
    return text ? std::string(text->begin(), text->end()) : std::string();
}

std::string filled(std::string text) {
    text.resize(256, ' ');
    return text;
}

PositionEvent made(const std::optional<Position>& position) {
    return PositionEvent::make(position, numberedKey(3), key, sent).value();
}

// Fields to add to an event: ones that only a later version knows, and ones that no reader takes.
const std::vector<std::string> unknown{
    R"("a":1,"b":{"a":1},"c":[{"a":1},{"a":1}])",
    // Inside 32 objects and lists, the event among them.
    "\"a\":" + std::string(31, '[') + "1" + std::string(31, ']'),
    "\"a\":\"\x7f \xc2\x80 \xdf\xbf \xe0\xa0\x80 \xed\x9f\xbf \xef\xbf\xbf \xf0\x90\x80\x80 "
    "\xf4\x8f\xbf\xbf\"",
};
const std::vector<std::string> unreadable{
    R"("v":1)",
    R"("\u0076":1)",
    R"("a":1,"a":1)",
    R"("a":{"b":1,"b":2})",
    R"("a":[1,{"b":[{"c":1,"c":2}]}])",
    R"("a":1e999)",
    R"("a":[{"b":-1e999}])",
    "\"a\":" + std::string(32, '[') + "1" + std::string(32, ']'),
    "\"a\":\"\x80\"",
    "\"a\":\"\xc3\"",
    "\"a\":\"\xc3(\"",
    "\"a\":\"\xc1\xbf\"",
    "\"a\":\"\xe0\x9f\xbf\"",
    "\"a\":\"\xe2\x82(\"",
    "\"a\":\"\xed\xa0\x80\"",
    "\"a\":\"\xf0\x8f\xbf\xbf\"",
    "\"a\":\"\xf4\x90\x80\x80\"",
    "\"a\":\"\xf5\x80\x80\x80\"",
};

TEST(LocationShareNotice, isWrittenAsTheSpecHasIt) {
    const LocationShareNotice on{Type::on, share, 1'766'480'000'000, author, key, 1'766'483'600};
    EXPECT_EQ(on.kind(), 4840u);
    EXPECT_EQ(on.content(), "{\"at\":1766480000000,\"author\":\"" + author + "\",\"key\":\"" + key +
                                "\",\"share\":\"" + share + "\",\"until\":1766483600,\"v\":1}");
    LocationShareNotice open = on;
    open.until.reset();
    EXPECT_EQ(open.content(), "{\"at\":1766480000000,\"author\":\"" + author + "\",\"key\":\"" +
                                  key + "\",\"share\":\"" + share + "\",\"v\":1}");
    const auto off = LocationShareNotice::off(share);
    EXPECT_EQ(off.kind(), 4841u);
    EXPECT_EQ(off.content(), "{\"share\":\"" + share + "\",\"v\":1}");
    for (const auto& notice : {on, open, off})
        EXPECT_EQ(LocationShareNotice::parse(notice.kind(), notice.content()), notice);
}

TEST(LocationShareNotice, isReadInAnyOrderAndWithFieldsNobodyKnows) {
    EXPECT_EQ(
        LocationShareNotice::parse(4841, "{\"v\":1,\"later\":[1],\"share\":\"" + share + "\"}"),
        LocationShareNotice::off(share));
}

TEST(LocationShareNotice, aKeyTwiceOrBrokenTextIsIgnored) {
    const std::string on = "{\"at\":1,\"author\":\"" + author + "\",\"key\":\"" + key +
                           "\",\"share\":\"" + share + "\",\"v\":1";
    const std::string off = "{\"share\":\"" + share + "\",\"v\":1";
    for (const auto& fields : unknown) {
        EXPECT_TRUE(LocationShareNotice::parse(4840, on + "," + fields + "}")) << fields;
        EXPECT_TRUE(LocationShareNotice::parse(4841, off + "," + fields + "}")) << fields;
    }
    for (const auto& fields : unreadable) {
        EXPECT_FALSE(LocationShareNotice::parse(4840, on + "," + fields + "}")) << fields;
        EXPECT_FALSE(LocationShareNotice::parse(4841, off + "," + fields + "}")) << fields;
    }
}

TEST(LocationShareNotice, oneOfMoreThanAKilobyteIsIgnored) {
    for (const auto& notice : {LocationShareNotice{LocationShareNotice::Type::on, share, 1,
                                                   std::string(64, '1'), std::string(64, '2')},
                               LocationShareNotice::off(share)}) {
        std::string content = notice.content();
        content.pop_back();
        content += ",\"later\":\"";
        content += std::string(1024 - content.size() - 2, 'x') + "\"}";
        ASSERT_EQ(content.size(), 1024u);
        EXPECT_EQ(LocationShareNotice::parse(notice.kind(), content), notice);
        content.insert(content.size() - 2, "x");
        EXPECT_FALSE(LocationShareNotice::parse(notice.kind(), content));
    }
}

TEST(LocationShareNotice, aMalformedOneIsIgnored) {
    const auto on = [](const std::string& at, const std::string& author, const std::string& key,
                       const std::string& share, const std::string& rest) {
        return "{\"at\":" + at + ",\"author\":" + author + ",\"key\":" + key +
               ",\"share\":" + share + rest + "}";
    };
    const std::string a = "\"" + author + "\"";
    const std::string k = "\"" + key + "\"";
    const std::string s = "\"" + share + "\"";
    const std::string v = ",\"v\":1";
    ASSERT_TRUE(LocationShareNotice::parse(4840, on("1", a, k, s, v)));
    ASSERT_TRUE(LocationShareNotice::parse(4840, on("9007199254740991", a, k, s, v)));
    // Another phone's fast clock can push at past the share's end.
    ASSERT_TRUE(LocationShareNotice::parse(4840, on("5000", a, k, s, ",\"until\":4,\"v\":1")));

    std::string upper = a;
    upper[1] = 'F';
    const std::string cut = a.substr(0, a.size() - 2) + "\"";
    const std::vector<std::string> malformed{
        "",
        "[]",
        "not json",
        on("-1", a, k, s, v),
        on("1.5", a, k, s, v),
        on("9007199254740992", a, k, s, v),
        on("\"1\"", a, k, s, v),
        on("1", upper, k, s, v),
        on("1", cut, k, s, v),
        on("1", a, cut, s, v),
        on("1", a, "null", s, v),
        on("1", a, k, k, v),
        on("1", a, k, "7", v),
        on("1", a, k, s, ""),
        on("1", a, k, s, ",\"v\":2"),
        on("1", a, k, s, ",\"v\":\"1\""),
        on("1", a, k, s, ",\"until\":-1,\"v\":1"),
        on("1", a, k, s, ",\"until\":1.5,\"v\":1"),
        on("1", a, k, s, ",\"until\":\"1\",\"v\":1"),
        on("1", a, k, s, ",\"until\":null,\"v\":1"),
        "{\"author\":" + a + ",\"key\":" + k + ",\"share\":" + s + v + "}",
        "{\"at\":1,\"key\":" + k + ",\"share\":" + s + v + "}",
        "{\"at\":1,\"author\":" + a + ",\"share\":" + s + v + "}",
        "{\"at\":1,\"author\":" + a + ",\"key\":" + k + v + "}",
    };
    for (const auto& content : malformed)
        EXPECT_FALSE(LocationShareNotice::parse(4840, content)) << content;
    for (const std::string content : {"{\"v\":1}", "{\"share\":\"a1\",\"v\":1}"})
        EXPECT_FALSE(LocationShareNotice::parse(4841, content)) << content;
    EXPECT_FALSE(LocationShareNotice::parse(4841, "{\"share\":" + s + ",\"v\":2}"));
    EXPECT_FALSE(LocationShareNotice::parse(4842, on("1", a, k, s, v)));
}

TEST(PositionEvent, theTwoEventsOfTheSpecOpen) {
    const auto position = PositionEvent::fromJson(positionJson);
    ASSERT_TRUE(position);
    EXPECT_TRUE(position->isSound());
    EXPECT_EQ(position->expiration(), sent + 86400);
    EXPECT_EQ(position->open(key), OpenedPosition{place});
    EXPECT_EQ(position->json(), positionJson);

    const auto closing = PositionEvent::fromJson(closingJson);
    ASSERT_TRUE(closing);
    EXPECT_TRUE(closing->isSound());
    EXPECT_EQ(closing->expiration(), sent + 1 + 86400);
    EXPECT_EQ(closing->json(), closingJson);
    EXPECT_EQ(closing->open(key), OpenedPosition{});
}

TEST(PositionEvent, isMadeAsTheSpecHasIt) {
    const auto event = made(place);
    EXPECT_EQ(event.pubkey, author);
    EXPECT_EQ(event.createdAt, sent);
    EXPECT_EQ(event.kind, 34830);
    EXPECT_EQ(event.tags, (std::vector<std::vector<std::string>>{{"d", "position"},
                                                                 {"expiration", "1766566405"}}));
    EXPECT_EQ(textOf(event),
              filled(R"({"acc":12,"lat":60.169856,"lon":24.938379,"ts":1766480000,"v":1})"));
    EXPECT_EQ(textOf(made(std::nullopt)), filled(R"({"end":true,"v":1})"));
    EXPECT_EQ(event.id, signedAgain(event).id);
    EXPECT_TRUE(event.isSound());
    EXPECT_EQ(event.open(key), OpenedPosition{place});
    EXPECT_EQ(event.frame(), "[\"EVENT\"," + event.json() + "]");
    // Twelve bytes made anew for each event.
    EXPECT_NE(event.content.substr(0, 16), made(place).content.substr(0, 16));
}

TEST(PositionEvent, theSizeDoesNotTellAPositionFromAnEnd) {
    const Position longest{-89.123456, -179.123456, 100'000, sent};
    for (const auto& event : {made(place), made(longest), made(std::nullopt)})
        EXPECT_EQ(event.content.size(), 380u);
}

void expectNumbersWithAPoint() {
    const std::pair<Position, const char*> cases[] = {
        {{0.00001, -0.000001, 0, sent}, R"({"acc":0,"lat":0.00001,"lon":-0.000001,"ts":)"},
        {{-0.0000001, 0, 5, sent}, R"({"acc":5,"lat":0,"lon":0,"ts":)"},
        {{-33.5, 180, 5, sent}, R"({"acc":5,"lat":-33.5,"lon":180,"ts":)"},
        {{1.23456789, -100.1, 5, sent}, R"({"acc":5,"lat":1.234568,"lon":-100.1,"ts":)"},
        {{60, -179.9999996, 5, sent}, R"({"acc":5,"lat":60,"lon":-180,"ts":)"},
    };
    for (const auto& [position, start] : cases) {
        const auto event = made(position);
        EXPECT_EQ(textOf(event), filled(start + std::to_string(sent) + ",\"v\":1}"));
        const auto opened = event.open(key);
        ASSERT_TRUE(opened && opened->position);
        EXPECT_NEAR(opened->position->latitude, position.latitude, 0.0000005);
        EXPECT_NEAR(opened->position->longitude, position.longitude, 0.0000005);
    }
    EXPECT_EQ(PositionEvent::fromJson(positionJson)->open(key), OpenedPosition{place});
}

TEST(PositionEvent, writesAndReadsNumbersWithAPoint) { expectNumbersWithAPoint(); }

TEST(PositionEvent, writesAndReadsNumbersWithAPointInALanguageWithACommaToo) {
    const test::CommaLanguage language;
    if (!language.isSet())
        GTEST_SKIP() << "this system has no language that writes a decimal comma";
    expectNumbersWithAPoint();
}

TEST(PositionEvent, aPositionThatIsNotSoundIsNeverSent) {
    const auto refuses = [](const Position& position) {
        return !PositionEvent::make(position, numberedKey(3), key, sent);
    };
    EXPECT_FALSE(refuses({90, 180, 100'000, sent}));
    EXPECT_FALSE(refuses({-90, -180, 0, sent}));
    EXPECT_TRUE(refuses({90.1, 0, 5, sent}));
    EXPECT_TRUE(refuses({-90.1, 0, 5, sent}));
    EXPECT_TRUE(refuses({0, 180.1, 5, sent}));
    EXPECT_TRUE(refuses({0, -180.1, 5, sent}));
    EXPECT_TRUE(refuses({std::nan(""), 0, 5, sent}));
    // A phone that does not know its accuracy gives a negative one.
    EXPECT_TRUE(refuses({0, 0, -1, sent}));
    EXPECT_TRUE(refuses({0, 0, 100'001, sent}));
    EXPECT_FALSE(refuses({0, 0, 5, sent - 3600}));
    EXPECT_TRUE(refuses({0, 0, 5, sent - 3601}));
}

TEST(PositionEvent, aPositionTheSatellitesDateLaterIsOfTheTimeItIsSent) {
    const auto opened = made(Position{1.5, 2.5, 5, sent + 30}).open(key);
    ASSERT_TRUE(opened && opened->position);
    EXPECT_EQ(opened->position->measuredAt, sent);
}

TEST(PositionEvent, anEventChangedOnItsWayIsNotSound) {
    const auto sound = made(place);
    ASSERT_TRUE(sound.isSound());
    auto changed = sound;
    changed.content[40] = changed.content[40] == 'A' ? 'B' : 'A';
    EXPECT_FALSE(changed.isSound());
    changed = sound;
    ++changed.createdAt;
    EXPECT_FALSE(changed.isSound());
    changed = sound;
    changed.id[0] = changed.id[0] == 'a' ? 'b' : 'a';
    EXPECT_FALSE(changed.isSound());
    changed = sound;
    changed.sig[0] = changed.sig[0] == 'a' ? 'b' : 'a';
    EXPECT_FALSE(changed.isSound());
    // Whole, but signed by another key than it names.
    EXPECT_FALSE(signedAgain(sound, numberedKey(4)).isSound());
}

TEST(PositionEvent, anEventOfAnotherShapeIsNotSound) {
    const auto with = [](const std::function<void(PositionEvent&)>& change) {
        auto event = made(place);
        change(event);
        return signedAgain(event);
    };
    const auto expiringAt = [&](const std::string& expiration) {
        return with([&](PositionEvent& event) { event.tags[1][1] = expiration; });
    };
    ASSERT_TRUE(with([](PositionEvent&) {}).isSound());
    ASSERT_TRUE(expiringAt(std::to_string(sent + 86400)).isSound());

    EXPECT_FALSE(with([](PositionEvent& event) { event.kind = 34831; }).isSound());
    EXPECT_FALSE(with([](PositionEvent& event) { event.tags.push_back({"t", "x"}); }).isSound());
    EXPECT_FALSE(with([](PositionEvent& event) { event.tags.pop_back(); }).isSound());
    EXPECT_FALSE(with([](PositionEvent& event) { event.tags[0][1] = "place"; }).isSound());
    EXPECT_FALSE(
        with([](PositionEvent& event) { std::swap(event.tags[0], event.tags[1]); }).isSound());
    // A relay can change a tag and leave the id and the signature as they were.
    auto tagged = made(place);
    tagged.tags[0][1] = "place";
    EXPECT_FALSE(tagged.isSound());
    // Any other day's end would tell something of the share's.
    EXPECT_FALSE(expiringAt(std::to_string(sent + 86399)).isSound());
    EXPECT_FALSE(expiringAt(std::to_string(sent + 86401)).isSound());
    EXPECT_FALSE(expiringAt("0" + std::to_string(sent + 86400)).isSound());
    EXPECT_FALSE(expiringAt("").isSound());
    EXPECT_FALSE(expiringAt("99999999999999999999").isSound());
    EXPECT_FALSE(holding(R"({"end":true,"v":1})", 258).isSound());
    EXPECT_FALSE(holding(R"({"end":true,"v":1})", 200).isSound());
}

TEST(PositionEvent, opensOnlyUnderItsShare) {
    std::string other = key;
    other[0] = 'f';
    EXPECT_FALSE(made(place).open(other));
    // Another share's author under the same key: the event names it, the encryption does not.
    auto moved = made(place);
    moved.pubkey = numberedKey(4).publicKey();
    moved = signedAgain(moved, numberedKey(4));
    ASSERT_TRUE(moved.isSound());
    EXPECT_FALSE(moved.open(key));
}

TEST(PositionEvent, theTextIsReadInAnyOrderAndWithFieldsNobodyKnows) {
    const std::string ts = std::to_string(sent);
    EXPECT_EQ(holding("{\"v\":1,\"ts\":" + ts + ",\"speed\":{\"kmh\":[4]},\"lon\":2,\"acc\":5," +
                      "\"lat\":1.5}")
                  .open(key),
              (OpenedPosition{Position{1.5, 2, 5, sent}}));
    EXPECT_EQ(holding("{\"acc\":5,\"end\":true,\"lat\":1.5,\"lon\":2,\"ts\":" + ts + ",\"v\":1}")
                  .open(key),
              OpenedPosition{});
    EXPECT_EQ(holding(R"({"end":true,"lat":"x","v":1})").open(key), OpenedPosition{});
}

TEST(PositionEvent, aTextWithAKeyTwiceOrBrokenIsIgnored) {
    for (const auto& fields : unknown)
        EXPECT_EQ(holding(R"({"end":true,"v":1,)" + fields + "}").open(key), OpenedPosition{})
            << fields;
    for (const auto& fields : unreadable)
        EXPECT_FALSE(holding(R"({"end":true,"v":1,)" + fields + "}").open(key)) << fields;
}

TEST(PositionEvent, aMalformedTextIsIgnored) {
    const std::string at = std::to_string(sent);
    const auto text = [&](const std::string& acc, const std::string& lat, const std::string& lon,
                          const std::string& ts, const std::string& v = "1") {
        return "{\"acc\":" + acc + ",\"lat\":" + lat + ",\"lon\":" + lon + ",\"ts\":" + ts +
               ",\"v\":" + v + "}";
    };
    ASSERT_TRUE(holding(text("5", "1.5", "2", at)).isSound());
    ASSERT_TRUE(holding(text("5", "1.5", "2", at)).open(key));
    ASSERT_TRUE(holding(text("5", "1.5e-3", "2E1", at)).open(key));
    ASSERT_TRUE(holding(text("5", "1.5", "2", std::to_string(sent - 3600))).open(key));

    const std::vector<std::string> malformed{
        "",
        "[]",
        text("5", "90.1", "2", at),
        text("5", "1.5", "-180.1", at),
        text("-1", "1.5", "2", at),
        text("100001", "1.5", "2", at),
        text("5.5", "1.5", "2", at),
        text("5", "\"1.5\"", "2", at),
        text("5", "null", "2", at),
        text("5", "1.5", "2", at, "2"),
        text("5", "1.5", "2", std::to_string(sent + 1)),
        text("5", "1.5", "2", std::to_string(sent - 3601)),
        "{\"lat\":1.5,\"lon\":2,\"ts\":" + at + ",\"v\":1}",
        "{\"acc\":5,\"lon\":2,\"ts\":" + at + ",\"v\":1}",
        "{\"acc\":5,\"lat\":1.5,\"ts\":" + at + ",\"v\":1}",
        "{\"acc\":5,\"lat\":1.5,\"lon\":2,\"v\":1}",
        "{\"acc\":5,\"lat\":1.5,\"lon\":2,\"ts\":" + at + "}",
        R"({"end":false,"v":1})",
        R"({"end":1,"v":1})",
        R"({"end":null,"v":1})",
        "{\"acc\":5,\"end\":false,\"lat\":1.5,\"lon\":2,\"ts\":" + at + ",\"v\":1}",
        R"({"end":true,"v":2})",
    };
    for (const auto& each : malformed) {
        ASSERT_TRUE(holding(each).isSound());
        EXPECT_FALSE(holding(each).open(key)) << each;
    }
    // Lengths that Base64 writes with as many characters as the right one.
    for (const std::size_t length : {255u, 257u}) {
        const auto event = holding(text("5", "1.5", "2", at), length);
        ASSERT_TRUE(event.isSound());
        EXPECT_FALSE(event.open(key)) << length;
    }
}

TEST(PositionEvent, asksARelayForTheNewestOfEachAuthor) {
    EXPECT_EQ(PositionEvent::request({"aa", "bb"}),
              R"(["REQ","kannu",{"#d":["position"],"authors":["aa","bb"],"kinds":[34830]}])");
}

}  // namespace
}  // namespace kannu
