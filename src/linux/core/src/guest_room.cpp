#include "kannu/guest_room.h"

#include <openssl/evp.h>
#include <openssl/rand.h>
#include <secp256k1.h>
#include <secp256k1_extrakeys.h>
#include <secp256k1_schnorrsig.h>

#include <stdexcept>

#include "kannu/configuration.h"

namespace kannu {

namespace {

const char alphabet[] = "0123456789abcdefghjkmnpqrstvwxyz";

// One context for the process, randomized once against side channels. libsecp256k1 lets many
// threads use a context at once for everything but randomizing it.
const secp256k1_context* context() {
    static const secp256k1_context* made = [] {
        secp256k1_context* context = secp256k1_context_create(SECP256K1_CONTEXT_NONE);
        const Bytes seed = guest_crypto::randomBytes(32);
        if (!secp256k1_context_randomize(context, seed.data()))
            throw std::runtime_error("libsecp256k1 refused to randomize its context");
        return context;
    }();
    return made;
}

std::optional<std::string> publicKeyOf(const Bytes& secret) {
    if (secret.size() != 32) return std::nullopt;
    secp256k1_keypair pair;
    secp256k1_xonly_pubkey xonly;
    Bytes serialized(32);
    if (!secp256k1_keypair_create(context(), &pair, secret.data()) ||
        !secp256k1_keypair_xonly_pub(context(), &xonly, nullptr, &pair) ||
        !secp256k1_xonly_pubkey_serialize(context(), serialized.data(), &xonly))
        return std::nullopt;
    return guest_crypto::hex(serialized);
}

int digitValue(char digit) {
    if (digit >= '0' && digit <= '9') return digit - '0';
    if (digit >= 'a' && digit <= 'f') return digit - 'a' + 10;
    return -1;
}

int base64Value(char c) {
    if (c >= 'A' && c <= 'Z') return c - 'A';
    if (c >= 'a' && c <= 'z') return c - 'a' + 26;
    if (c >= '0' && c <= '9') return c - '0' + 52;
    if (c == '+') return 62;
    if (c == '/') return 63;
    return -1;
}

GuestRoom derived(const GuestRoomCode& code, std::optional<GuestKey> key) {
    const Bytes out =
        guest_crypto::pbkdf2(guest_crypto::bytes(code.characters), "kannu guest room v1", 600000, 64);
    return GuestRoom{code, guest_crypto::hex(Bytes(out.begin(), out.begin() + 32)),
                     Bytes(out.begin() + 32, out.end()), std::move(key)};
}

}  // namespace

// Keys

GuestKey GuestKey::make() {
    while (true) {
        // A random 32 bytes are no key with a chance below 2^-128.
        Bytes secret = guest_crypto::randomBytes(32);
        if (auto publicKey = publicKeyOf(secret)) return GuestKey(std::move(secret), *publicKey);
    }
}

std::optional<GuestKey> GuestKey::fromSecretHex(const std::string& hex) {
    auto secret = guest_crypto::fromHex(hex);
    if (!secret || secret->size() != 32) return std::nullopt;
    auto publicKey = publicKeyOf(*secret);
    if (!publicKey) return std::nullopt;
    return GuestKey(std::move(*secret), *publicKey);
}

std::string GuestKey::secretHex() const {
    return guest_crypto::hex(secret_);
}

std::optional<Bytes> GuestKey::signature(const Bytes& message,
                                         const std::optional<Bytes>& auxiliaryRand) const {
    if (message.size() != 32 || (auxiliaryRand && auxiliaryRand->size() != 32))
        return std::nullopt;
    secp256k1_keypair pair;
    if (!secp256k1_keypair_create(context(), &pair, secret_.data())) return std::nullopt;
    const Bytes fresh = auxiliaryRand ? *auxiliaryRand : guest_crypto::randomBytes(32);
    Bytes signature(64);
    if (!secp256k1_schnorrsig_sign32(context(), signature.data(), message.data(), &pair,
                                     fresh.data()))
        return std::nullopt;
    return signature;
}

bool GuestKey::isValid(const Bytes& signature, const Bytes& message, const Bytes& publicKey) {
    if (signature.size() != 64 || message.size() != 32 || publicKey.size() != 32) return false;
    secp256k1_xonly_pubkey key;
    if (!secp256k1_xonly_pubkey_parse(context(), &key, publicKey.data())) return false;
    return secp256k1_schnorrsig_verify(context(), signature.data(), message.data(), message.size(),
                                       &key) == 1;
}

// The code

std::optional<GuestRoomCode> GuestRoomCode::read(const std::string& text) {
    std::string read;
    for (char c : text) {
        if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
        if (c == '-' || c == ' ') continue;
        if (c == 'i' || c == 'l') c = '1';
        if (c == 'o') c = '0';
        bool known = false;
        for (const char* letter = alphabet; *letter; ++letter) known = known || *letter == c;
        if (!known) return std::nullopt;
        read += c;
    }
    if (read.size() != 10) return std::nullopt;
    return GuestRoomCode{read};
}

GuestRoomCode GuestRoomCode::of(const Bytes& publicKey) {
    const Bytes out = guest_crypto::pbkdf2(publicKey, "kannu guest room code v1", 1000, 32);
    std::uint64_t bits = 0;
    for (int index = 0; index < 8; ++index) bits = bits << 8 | out[std::size_t(index)];
    std::string characters;
    for (int index = 0; index < 10; ++index) characters += alphabet[(bits >> (59 - 5 * index)) & 31];
    return GuestRoomCode{characters};
}

std::string GuestRoomCode::shown() const {
    return characters.substr(0, 5) + "-" + characters.substr(5);
}

// The room

std::string GuestRoom::linkTo(const GuestRoomCode& code) {
    return std::string(Configuration::guestPage) + "/#" + code.shown();
}

GuestRoom GuestRoom::make() {
    GuestKey key = GuestKey::make();
    const GuestRoomCode code = codeOf(key);
    return derived(code, std::move(key));
}

GuestRoom GuestRoom::open(const GuestRoomCode& code) {
    return derived(code, std::nullopt);
}

std::optional<GuestRoom> GuestRoom::open(const GuestRoomCode& code, const std::string& secretHex) {
    auto key = GuestKey::fromSecretHex(secretHex);
    if (!key || codeOf(*key) != code) return std::nullopt;
    return derived(code, std::move(key));
}

GuestRoomCode GuestRoom::codeOf(const GuestKey& key) {
    return GuestRoomCode::of(guest_crypto::fromHex(key.publicKey()).value_or(Bytes()));
}

std::optional<Bytes> GuestRoom::hostMessage(const std::string& roomId, const std::string& device) {
    auto room = guest_crypto::fromHex(roomId);
    auto key = guest_crypto::fromHex(device);
    if (!room || room->size() != 32 || !key || key->size() != 32) return std::nullopt;
    Bytes message = guest_crypto::bytes("kannu guest host v1");
    message.insert(message.end(), room->begin(), room->end());
    message.insert(message.end(), key->begin(), key->end());
    return guest_crypto::sha256(message);
}

std::optional<GuestHostProof> GuestRoom::hostProof(const std::string& device) const {
    if (!key) return std::nullopt;
    auto message = hostMessage(id, device);
    if (!message) return std::nullopt;
    auto signature = key->signature(*message);
    if (!signature) return std::nullopt;
    return GuestHostProof{key->publicKey(), guest_crypto::hex(*signature)};
}

bool GuestRoom::isHost(const GuestHostProof& proof, const std::string& device) const {
    auto roomKey = guest_crypto::fromHex(proof.key);
    auto signature = guest_crypto::fromHex(proof.sig);
    auto message = hostMessage(id, device);
    if (!roomKey || roomKey->size() != 32 || !signature || !message) return false;
    if (!(key && proof.key == key->publicKey()) && GuestRoomCode::of(*roomKey) != code)
        return false;
    return GuestKey::isValid(*signature, *message, *roomKey);
}

// OpenSSL

namespace guest_crypto {

Bytes pbkdf2(const Bytes& password, const std::string& salt, unsigned rounds, std::size_t count) {
    Bytes out(count);
    if (!PKCS5_PBKDF2_HMAC(reinterpret_cast<const char*>(password.data()),
                           static_cast<int>(password.size()),
                           reinterpret_cast<const unsigned char*>(salt.data()),
                           static_cast<int>(salt.size()), static_cast<int>(rounds), EVP_sha256(),
                           static_cast<int>(count), out.data()))
        throw std::runtime_error("OpenSSL's PBKDF2 failed");
    return out;
}

Bytes sha256(const Bytes& data) {
    Bytes out(32);
    unsigned int size = 0;
    if (!EVP_Digest(data.data(), data.size(), out.data(), &size, EVP_sha256(), nullptr) ||
        size != 32)
        throw std::runtime_error("OpenSSL's SHA-256 failed");
    return out;
}

Bytes randomBytes(std::size_t count) {
    Bytes out(count);
    if (RAND_bytes(out.data(), static_cast<int>(count)) != 1)
        throw std::runtime_error("OpenSSL found no randomness");
    return out;
}

namespace {

struct Cipher {
    EVP_CIPHER_CTX* context = EVP_CIPHER_CTX_new();
    ~Cipher() { EVP_CIPHER_CTX_free(context); }
};

constexpr std::size_t nonceSize = 12;
constexpr std::size_t tagSize = 16;

}  // namespace

std::optional<Bytes> seal(const Bytes& plaintext, const Bytes& key, const Bytes& associatedData) {
    if (key.size() != 32) return std::nullopt;
    Cipher cipher;
    Bytes out = randomBytes(nonceSize);
    out.resize(nonceSize + plaintext.size() + tagSize);
    int written = 0;
    if (!cipher.context ||
        !EVP_EncryptInit_ex(cipher.context, EVP_aes_256_gcm(), nullptr, key.data(), out.data()) ||
        !EVP_EncryptUpdate(cipher.context, nullptr, &written, associatedData.data(),
                           static_cast<int>(associatedData.size())) ||
        !EVP_EncryptUpdate(cipher.context, out.data() + nonceSize, &written, plaintext.data(),
                           static_cast<int>(plaintext.size())) ||
        !EVP_EncryptFinal_ex(cipher.context, out.data() + nonceSize + written, &written) ||
        !EVP_CIPHER_CTX_ctrl(cipher.context, EVP_CTRL_GCM_GET_TAG, tagSize,
                             out.data() + nonceSize + plaintext.size()))
        return std::nullopt;
    return out;
}

std::optional<Bytes> open(const Bytes& sealed, const Bytes& key, const Bytes& associatedData) {
    if (key.size() != 32 || sealed.size() < nonceSize + tagSize) return std::nullopt;
    const std::size_t size = sealed.size() - nonceSize - tagSize;
    Cipher cipher;
    Bytes out(size);
    Bytes tag(sealed.end() - tagSize, sealed.end());
    int written = 0;
    if (!cipher.context ||
        !EVP_DecryptInit_ex(cipher.context, EVP_aes_256_gcm(), nullptr, key.data(),
                            sealed.data()) ||
        !EVP_DecryptUpdate(cipher.context, nullptr, &written, associatedData.data(),
                           static_cast<int>(associatedData.size())) ||
        !EVP_DecryptUpdate(cipher.context, out.data(), &written, sealed.data() + nonceSize,
                           static_cast<int>(size)) ||
        !EVP_CIPHER_CTX_ctrl(cipher.context, EVP_CTRL_GCM_SET_TAG, tagSize, tag.data()) ||
        EVP_DecryptFinal_ex(cipher.context, out.data() + written, &written) <= 0)
        return std::nullopt;
    return out;
}

std::string hex(const Bytes& bytes) {
    static const char digits[] = "0123456789abcdef";
    std::string out;
    out.reserve(bytes.size() * 2);
    for (const auto byte : bytes) {
        out += digits[byte >> 4];
        out += digits[byte & 15];
    }
    return out;
}

std::optional<Bytes> fromHex(const std::string& text) {
    if (text.size() % 2 != 0) return std::nullopt;
    Bytes out;
    out.reserve(text.size() / 2);
    for (std::size_t index = 0; index < text.size(); index += 2) {
        const int high = digitValue(text[index]);
        const int low = digitValue(text[index + 1]);
        if (high < 0 || low < 0) return std::nullopt;
        out.push_back(static_cast<std::uint8_t>(high << 4 | low));
    }
    return out;
}

std::string base64(const Bytes& bytes) {
    static const char letters[] =
        "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    std::string out;
    out.reserve((bytes.size() + 2) / 3 * 4);
    for (std::size_t index = 0; index < bytes.size(); index += 3) {
        const std::size_t left = bytes.size() - index;
        const std::uint32_t chunk = std::uint32_t(bytes[index]) << 16 |
                                    (left > 1 ? std::uint32_t(bytes[index + 1]) << 8 : 0) |
                                    (left > 2 ? std::uint32_t(bytes[index + 2]) : 0);
        out += letters[chunk >> 18 & 63];
        out += letters[chunk >> 12 & 63];
        out += left > 1 ? letters[chunk >> 6 & 63] : '=';
        out += left > 2 ? letters[chunk & 63] : '=';
    }
    return out;
}

std::optional<Bytes> fromBase64(const std::string& text) {
    if (text.size() % 4 != 0) return std::nullopt;
    Bytes out;
    out.reserve(text.size() / 4 * 3);
    for (std::size_t index = 0; index < text.size(); index += 4) {
        const bool last = index + 4 == text.size();
        int values[4];
        int padding = 0;
        for (int part = 0; part < 4; ++part) {
            const char c = text[index + std::size_t(part)];
            if (c == '=' && last && part >= 2) {
                ++padding;
                values[part] = 0;
                continue;
            }
            // Nothing but padding may follow padding.
            if (padding > 0) return std::nullopt;
            values[part] = base64Value(c);
            if (values[part] < 0) return std::nullopt;
        }
        const std::uint32_t chunk = std::uint32_t(values[0]) << 18 | std::uint32_t(values[1]) << 12 |
                                    std::uint32_t(values[2]) << 6 | std::uint32_t(values[3]);
        out.push_back(static_cast<std::uint8_t>(chunk >> 16));
        if (padding < 2) out.push_back(static_cast<std::uint8_t>(chunk >> 8 & 255));
        if (padding < 1) out.push_back(static_cast<std::uint8_t>(chunk & 255));
    }
    return out;
}

Bytes bytes(const std::string& text) {
    return Bytes(text.begin(), text.end());
}

}  // namespace guest_crypto

}  // namespace kannu
