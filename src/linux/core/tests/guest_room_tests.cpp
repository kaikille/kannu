#include <gtest/gtest.h>

#include <algorithm>
#include <cctype>
#include <chrono>
#include <cstdio>
#include <optional>
#include <sstream>
#include <string>
#include <vector>

#include "guest_test_rooms.h"
#include "kannu/guest_room.h"
#include "kannu/guest_signal.h"

// A guest room's code, keys and events, as GuestRoomCryptoTests.swift has them.
namespace kannu {
namespace {

using namespace guest_crypto;
using test::elsewhereRoom;
using test::guestNow;
using test::hostedRoom;
using test::roomId;
using test::roomKey;
using test::visitedRoom;

// The key of vector 0, a device in the tests below.
GuestKey device() {
    return *GuestKey::fromSecretHex(std::string(63, '0') + "3");
}

std::string lowered(std::string text) {
    std::transform(text.begin(), text.end(), text.begin(),
                   [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return text;
}

std::vector<std::string> fields(const std::string& row) {
    std::vector<std::string> out;
    std::stringstream stream(row);
    std::string field;
    while (std::getline(stream, field, ',')) out.push_back(lowered(field));
    if (!row.empty() && row.back() == ',') out.emplace_back();
    return out;
}

GuestRoomEvent sealed(const GuestSignal& signal,
                      const std::optional<GuestHostProof>& host = std::nullopt) {
    return *signal.sealed(hostedRoom(), device(), host, guestNow);
}

// Rows of bip-0340/test-vectors.csv in bitcoin/bips, as read on 2026-12-14: index, secret key,
// public key, aux_rand, message, signature, verification result, comment.
const std::vector<std::string> vectors = {
    "0,0000000000000000000000000000000000000000000000000000000000000003,"
    "F9308A019258C31049344F85F89D5229B531C845836F99B08601F113BCE036F9,"
    "0000000000000000000000000000000000000000000000000000000000000000,"
    "0000000000000000000000000000000000000000000000000000000000000000,"
    "E907831F80848D1069A5371B402410364BDF1C5F8307B0084C55F1CE2DCA8215"
    "25F66A4A85EA8B71E482A74F382D2CE5EBEEE8FDB2172F477DF4900D310536C0,TRUE,",
    "1,B7E151628AED2A6ABF7158809CF4F3C762E7160F38B4DA56A784D9045190CFEF,"
    "DFF1D77F2A671C5F36183726DB2341BE58FEAE1DA2DECED843240F7B502BA659,"
    "0000000000000000000000000000000000000000000000000000000000000001,"
    "243F6A8885A308D313198A2E03707344A4093822299F31D0082EFA98EC4E6C89,"
    "6896BD60EEAE296DB48A229FF71DFE071BDE413E6D43F917DC8DCF8C78DE3341"
    "8906D11AC976ABCCB20B091292BFF4EA897EFCB639EA871CFA95F6DE339E4B0A,TRUE,",
    "3,0B432B2677937381AEF05BB02A66ECD012773062CF3FA2549E44F58ED2401710,"
    "25D1DFF95105F5253C4022F628A996AD3A0D95FBF21D468A1B33F8C160D8F517,"
    "FFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFF,"
    "FFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFF,"
    "7EB0509757E246F19449885651611CB965ECC1A187DD51B64FDA1EDC9637D5EC"
    "97582B9CB13DB3933705B32BA982AF5AF25FD78881EBB32771FC5922EFC66EA3,TRUE,"
    "test fails if msg is reduced modulo p or n",
    "5,,EEFDEA4CDB677750A420FEE807EACF21EB9898AE79B9768766E4FAA04A2D4A34,,"
    "243F6A8885A308D313198A2E03707344A4093822299F31D0082EFA98EC4E6C89,"
    "6CFF5C3BA86C69EA4B7376F31A9BCB4F74C1976089B2D9963DA2E5543E177769"
    "69E89B4C5564D00349106B8497785DD7D1D713A8AE82B32FA79D5F7FC407D39B,FALSE,"
    "public key not on the curve",
    "6,,DFF1D77F2A671C5F36183726DB2341BE58FEAE1DA2DECED843240F7B502BA659,,"
    "243F6A8885A308D313198A2E03707344A4093822299F31D0082EFA98EC4E6C89,"
    "FFF97BD5755EEEA420453A14355235D382F6472F8568A18B2F057A1460297556"
    "3CC27944640AC607CD107AE10923D9EF7A73C643E166BE5EBEAFA34B1AC553E2,FALSE,"
    "has_even_y(R) is false",
    "8,,DFF1D77F2A671C5F36183726DB2341BE58FEAE1DA2DECED843240F7B502BA659,,"
    "243F6A8885A308D313198A2E03707344A4093822299F31D0082EFA98EC4E6C89,"
    "6CFF5C3BA86C69EA4B7376F31A9BCB4F74C1976089B2D9963DA2E5543E177769"
    "961764B3AA9B2FFCB6EF947B6887A226E8D7C93E00C5ED0C1834FF0D0C2E6DA6,FALSE,"
    "negated s value",
};

TEST(GuestRoomCrypto, signaturesAreBIP340s) {
    for (const auto& row : vectors) {
        SCOPED_TRACE(row.substr(0, 1));
        const auto field = fields(row);
        ASSERT_EQ(field.size(), 8u);
        const Bytes publicKey = *fromHex(field[2]);
        const Bytes message = *fromHex(field[4]);
        const Bytes signature = *fromHex(field[5]);
        EXPECT_EQ(GuestKey::isValid(signature, message, publicKey), field[6] == "true");
        if (field[1].empty()) continue;
        const auto key = GuestKey::fromSecretHex(field[1]);
        ASSERT_TRUE(key);
        EXPECT_EQ(key->publicKey(), field[2]);
        EXPECT_EQ(key->signature(message, *fromHex(field[3])), signature);
        // With fresh randomness the signature differs and still holds.
        const auto fresh = key->signature(message);
        ASSERT_TRUE(fresh);
        EXPECT_NE(*fresh, signature);
        EXPECT_TRUE(GuestKey::isValid(*fresh, message, publicKey));
    }
}

TEST(GuestRoomCrypto, aKeyIsNotMadeFromAnythingElse) {
    EXPECT_FALSE(GuestKey::fromSecretHex(std::string(64, '0')));
    EXPECT_FALSE(GuestKey::fromSecretHex(std::string(64, 'f')));
    EXPECT_FALSE(GuestKey::fromSecretHex("03"));
    EXPECT_FALSE(GuestKey::fromSecretHex(std::string(63, '0') + "g"));
    EXPECT_FALSE(GuestKey::fromSecretHex(std::string(63, '0') + "A"));
    EXPECT_NE(GuestKey::make(), GuestKey::make());
    EXPECT_EQ(GuestKey::make().publicKey().size(), 64u);
    EXPECT_EQ(roomKey().secretHex(),
              "b7e151628aed2a6abf7158809cf4f3c762e7160f38b4da56a784d9045190cfef");
    EXPECT_FALSE(device().signature(Bytes(31, 0)));
}

TEST(GuestRoomCrypto, theCodeAndBothDerivationsAreWhatPythonMakes) {
    EXPECT_EQ(GuestRoom::codeOf(roomKey()).characters, "8nkyge6kca");
    EXPECT_EQ(GuestRoom::open(hostedRoom().code), visitedRoom());
    EXPECT_TRUE(hostedRoom().isHosted());
    EXPECT_FALSE(visitedRoom().isHosted());
    EXPECT_EQ(hostedRoom().link(), "kaikille.github.io/kannu/#8nkyg-e6kca");

    // The same from the public key of vector 0.
    const auto other = GuestRoom::codeOf(device());
    EXPECT_EQ(other.characters, "f42snkvm9d");
    const auto started = std::chrono::steady_clock::now();
    const auto room = GuestRoom::open(other);
    const auto took = std::chrono::duration_cast<std::chrono::milliseconds>(
        std::chrono::steady_clock::now() - started);
    std::printf("[guest room test] the derivation of 600000 rounds took %lld ms\n",
                static_cast<long long>(took.count()));
    EXPECT_EQ(room.id, "2cd60c6975ad19acd17f5783f17151e957578792859be0f94f3f2c8038adea9e");
    EXPECT_EQ(hex(room.contentKey),
              "80abe5397fe85298d4ec67fe4b94ffa39c311a0bdb05aa04e6a1b7a0623d94d7");

    EXPECT_EQ(GuestRoom::open(hostedRoom().code, roomKey().secretHex()), hostedRoom());
    EXPECT_FALSE(GuestRoom::open(other, roomKey().secretHex()));
    EXPECT_FALSE(GuestRoom::open(other, "00"));
    const auto made = GuestRoom::make();
    EXPECT_TRUE(made.isHosted());
    EXPECT_NE(made.id, roomId);
    EXPECT_EQ(GuestRoom::codeOf(*made.key), made.code);
}

TEST(GuestRoomCrypto, aCodeIsReadAsAPersonTypesIt) {
    auto read = [](const std::string& text) -> std::optional<std::string> {
        auto code = GuestRoomCode::read(text);
        if (!code) return std::nullopt;
        return code->characters;
    };
    EXPECT_EQ(read("8nkyg-e6kca"), "8nkyge6kca");
    EXPECT_EQ(read(" 8NKYG E6KCA "), "8nkyge6kca");
    EXPECT_EQ(read("oOiIlL-0123"), "0011110123");
    EXPECT_EQ(GuestRoomCode::read("8nkyge6kca")->shown(), "8nkyg-e6kca");
    EXPECT_EQ(read("8nkyge6kc"), std::nullopt);
    EXPECT_EQ(read("8nkyge6kcaa"), std::nullopt);
    // u is not in the alphabet.
    EXPECT_EQ(read("8nkyge6kcu"), std::nullopt);
    EXPECT_EQ(read("8nkyge6kc!"), std::nullopt);
    EXPECT_EQ(read(""), std::nullopt);
}

TEST(GuestRoomCrypto, aHostProvesThatItHoldsTheRoomsKey) {
    // Python: hashlib.sha256(b"kannu guest host v1" + bytes.fromhex(id)
    //   + bytes.fromhex(device)).hexdigest()
    EXPECT_EQ(hex(*GuestRoom::hostMessage(roomId, device().publicKey())),
              "5a5ee095d781f6e7b642f13c3ff5e992ef6ffafc1ac1c7d201000c1641a6e319");
    const auto proof = hostedRoom().hostProof(device().publicKey());
    ASSERT_TRUE(proof);
    EXPECT_EQ(proof->key, roomKey().publicKey());
    EXPECT_EQ(proof->sig.size(), 128u);
    // A guest checks the key against the code, a host against the key it has.
    EXPECT_TRUE(visitedRoom().isHost(*proof, device().publicKey()));
    EXPECT_TRUE(hostedRoom().isHost(*proof, device().publicKey()));
    EXPECT_FALSE(visitedRoom().hostProof(device().publicKey()));

    // The proof of one device is none for another.
    EXPECT_FALSE(visitedRoom().isHost(*proof, roomKey().publicKey()));
    // A true signature by a key the code was not made from.
    const auto other = GuestKey::make();
    const auto message = *GuestRoom::hostMessage(roomId, device().publicKey());
    const GuestHostProof forged{other.publicKey(), hex(*other.signature(message))};
    EXPECT_FALSE(visitedRoom().isHost(forged, device().publicKey()));
    EXPECT_FALSE(hostedRoom().isHost(forged, device().publicKey()));
    // The room's key named over another key's signature.
    EXPECT_FALSE(visitedRoom().isHost({proof->key, forged.sig}, device().publicKey()));
    EXPECT_FALSE(visitedRoom().isHost({"zz", proof->sig}, device().publicKey()));
}

TEST(GuestSignal, signalsSurviveTheirWayThroughAnEvent) {
    const auto proof = hostedRoom().hostProof(device().publicKey());
    const std::string other = roomKey().publicKey();
    const std::vector<GuestSignal> signals = {
        GuestSignal::join("Alice"),
        GuestSignal::leave(),
        GuestSignal::offer(other, "00000000000000f1", "v=0\r\na=x\r\n"),
        GuestSignal::offer(other, "00000000000000f3", "v=0\r\n", "Bob"),
        GuestSignal::answer(other, "00000000000000f2", "v=0\r\n"),
        GuestSignal::answer(other, "00000000000000f4", "v=0\r\n", "Bob"),
        GuestSignal::remove(other),
        GuestSignal::mute(other, true, 1'800'000'000'123),
        GuestSignal::mute(other, false, 0),
        GuestSignal::mute(other, true, 9'007'199'254'740'991),
        GuestSignal::end(),
    };
    for (const auto& signal : signals) {
        for (const auto& host : {proof, std::optional<GuestHostProof>()}) {
            const auto event = sealed(signal, host);
            EXPECT_EQ(event.kind, 24810);
            EXPECT_EQ(event.tags, (std::vector<std::vector<std::string>>{{"h", roomId}}));
            EXPECT_EQ(event.pubkey, device().publicKey());
            EXPECT_EQ(event.createdAt, 1'800'000'000);
            EXPECT_TRUE(event.isSound(roomId));
            // A guest reads what a host wrote, and so does what reads it from a relay.
            const auto opened = GuestSignal::open(event, visitedRoom());
            ASSERT_TRUE(opened);
            EXPECT_EQ(opened->signal, signal);
            EXPECT_EQ(opened->host, host);
            EXPECT_EQ(GuestRoomEvent::fromJson(event.json()), event);
        }
    }
}

TEST(GuestSignal, anEventIsWrittenAsTheSpecHasIt) {
    const auto event = sealed(GuestSignal::join("Alice"));
    const auto box = fromBase64(event.content);
    ASSERT_TRUE(box);
    // 12 bytes of nonce, the ciphertext as long as the plaintext, 16 bytes of tag.
    const auto plaintext =
        guest_crypto::open(*box, hostedRoom().contentKey, *fromHex(event.pubkey));
    ASSERT_TRUE(plaintext);
    EXPECT_EQ(std::string(plaintext->begin(), plaintext->end()),
              R"({"name":"Alice","t":"join","v":1})");
    EXPECT_EQ(box->size(), 12 + plaintext->size() + 16);

    // A mute says when it was decided, in milliseconds.
    const auto proof = *hostedRoom().hostProof(device().publicKey());
    const auto mute = sealed(GuestSignal::mute(roomKey().publicKey(), true, 1'800'000'000'123),
                             proof);
    const auto written = guest_crypto::open(*fromBase64(mute.content), hostedRoom().contentKey,
                                            *fromHex(mute.pubkey));
    ASSERT_TRUE(written);
    EXPECT_EQ(std::string(written->begin(), written->end()),
              R"({"at":1800000000123,"device":")" + roomKey().publicKey() +
                  R"(","host":{"key":")" + proof.key + R"(","sig":")" + proof.sig +
                  R"("},"on":true,"t":"mute","v":1})");

    // An offer and an answer carry the name of their sender.
    const std::string other = roomKey().publicKey();
    for (const auto& [signal, type] :
         {std::pair(GuestSignal::offer(other, "00000000000000f1", "v=0", "Bob"), "offer"),
          std::pair(GuestSignal::answer(other, "00000000000000f1", "v=0", "Bob"), "answer")}) {
        const auto linking = sealed(signal);
        const auto described = guest_crypto::open(*fromBase64(linking.content),
                                                  hostedRoom().contentKey,
                                                  *fromHex(linking.pubkey));
        ASSERT_TRUE(described);
        EXPECT_EQ(std::string(described->begin(), described->end()),
                  std::string(R"({"link":"00000000000000f1","name":"Bob","sdp":"v=0","t":")") +
                      type + R"(","to":")" + other + R"(","v":1})");
    }

    // Python: hashlib.sha256(json.dumps([0, pubkey, 1800000000, 24810, [["h", id]],
    //   "a2FubnUgZ3Vlc3Q/"], separators=(",", ":")).encode()).hexdigest()
    const auto plain = GuestRoomEvent::make("a2FubnUgZ3Vlc3Q/", roomId, device(), guestNow);
    ASSERT_TRUE(plain);
    EXPECT_EQ(plain->id, "e460b0ad85847180591c252c7904e8cf2489c53a71d0edd93d714b72624a570e");
    EXPECT_TRUE(plain->isSound(roomId));
    EXPECT_FALSE(GuestRoomEvent::make("not base64", roomId, device(), guestNow));
    EXPECT_FALSE(GuestRoomEvent::make("a2FubnUgZ3Vlc3Q/", "not hex", device(), guestNow));

    const std::string frame = plain->frame();
    EXPECT_TRUE(frame.starts_with(
        R"(["EVENT",{"content":"a2FubnUgZ3Vlc3Q/","created_at":1800000000,"id":")" + plain->id +
        R"(","kind":24810,"pubkey":")" + device().publicKey() + R"(","sig":")"));
    EXPECT_TRUE(frame.ends_with(R"(","tags":[["h",")" + roomId + R"("]]}])"));
}

TEST(GuestSignal, aChangedEventIsDropped) {
    const auto event = sealed(GuestSignal::join("Alice"));
    const auto other = sealed(GuestSignal::leave());
    EXPECT_TRUE(event.isSound(roomId));

    // A tampered content no longer has the event's id.
    auto tampered = event;
    tampered.content = other.content;
    EXPECT_FALSE(tampered.isSound(roomId));
    // Another event's signature.
    auto resigned = event;
    resigned.sig = other.sig;
    EXPECT_FALSE(resigned.isSound(roomId));
    auto renamed = event;
    renamed.pubkey = roomKey().publicKey();
    EXPECT_FALSE(renamed.isSound(roomId));
    auto later = event;
    later.createdAt += 1;
    EXPECT_FALSE(later.isSound(roomId));
    auto tagged = event;
    tagged.tags.push_back({"p", roomKey().publicKey()});
    EXPECT_FALSE(tagged.isSound(roomId));
    auto kind = event;
    kind.kind = 1;
    EXPECT_FALSE(kind.isSound(roomId));
    EXPECT_FALSE(event.isSound(std::string(64, '0')));
    // Signed at a time past the largest whole number the page holds safely, either way.
    for (const std::int64_t at : {GuestRoomEvent::maxCreatedAt, -GuestRoomEvent::maxCreatedAt}) {
        const auto furthest = GuestRoomEvent::make(event.content, roomId, device(), at);
        ASSERT_TRUE(furthest);
        EXPECT_TRUE(furthest->isSound(roomId));
        const auto past =
            GuestRoomEvent::make(event.content, roomId, device(), at < 0 ? at - 1 : at + 1);
        ASSERT_TRUE(past);
        EXPECT_FALSE(past->isSound(roomId));
    }

    // A content changed and signed anew is a sound event that does not decrypt.
    auto bytes = *fromBase64(event.content);
    bytes.back() ^= 1;
    const auto flipped = GuestRoomEvent::make(base64(bytes), roomId, device(), guestNow);
    ASSERT_TRUE(flipped);
    EXPECT_TRUE(flipped->isSound(roomId));
    EXPECT_FALSE(GuestSignal::open(*flipped, visitedRoom()));

    // One device's content under another device's key: the key is part of what was sealed.
    const auto stolen = GuestRoomEvent::make(event.content, roomId, GuestKey::make(), guestNow);
    ASSERT_TRUE(stolen);
    EXPECT_TRUE(stolen->isSound(roomId));
    EXPECT_FALSE(GuestSignal::open(*stolen, visitedRoom()));

    // The same words under another room's key.
    EXPECT_FALSE(GuestSignal::open(event, elsewhereRoom()));
}

TEST(GuestSignal, anEventIsTakenOnceAndOnlyWhole) {
    const auto event = sealed(GuestSignal::leave());
    GuestEventFilter filter([] { return guestNow; });
    // A second relay delivers the same event again.
    auto forged = sealed(GuestSignal::end());
    forged.sig = event.sig;
    const auto other = sealed(GuestSignal::end());
    const std::vector<bool> taken = {
        filter.takes(event, roomId),
        filter.takes(event, roomId),
        filter.takes(forged, roomId),
        filter.takes(other, std::string(64, '0')),
        filter.takes(other, roomId),
    };
    EXPECT_EQ(taken, (std::vector<bool>{true, false, false, false, true}));
    // A copy with a false signature does not block the real event.
    const auto real = sealed(GuestSignal::end());
    auto copy = real;
    copy.sig = event.sig;
    EXPECT_FALSE(filter.takes(copy, roomId));
    EXPECT_TRUE(filter.takes(real, roomId));
}

TEST(GuestSignal, anEventIsRememberedWhileAHostMayTakeIt) {
    std::int64_t now = guestNow;
    GuestEventFilter filter([&] { return now; });
    auto at = [](std::int64_t moment) {
        return *GuestSignal::leave().sealed(visitedRoom(), device(), std::nullopt, moment);
    };
    const auto first = at(guestNow);
    const auto ahead = at(guestNow + 120);
    EXPECT_TRUE(filter.takes(first, roomId));
    EXPECT_TRUE(filter.takes(ahead, roomId));
    now += 120;
    EXPECT_FALSE(filter.takes(first, roomId));
    EXPECT_FALSE(filter.takes(ahead, roomId));
    EXPECT_EQ(filter.remembered(), 2u);
    now += 120;
    EXPECT_FALSE(filter.takes(ahead, roomId));
    EXPECT_EQ(filter.remembered(), 1u);
    now += 1;
    // One outside the time a host takes passes each time and is not kept.
    for (const std::int64_t moment : {now - 121, now + 121, -GuestRoomEvent::maxCreatedAt}) {
        const auto outside = at(moment);
        EXPECT_TRUE(filter.takes(outside, roomId)) << moment;
        EXPECT_TRUE(filter.takes(outside, roomId)) << moment;
    }
    EXPECT_EQ(filter.remembered(), 0u);
}

TEST(GuestSignal, aNameIsShownInOneLine) {
    const std::vector<std::pair<std::string, std::string>> names = {
        {"Alice", "Alice"},
        {"  Alice\n\n\n B.\t", "Alice B."},
        {std::string("A\0\x1b\xc2\x85\xe2\x80\xa8\xe3\x80\x80", 11) + "B", "A B"},
        // Text turned to run from right to left, and what isolates it.
        {"Alice\xe2\x80\xae\xe2\x81\xa6" "ecilA", "Alice ecilA"},
        // A family of three people and a heart, which characters that show nothing join.
        {"\xf0\x9f\x91\xa8\xe2\x80\x8d\xf0\x9f\x91\xa9\xe2\x80\x8d\xf0\x9f\x91\xa7 "
         "\xe2\x9d\xa4\xef\xb8\x8f",
         "\xf0\x9f\x91\xa8\xe2\x80\x8d\xf0\x9f\x91\xa9\xe2\x80\x8d\xf0\x9f\x91\xa7 "
         "\xe2\x9d\xa4\xef\xb8\x8f"},
        {"", ""},
        {" \r\n\t ", ""},
        {"\xe2\x80\x8b \xe2\x81\xa0\xef\xbb\xbf", ""},
        // A byte order mark shows nothing, yet is no space.
        {"\xef\xbb\xbf Alice\xef\xbb\xbf", "\xef\xbb\xbf Alice\xef\xbb\xbf"},
        {"\xe3\x85\xa4", ""},
        {"\xf3\xa0\x81\x81", ""},
    };
    for (const auto& [name, line] : names) EXPECT_EQ(GuestSignal::shownName(name), line) << name;
    // What is cut is what would show.
    EXPECT_EQ(GuestSignal::cutName(std::string(40, '\n') + "Alice"), "Alice");
    EXPECT_EQ(GuestSignal::cutName(std::string(40, 'x') + "y"), std::string(32, 'x'));
}

TEST(GuestSignal, theReaderRefusesWhatOtherReadersReadInTwoWays) {
    auto opened = [](const std::string& json) -> std::optional<GuestSignal> {
        const auto box = guest_crypto::seal(bytes(json), hostedRoom().contentKey,
                                            *fromHex(device().publicKey()));
        const auto event = GuestRoomEvent::make(base64(*box), roomId, device(), guestNow);
        auto result = GuestSignal::open(*event, visitedRoom());
        if (!result) return std::nullopt;
        return result->signal;
    };
    auto nested = [](int count) {
        return R"({"t":"leave","v":1,"x":)" + std::string(count, '[') + std::string(count, ']') +
               "}";
    };
    // A null field counts as absent, and one no rule names is passed over.
    for (const std::string& text : std::vector<std::string>{
             R"({"at":null,"host":null,"name":null,"t":"leave","v":1})",
             R"({"t":"leave","v":1,"x":{"t":"end","v":2}})",
             R"({"t":"leave","v":1,"x":[{"a":1},{"a":1}],"y":"\ud83d\ude00 \"a\": 1, \"a\": 2"})",
             nested(32),
         })
        EXPECT_EQ(opened(text), GuestSignal::leave()) << text;
    for (const std::string& text : std::vector<std::string>{
             R"({"t":"leave","t":"leave","v":1})",
             R"({"t":"end","\u0074":"leave","v":1})",
             R"({"t":"leave","v":1,"x":{"a":1,"a":2}})",
             R"({"t":"leave","v":1,"x":"\ud83d"})",
             R"({"t":"leave","v":1,"x":"\ude00\ud83d"})",
             R"({"t":"leave","v":1,"\ud83d":1})",
             "\xef\xbb\xbf" R"({"t":"leave","v":1})",
             nested(33),
         })
        EXPECT_EQ(opened(text), std::nullopt) << text;
    // Bytes that are no UTF-8: none that starts a character, one written in two bytes, one cut
    // short, half a surrogate pair and one past the last.
    EXPECT_EQ(opened("{\"t\":\"leave\",\"v\":1,\"x\":\"\xf4\x8f\xbf\xbf\"}"), GuestSignal::leave());
    for (const std::string text :
         {"\xff", "\xc0\x80", "\xe2\x82", "\xed\xa0\x80", "\xf4\x90\x80\x80"})
        EXPECT_EQ(opened(R"({"t":"leave","v":1,"x":")" + text + "\"}"), std::nullopt);
}

TEST(GuestSignal, aMalformedSignalIsNoSignal) {
    auto opened = [](const std::string& json) -> std::optional<GuestSignal> {
        const auto box = guest_crypto::seal(bytes(json), hostedRoom().contentKey,
                                            *fromHex(device().publicKey()));
        const auto event = GuestRoomEvent::make(base64(*box), roomId, device(), guestNow);
        auto result = GuestSignal::open(*event, visitedRoom());
        if (!result) return std::nullopt;
        return result->signal;
    };
    const std::string key = roomKey().publicKey();
    std::string upper = key;
    std::transform(upper.begin(), upper.end(), upper.begin(),
                   [](unsigned char c) { return static_cast<char>(std::toupper(c)); });
    const std::string ae = "\xc3\xa4";
    auto repeated = [](const std::string& text, int count) {
        std::string out;
        for (int i = 0; i < count; ++i) out += text;
        return out;
    };

    EXPECT_EQ(opened(R"({"name":"Alice","t":"join","v":1})"), GuestSignal::join("Alice"));
    EXPECT_EQ(opened(R"({"name":"","t":"join","v":1})"), GuestSignal::join(""));
    EXPECT_EQ(opened(R"({"name":"Alice","t":"join","v":2})"), std::nullopt);
    EXPECT_EQ(opened(R"({"t":"join","v":1})"), std::nullopt);
    EXPECT_EQ(opened(R"({"name":"Alice","t":"dance","v":1})"), std::nullopt);
    EXPECT_EQ(opened("not json"), std::nullopt);
    // A name is 32 code points at most, not 32 bytes.
    EXPECT_NE(opened(R"({"name":")" + repeated(ae, 32) + R"(","t":"join","v":1})"),
              std::nullopt);
    EXPECT_EQ(opened(R"({"name":")" + repeated(ae, 33) + R"(","t":"join","v":1})"),
              std::nullopt);
    EXPECT_EQ(GuestSignal::cutName(repeated(ae, 40)), repeated(ae, 32));
    EXPECT_EQ(opened(R"({"device":")" + key + R"(","t":"remove","v":1})"),
              GuestSignal::remove(key));
    EXPECT_EQ(opened(R"({"device":")" + upper + R"(","t":"remove","v":1})"), std::nullopt);
    EXPECT_EQ(opened(R"({"device":")" + key.substr(0, 62) + R"(","t":"remove","v":1})"),
              std::nullopt);
    // A mute needs its decision and the moment of it.
    EXPECT_EQ(opened(R"({"at":5,"device":")" + key + R"(","on":true,"t":"mute","v":1})"),
              GuestSignal::mute(key, true, 5));
    EXPECT_EQ(opened(R"({"at":5,"device":")" + key + R"(","t":"mute","v":1})"), std::nullopt);
    EXPECT_EQ(opened(R"({"device":")" + key + R"(","on":true,"t":"mute","v":1})"),
              std::nullopt);
    EXPECT_EQ(opened(R"({"at":-1,"device":")" + key + R"(","on":true,"t":"mute","v":1})"),
              std::nullopt);
    EXPECT_EQ(opened(R"({"at":1.5,"device":")" + key + R"(","on":true,"t":"mute","v":1})"),
              std::nullopt);
    // Its last moment is the largest whole number the page holds safely.
    EXPECT_EQ(opened(R"({"at":9007199254740991,"device":")" + key +
                     R"(","on":true,"t":"mute","v":1})"),
              GuestSignal::mute(key, true, 9'007'199'254'740'991));
    for (const char* at : {"9007199254740992", "9223372036854775807", "1e19", "1e400"})
        EXPECT_EQ(opened(std::string(R"({"at":)") + at + R"(,"device":")" + key +
                         R"(","on":true,"t":"mute","v":1})"),
                  std::nullopt)
            << at;
    // The name of an offer or an answer is held to a join's length, and one without a name, from
    // an app built before 2026-12-23, still opens a link.
    for (const std::string type : {"offer", "answer"}) {
        const auto make = type == "offer" ? GuestSignal::offer : GuestSignal::answer;
        const std::string rest = R"("sdp":"v=0","t":")" + type + R"(","to":")" + key + R"(","v":1})";
        EXPECT_EQ(opened(R"({"link":"00000000000000f1","name":"Bob",)" + rest),
                  make(key, "00000000000000f1", "v=0", "Bob"));
        EXPECT_EQ(opened(R"({"link":"00000000000000f1",)" + rest),
                  make(key, "00000000000000f1", "v=0", ""));
        EXPECT_NE(opened(R"({"link":"00000000000000f1","name":")" + repeated(ae, 32) + R"(",)" + rest),
                  std::nullopt);
        EXPECT_EQ(opened(R"({"link":"00000000000000f1","name":")" + repeated(ae, 33) + R"(",)" + rest),
                  std::nullopt);
    }
    EXPECT_EQ(opened(R"({"link":"f1","sdp":"v=0","t":"offer","to":")" + key + R"(","v":1})"),
              std::nullopt);
    EXPECT_EQ(opened(R"({"link":"00000000000000f1","sdp":"","t":"offer","to":")" + key +
                     R"(","v":1})"),
              std::nullopt);
    EXPECT_EQ(opened(R"({"link":"00000000000000f1","sdp":"v=0","t":"answer","v":1})"),
              std::nullopt);
    const std::string longSdp(32'769, 'a');
    EXPECT_EQ(opened(R"({"link":"00000000000000f1","sdp":")" + longSdp + R"(","t":"offer","to":")" +
                     key + R"(","v":1})"),
              std::nullopt);
    // A host's proof is two texts, or the event is no signal.
    EXPECT_EQ(opened(R"({"host":{"key":"a"},"name":"Alice","t":"join","v":1})"), std::nullopt);
    // A field the spec names has its type whatever the signal, also one that does not use it.
    const std::vector<std::pair<std::string, std::string>> uses = {
        {"name", R"("name":"Alice","t":"join","v":1)"},
        {"", R"("t":"leave","v":1)"},
        {"link sdp to", R"("link":"00000000000000f1","sdp":"v=0","t":"offer","to":")" + key +
                            R"(","v":1)"},
        {"link sdp to", R"("link":"00000000000000f1","sdp":"v=0","t":"answer","to":")" + key +
                            R"(","v":1)"},
        {"device", R"("device":")" + key + R"(","t":"remove","v":1)"},
        {"at device on", R"("at":5,"device":")" + key + R"(","on":true,"t":"mute","v":1)"},
        {"", R"("t":"end","v":1)"},
    };
    const std::vector<std::pair<std::string, std::string>> wrong = {
        {"name", "7"}, {"to", "7"},       {"device", "[]"}, {"link", "true"},
        {"sdp", "{}"}, {"on", "1"},       {"at", "\"5\""}, {"at", "1.5"},
        {"at", "9007199254740992"},       {"at", "-9007199254740992"},
        {"host", "\"ab\""}};
    for (const auto& [used, fields] : uses) {
        EXPECT_NE(opened(R"({"unknown":7,)" + fields + "}"), std::nullopt) << fields;
        for (const auto& [field, value] : wrong) {
            // Of a field the signal uses, the tests above have the wrong types.
            if (used.find(field) != std::string::npos) continue;
            EXPECT_EQ(opened("{\"" + field + "\":" + value + "," + fields + "}"), std::nullopt)
                << field << " in " << fields;
        }
    }
    EXPECT_EQ(opened(R"({"t":"leave","v":true})"), std::nullopt);
    // Read as a whole number, however it is written.
    EXPECT_EQ(opened(R"({"at":-1.0,"t":"leave","v":1.0})"), GuestSignal::leave());
}

TEST(GuestRoomNotice, theGroupsTwoEventsSurviveTheirWireFormat) {
    const auto code = hostedRoom().code;
    const auto open = GuestRoomNotice::open(code, roomKey().secretHex());
    EXPECT_EQ(open.kind(), 4820u);
    EXPECT_EQ(open.content(),
              R"({"code":"8nkyge6kca","secret":")" + roomKey().secretHex() + R"(","v":1})");
    EXPECT_EQ(GuestRoomNotice::parse(4820, open.content()), open);
    const auto closed = GuestRoomNotice::closed(code);
    EXPECT_EQ(closed.kind(), 4821u);
    EXPECT_EQ(closed.content(), R"({"code":"8nkyge6kca","v":1})");
    EXPECT_EQ(GuestRoomNotice::parse(4821, closed.content()), closed);
    // A code is read as a person writes it.
    EXPECT_EQ(GuestRoomNotice::parse(4821, R"({"code":"8NKYG-E6KCA","v":1})"), closed);

    // An open is taken only when its code is the code of its secret key.
    const std::string other = std::string(63, '0') + "3";
    EXPECT_EQ(GuestRoomNotice::parse(
                  4820, R"({"code":"8nkyge6kca","secret":")" + other + R"(","v":1})"),
              std::nullopt);
    EXPECT_EQ(GuestRoomNotice::parse(4820, closed.content()), std::nullopt);
    EXPECT_EQ(GuestRoomNotice::parse(4820, R"({"code":"8nkyge6kca","secret":"00","v":1})"),
              std::nullopt);
    EXPECT_EQ(GuestRoomNotice::parse(4821, R"({"code":"8nkyge6kca","v":2})"), std::nullopt);
    EXPECT_EQ(GuestRoomNotice::parse(4810, closed.content()), std::nullopt);
    EXPECT_EQ(GuestRoomNotice::parse(4821, "not json"), std::nullopt);
}

TEST(GuestRelayMessage, aRelaysMessagesAreRead) {
    const auto event = sealed(GuestSignal::leave());
    const auto delivered = GuestRelayMessage::parse(R"(["EVENT","kannu",)" + event.json() + "]");
    EXPECT_EQ(delivered.type, GuestRelayMessage::Type::event);
    EXPECT_EQ(delivered.event, event);
    // The message's own array is the first of the 32 levels a value may lie in, its event the second.
    for (const int count : {31, 32}) {
        const std::string nested = std::string(count, '[') + std::string(count, ']');
        const auto deep = GuestRelayMessage::parse(R"(["EVENT","kannu",{"x":)" + nested + "," +
                                                   event.json().substr(1) + "]");
        EXPECT_EQ(deep.event.has_value(), count == 31);
    }

    const auto took = GuestRelayMessage::parse(R"(["OK",")" + event.id + R"(",true,""])");
    EXPECT_EQ(took.type, GuestRelayMessage::Type::ok);
    EXPECT_EQ(took.id, event.id);
    EXPECT_TRUE(took.took);
    const auto refused =
        GuestRelayMessage::parse(R"(["OK",")" + event.id + R"(",false,"blocked: no"])");
    EXPECT_FALSE(refused.took);
    EXPECT_EQ(refused.reason, "blocked: no");
    EXPECT_EQ(GuestRelayMessage::parse(R"(["CLOSED","kannu","error: no"])").type,
              GuestRelayMessage::Type::closed);

    const std::vector<std::string> others = {
        R"(["EOSE","kannu"])", R"(["EVENT","kannu"])", R"(["OK",")" + event.id + R"(","yes",""])",
        "not json", "{}", R"(["EVENT","kannu",{"id":"x"}])"};
    for (const auto& text : others) {
        SCOPED_TRACE(text);
        const auto message = GuestRelayMessage::parse(text);
        EXPECT_EQ(message.type, GuestRelayMessage::Type::other);
        EXPECT_FALSE(message.event);
    }

    EXPECT_EQ(GuestRelayMessage::request(roomId, guestNow),
              R"(["REQ","kannu",{"#h":[")" + roomId + R"("],"kinds":[24810],"since":1799999940}])");
}

}  // namespace
}  // namespace kannu
