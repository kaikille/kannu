#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace kannu {

using Bytes = std::vector<std::uint8_t>;

// A secp256k1 key pair: a guest room's own key, and the key a device makes for one stay in a
// room. guest_room.cpp is the one file that calls libsecp256k1.
class GuestKey {
public:
    // A new key from the system's randomness.
    static GuestKey make();
    // Empty unless the text is 64 lowercase hex digits of a valid secret key.
    static std::optional<GuestKey> fromSecretHex(const std::string& hex);

    // The public key as BIP-340 writes it: 32 bytes, here in lowercase hex.
    const std::string& publicKey() const { return publicKey_; }
    std::string secretHex() const;

    // The BIP-340 signature over a message of 32 bytes, which is signed as it is. auxiliaryRand
    // is BIP-340's 32 bytes of extra randomness; empty takes fresh ones. Empty for a message of
    // another length.
    std::optional<Bytes> signature(const Bytes& message,
                                   const std::optional<Bytes>& auxiliaryRand = {}) const;
    static bool isValid(const Bytes& signature, const Bytes& message, const Bytes& publicKey);

    bool operator==(const GuestKey&) const = default;

private:
    GuestKey(Bytes secret, std::string publicKey)
        : secret_(std::move(secret)), publicKey_(std::move(publicKey)) {}

    Bytes secret_;
    std::string publicKey_;
};

// The 10 characters at the end of a guest room's link. They are the room's secret, and a
// fingerprint of the room's key. src/docs/guest-rooms.md has the spec every platform follows.
struct GuestRoomCode {
    // The 10 characters, without the hyphen.
    std::string characters;

    // Reads a code as a person typed it. Empty unless 10 characters of the alphabet remain.
    static std::optional<GuestRoomCode> read(const std::string& text);
    // The code of a room's public key, 32 bytes.
    static GuestRoomCode of(const Bytes& publicKey);

    // As a person reads it: k7qm2-xpd9f.
    std::string shown() const;

    bool operator==(const GuestRoomCode&) const = default;
    auto operator<=>(const GuestRoomCode&) const = default;
};

// What a host puts into each of its events to show that it holds the room's key.
struct GuestHostProof {
    std::string key;
    std::string sig;

    bool operator==(const GuestHostProof&) const = default;
};

// A guest room as a device that has its code knows it. A host knows the room's key as well.
struct GuestRoom {
    GuestRoomCode code;
    // The value of the h tag of the room's events: 32 bytes in lowercase hex.
    std::string id;
    Bytes contentKey;
    // The room's key. Only the group's members have it.
    std::optional<GuestKey> key;

    bool isHosted() const { return key.has_value(); }
    // What is handed out: the page's address, # and the code.
    std::string link() const { return linkTo(code); }
    static std::string linkTo(const GuestRoomCode& code);

    // The derivations below take 600000 rounds, a few tenths of a second, and block.
    // A new room with a key of its own.
    static GuestRoom make();
    // The room a code names, as a guest has it.
    static GuestRoom open(const GuestRoomCode& code);
    // The room of a secret key that a member announced with its code. Empty when the two do
    // not belong together.
    static std::optional<GuestRoom> open(const GuestRoomCode& code, const std::string& secretHex);

    static GuestRoomCode codeOf(const GuestKey& key);

    static std::optional<Bytes> hostMessage(const std::string& roomId, const std::string& device);
    // Empty for a device that does not have the room's key.
    std::optional<GuestHostProof> hostProof(const std::string& device) const;
    // Whether the proof shows that device holds the key this room's code was made from.
    bool isHost(const GuestHostProof& proof, const std::string& device) const;

    bool operator==(const GuestRoom&) const = default;
};

// The hashing, key derivation and encryption guest rooms use, from OpenSSL, on Windows from
// its own CNG.
namespace guest_crypto {

Bytes pbkdf2(const Bytes& password, const std::string& salt, unsigned rounds, std::size_t count);
Bytes sha256(const Bytes& data);
Bytes randomBytes(std::size_t count);
// 12 random bytes, then the AES-256-GCM ciphertext, then the 16 bytes of its tag.
std::optional<Bytes> seal(const Bytes& plaintext, const Bytes& key, const Bytes& associatedData);
std::optional<Bytes> open(const Bytes& sealed, const Bytes& key, const Bytes& associatedData);

std::string hex(const Bytes& bytes);
// Empty unless the text is an even number of lowercase hex digits.
std::optional<Bytes> fromHex(const std::string& text);
// The standard alphabet, padded.
std::string base64(const Bytes& bytes);
// Empty unless the text is base64 of the standard alphabet with its padding.
std::optional<Bytes> fromBase64(const std::string& text);

Bytes bytes(const std::string& text);

}  // namespace guest_crypto

}  // namespace kannu
