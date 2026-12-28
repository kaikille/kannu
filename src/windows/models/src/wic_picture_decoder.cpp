#include "kannu/win/wic_picture_decoder.h"

#include <windows.h>
#include <wincodec.h>
#include <wrl/client.h>

#include <string_view>

namespace kannu::win {

namespace {

using Microsoft::WRL::ComPtr;
using namespace std::string_view_literals;

// COM for the thread, for as long as the thread runs.
struct Com {
    const bool isStarted = SUCCEEDED(CoInitializeEx(nullptr, COINIT_MULTITHREADED));

    ~Com() {
        if (isStarted) CoUninitialize();
    }
};

// By its first bytes, before any of Windows' other decoders sees what a server sent. Windows reads
// a PNG or a JPEG that breaks off as whole, with the rest empty, so these need their end too.
bool isMapPicture(std::string_view bytes) {
    const auto has = [bytes](std::string_view end) { return bytes.find(end) != bytes.npos; };
    if (bytes.starts_with("\x89PNG\r\n\x1a\n"sv)) return has("IEND\xae\x42\x60\x82"sv);
    if (bytes.starts_with("\xff\xd8\xff"sv)) return has("\xff\xd9"sv);
    return bytes.starts_with("RIFF"sv) && bytes.substr(0, 12).ends_with("WEBP"sv);
}

std::shared_ptr<const MapImage> decode(const std::string& bytes) {
    if (!isMapPicture(bytes) || bytes.size() > MapPictures::maxBytes) return nullptr;
    // A thread that has COM already, in either way, keeps it.
    thread_local const Com com;

    ComPtr<IWICImagingFactory> factory;
    ComPtr<IWICStream> stream;
    ComPtr<IWICBitmapDecoder> decoder;
    ComPtr<IWICBitmapFrameDecode> frame;
    ComPtr<IWICBitmapSource> pixels;
    UINT width = 0;
    UINT height = 0;
    // The stream only reads them.
    auto* data = reinterpret_cast<BYTE*>(const_cast<char*>(bytes.data()));
    if (FAILED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER,
                                IID_PPV_ARGS(&factory))) ||
        FAILED(factory->CreateStream(&stream)) ||
        FAILED(stream->InitializeFromMemory(data, static_cast<DWORD>(bytes.size()))) ||
        FAILED(factory->CreateDecoderFromStream(stream.Get(), nullptr,
                                                WICDecodeMetadataCacheOnDemand, &decoder)) ||
        FAILED(decoder->GetFrame(0, &frame)) || FAILED(frame->GetSize(&width, &height)) ||
        width == 0 || height == 0 || width > MapPictures::maxSide ||
        height > MapPictures::maxSide ||
        FAILED(WICConvertBitmapSource(GUID_WICPixelFormat32bppPBGRA, frame.Get(), &pixels)))
        return nullptr;

    auto image = std::make_shared<MapImage>();
    image->width = static_cast<int>(width);
    image->height = static_cast<int>(height);
    image->pixels.resize(std::size_t(width) * height * 4);
    if (FAILED(pixels->CopyPixels(nullptr, width * 4, static_cast<UINT>(image->pixels.size()),
                                  image->pixels.data())))
        return nullptr;
    return image;
}

}  // namespace

PictureDecoder wicPictureDecoder() { return decode; }

}  // namespace kannu::win
