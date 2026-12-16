#include "kannu/guest_room.h"

#include <openssl/evp.h>
#include <openssl/rand.h>

#include <stdexcept>

namespace kannu::guest_crypto {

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

}  // namespace kannu::guest_crypto
