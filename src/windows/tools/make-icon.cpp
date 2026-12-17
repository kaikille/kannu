// Writes a Windows icon that holds the PNG pictures it is given, each kept as PNG, which
// Windows reads since Vista.
#include <cstdint>
#include <fstream>
#include <iostream>
#include <iterator>
#include <vector>

namespace {

struct Picture {
    std::vector<unsigned char> bytes;
    std::uint32_t width = 0;
    std::uint32_t height = 0;
};

std::uint32_t bigEndian(const std::vector<unsigned char>& bytes, std::size_t at) {
    return std::uint32_t(bytes[at]) << 24 | std::uint32_t(bytes[at + 1]) << 16 |
           std::uint32_t(bytes[at + 2]) << 8 | std::uint32_t(bytes[at + 3]);
}

void littleEndian(std::ostream& out, std::uint32_t value, int size) {
    for (int i = 0; i < size; ++i) out.put(static_cast<char>((value >> (8 * i)) & 0xff));
}

}  // namespace

int main(int argc, char* argv[]) {
    if (argc < 3) {
        std::cerr << "usage: kannu_make_icon icon.ico picture.png...\n";
        return 2;
    }
    std::vector<Picture> pictures;
    for (int i = 2; i < argc; ++i) {
        std::ifstream in(argv[i], std::ios::binary);
        Picture picture{{std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()}};
        // The IHDR chunk follows the 8-byte signature and gives the size at bytes 16 to 23.
        const auto& b = picture.bytes;
        if (b.size() < 24 || b[0] != 0x89 || b[1] != 'P' || b[2] != 'N' || b[3] != 'G') {
            std::cerr << argv[i] << " is not a PNG\n";
            return 1;
        }
        picture.width = bigEndian(b, 16);
        picture.height = bigEndian(b, 20);
        if (picture.width > 256 || picture.height > 256) {
            std::cerr << argv[i] << " is larger than 256 pixels\n";
            return 1;
        }
        pictures.push_back(std::move(picture));
    }

    std::ofstream out(argv[1], std::ios::binary);
    littleEndian(out, 0, 2);
    littleEndian(out, 1, 2);
    littleEndian(out, static_cast<std::uint32_t>(pictures.size()), 2);
    auto offset = static_cast<std::uint32_t>(6 + 16 * pictures.size());
    for (const auto& picture : pictures) {
        // 256 is written as 0.
        out.put(static_cast<char>(picture.width & 0xff));
        out.put(static_cast<char>(picture.height & 0xff));
        out.put(0);
        out.put(0);
        littleEndian(out, 1, 2);
        littleEndian(out, 32, 2);
        littleEndian(out, static_cast<std::uint32_t>(picture.bytes.size()), 4);
        littleEndian(out, offset, 4);
        offset += static_cast<std::uint32_t>(picture.bytes.size());
    }
    for (const auto& picture : pictures)
        out.write(reinterpret_cast<const char*>(picture.bytes.data()),
                  static_cast<std::streamsize>(picture.bytes.size()));
    return out ? 0 : 1;
}
