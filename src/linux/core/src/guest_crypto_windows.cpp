#include "kannu/guest_room.h"

#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <bcrypt.h>

#include <stdexcept>

namespace kannu::guest_crypto {

namespace {

bool succeeded(NTSTATUS status) { return status >= 0; }

PUCHAR input(const Bytes& bytes) { return const_cast<PUCHAR>(bytes.data()); }
PUCHAR input(const std::string& text) {
    return reinterpret_cast<PUCHAR>(const_cast<char*>(text.data()));
}
ULONG sizeOf(std::size_t size) { return static_cast<ULONG>(size); }

constexpr std::size_t nonceSize = 12;
constexpr std::size_t tagSize = 16;

class GcmKey {
public:
    explicit GcmKey(const Bytes& key) {
        if (!succeeded(BCryptGenerateSymmetricKey(BCRYPT_AES_GCM_ALG_HANDLE, &handle_, nullptr,
                                                  0, input(key), sizeOf(key.size()), 0)))
            handle_ = nullptr;
    }
    ~GcmKey() {
        if (handle_) BCryptDestroyKey(handle_);
    }
    GcmKey(const GcmKey&) = delete;
    GcmKey& operator=(const GcmKey&) = delete;

    BCRYPT_KEY_HANDLE handle() const { return handle_; }

private:
    BCRYPT_KEY_HANDLE handle_ = nullptr;
};

BCRYPT_AUTHENTICATED_CIPHER_MODE_INFO modeInfo(PUCHAR nonce, const Bytes& associatedData,
                                               PUCHAR tag) {
    BCRYPT_AUTHENTICATED_CIPHER_MODE_INFO info;
    BCRYPT_INIT_AUTH_MODE_INFO(info);
    info.pbNonce = nonce;
    info.cbNonce = sizeOf(nonceSize);
    info.pbAuthData = associatedData.empty() ? nullptr : input(associatedData);
    info.cbAuthData = sizeOf(associatedData.size());
    info.pbTag = tag;
    info.cbTag = sizeOf(tagSize);
    return info;
}

}  // namespace

Bytes pbkdf2(const Bytes& password, const std::string& salt, unsigned rounds, std::size_t count) {
    Bytes out(count);
    if (!succeeded(BCryptDeriveKeyPBKDF2(BCRYPT_HMAC_SHA256_ALG_HANDLE, input(password),
                                         sizeOf(password.size()), input(salt),
                                         sizeOf(salt.size()), rounds, out.data(),
                                         sizeOf(count), 0)))
        throw std::runtime_error("CNG's PBKDF2 failed");
    return out;
}

Bytes sha256(const Bytes& data) {
    Bytes out(32);
    if (!succeeded(BCryptHash(BCRYPT_SHA256_ALG_HANDLE, nullptr, 0, input(data),
                              sizeOf(data.size()), out.data(), sizeOf(out.size()))))
        throw std::runtime_error("CNG's SHA-256 failed");
    return out;
}

Bytes randomBytes(std::size_t count) {
    Bytes out(count);
    if (!succeeded(BCryptGenRandom(nullptr, out.data(), sizeOf(count),
                                   BCRYPT_USE_SYSTEM_PREFERRED_RNG)))
        throw std::runtime_error("CNG found no randomness");
    return out;
}

std::optional<Bytes> seal(const Bytes& plaintext, const Bytes& key, const Bytes& associatedData) {
    if (key.size() != 32) return std::nullopt;
    const GcmKey gcm(key);
    if (!gcm.handle()) return std::nullopt;
    Bytes out = randomBytes(nonceSize);
    out.resize(nonceSize + plaintext.size() + tagSize);
    auto info = modeInfo(out.data(), associatedData, out.data() + nonceSize + plaintext.size());
    ULONG written = 0;
    if (!succeeded(BCryptEncrypt(gcm.handle(), input(plaintext), sizeOf(plaintext.size()), &info,
                                 nullptr, 0, out.data() + nonceSize, sizeOf(plaintext.size()),
                                 &written, 0)))
        return std::nullopt;
    return out;
}

std::optional<Bytes> open(const Bytes& sealed, const Bytes& key, const Bytes& associatedData) {
    if (key.size() != 32 || sealed.size() < nonceSize + tagSize) return std::nullopt;
    const std::size_t size = sealed.size() - nonceSize - tagSize;
    const GcmKey gcm(key);
    if (!gcm.handle()) return std::nullopt;
    Bytes nonce(sealed.begin(), sealed.begin() + nonceSize);
    Bytes tag(sealed.end() - tagSize, sealed.end());
    Bytes out(size);
    auto info = modeInfo(nonce.data(), associatedData, tag.data());
    ULONG written = 0;
    if (!succeeded(BCryptDecrypt(gcm.handle(), input(sealed) + nonceSize, sizeOf(size), &info,
                                 nullptr, 0, out.data(), sizeOf(size), &written, 0)))
        return std::nullopt;
    return out;
}

}  // namespace kannu::guest_crypto
