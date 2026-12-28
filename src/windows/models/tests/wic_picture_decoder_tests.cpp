#include <gtest/gtest.h>

#include <windows.h>
#include <objbase.h>
#include <wincrypt.h>

#include <string>
#include <thread>

#include "kannu/win/wic_picture_decoder.h"

namespace kannu::win {
namespace {

std::string bytesOf(const std::string& base64) {
    std::string bytes(base64.size(), '\0');
    DWORD size = static_cast<DWORD>(bytes.size());
    CryptStringToBinaryA(base64.data(), static_cast<DWORD>(base64.size()), CRYPT_STRING_BASE64,
                         reinterpret_cast<BYTE*>(bytes.data()), &size, nullptr, nullptr);
    bytes.resize(size);
    return bytes;
}

// Two pixels: red, and half seen a green of 200 with a blue of 100.
std::string smallPng() {
    return bytesOf(
        "iVBORw0KGgoAAAANSUhEUgAAAAIAAAABCAYAAAD0In+KAAAAEUlEQVR42mP4z8Dwn+FESgMAEJwDq2Ed"
        "npYAAAAASUVORK5CYII=");
}

// Three pixels by two of one blue.
std::string smallJpeg() {
    return bytesOf(
        "/9j/4AAQSkZJRgABAQAAAQABAAD/2wBDABsSFBcUERsXFhceHBsgKEIrKCUlKFE6PTBCYFVlZF9VXVtqeJmBan"
        "GQc1tdhbWGkJ6jq62rZ4C8ybqmx5moq6T/2wBDARweHigjKE4rK06kbl1upKSkpKSkpKSkpKSkpKSkpKSkpKSk"
        "pKSkpKSkpKSkpKSkpKSkpKSkpKSkpKSkpKSkpKT/wAARCAACAAMDAREAAhEBAxEB/8QAFAABAAAAAAAAAAAAAA"
        "AAAAAABf/EABQQAQAAAAAAAAAAAAAAAAAAAAD/xAAVAQEBAAAAAAAAAAAAAAAAAAADBv/EABQRAQAAAAAAAAAA"
        "AAAAAAAAAAD/2gAMAwEAAhEDEQA/AAlIF//Z");
}

TEST(WicPictureDecoder, readsAPngWithItsColoursMultipliedByTheAlpha) {
    const auto image = wicPictureDecoder()(smallPng());
    ASSERT_TRUE(image);
    EXPECT_EQ(image->width, 2);
    EXPECT_EQ(image->height, 1);
    const int expected[] = {0, 0, 255, 255, 50, 100, 0, 128};
    ASSERT_EQ(image->pixels.size(), std::size(expected));
    for (std::size_t i = 0; i < std::size(expected); ++i)
        EXPECT_NEAR(image->pixels[i], expected[i], 1) << i;
}

TEST(WicPictureDecoder, readsAJpeg) {
    const auto image = wicPictureDecoder()(smallJpeg());
    ASSERT_TRUE(image);
    EXPECT_EQ(image->width, 3);
    EXPECT_EQ(image->height, 2);
    ASSERT_EQ(image->pixels.size(), 24u);
    EXPECT_GT(image->pixels[0], 200);
    EXPECT_LT(image->pixels[2], 50);
    EXPECT_EQ(image->pixels[3], 255);
}

TEST(WicPictureDecoder, takesNoPictureOverTheLongestSide) {
    // One pixel high.
    EXPECT_TRUE(wicPictureDecoder()(bytesOf(
        "iVBORw0KGgoAAAANSUhEUgAABAAAAAABCAAAAABlZYPpAAAAEUlEQVR42mNgGAWjYBSMWAAABAEAAZ9j"
        "U2EAAAAASUVORK5CYII=")));
    EXPECT_FALSE(wicPictureDecoder()(bytesOf(
        "iVBORw0KGgoAAAANSUhEUgAABAEAAAABCAAAAACKp+jXAAAAEUlEQVR42mNgGAWjYBSMXAAABAIAAWlq"
        "ySsAAAAASUVORK5CYII=")));
}

TEST(WicPictureDecoder, takesNothingButAPictureOfAMap) {
    for (const std::string& bytes :
         {std::string(), std::string("<html>Not here</html>"), smallPng().substr(0, 8),
          std::string("RIFF\0\0\0\0WEBP", 12)})
        EXPECT_FALSE(wicPictureDecoder()(bytes)) << bytes.size();
    // One white pixel as a BMP, which Windows can read.
    const std::string bmp(
        "BM\x3a\0\0\0\0\0\0\0\x36\0\0\0\x28\0\0\0\1\0\0\0\1\0\0\0\1\0\x18\0\0\0\0\0\4\0\0\0"
        "\0\0\0\0\0\0\0\0\0\0\0\0\0\0\0\0\xff\xff\xff\0",
        58);
    EXPECT_FALSE(wicPictureDecoder()(bmp));
}

TEST(WicPictureDecoder, takesNoPictureThatBreaksOff) {
    for (const std::string& whole : {smallPng(), smallJpeg()})
        for (const std::size_t missing : {1, 4, 20})
            EXPECT_FALSE(wicPictureDecoder()(whole.substr(0, whole.size() - missing)))
                << whole.size() << " less " << missing;
}

TEST(WicPictureDecoder, readsOnAnyThread) {
    bool isRead[] = {false, false};
    std::thread([&] { isRead[0] = wicPictureDecoder()(smallPng()) != nullptr; }).join();
    std::thread([&] {
        const bool isStarted = SUCCEEDED(CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED));
        isRead[1] = wicPictureDecoder()(smallPng()) != nullptr;
        if (isStarted) CoUninitialize();
    }).join();
    EXPECT_TRUE(isRead[0]);
    EXPECT_TRUE(isRead[1]);
}

}  // namespace
}  // namespace kannu::win
