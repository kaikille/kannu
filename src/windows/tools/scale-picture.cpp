// Writes a PNG picture scaled to a square of the given size with the Windows Imaging Component,
// for the MSIX package's logos.
#include <windows.h>
#include <wincodec.h>
#include <wrl/client.h>

#include <cwchar>
#include <iostream>

using Microsoft::WRL::ComPtr;

namespace {

bool check(HRESULT result, const char* step) {
    if (SUCCEEDED(result)) return true;
    std::cerr << step << " failed: 0x" << std::hex << static_cast<unsigned long>(result) << "\n";
    return false;
}

}  // namespace

int wmain(int argc, wchar_t* argv[]) {
    if (argc != 4) {
        std::cerr << "usage: kannu_scale_picture picture.png scaled.png size\n";
        return 2;
    }
    const auto size = static_cast<UINT>(std::wcstoul(argv[3], nullptr, 10));
    if (size == 0) {
        std::cerr << "the size is not a number above 0\n";
        return 2;
    }
    if (!check(CoInitializeEx(nullptr, COINIT_MULTITHREADED), "starting COM")) return 1;

    ComPtr<IWICImagingFactory> factory;
    ComPtr<IWICBitmapDecoder> decoder;
    ComPtr<IWICBitmapFrameDecode> frame;
    ComPtr<IWICFormatConverter> premultiplied;
    ComPtr<IWICBitmapScaler> scaler;
    ComPtr<IWICFormatConverter> straight;
    ComPtr<IWICStream> stream;
    ComPtr<IWICBitmapEncoder> encoder;
    ComPtr<IWICBitmapFrameEncode> scaled;
    WICPixelFormatGUID format = GUID_WICPixelFormat32bppBGRA;
    // Scaling premultiplied pixels keeps the colour of transparent pixels out of the edges.
    const bool ok =
        check(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER,
                               IID_PPV_ARGS(&factory)),
              "creating the imaging factory") &&
        check(factory->CreateDecoderFromFilename(argv[1], nullptr, GENERIC_READ,
                                                 WICDecodeMetadataCacheOnDemand, &decoder),
              "reading the picture") &&
        check(decoder->GetFrame(0, &frame), "reading its first frame") &&
        check(factory->CreateFormatConverter(&premultiplied), "creating a converter") &&
        check(premultiplied->Initialize(frame.Get(), GUID_WICPixelFormat32bppPBGRA,
                                        WICBitmapDitherTypeNone, nullptr, 0,
                                        WICBitmapPaletteTypeCustom),
              "premultiplying its pixels") &&
        check(factory->CreateBitmapScaler(&scaler), "creating a scaler") &&
        check(scaler->Initialize(premultiplied.Get(), size, size,
                                 WICBitmapInterpolationModeHighQualityCubic),
              "scaling it") &&
        check(factory->CreateFormatConverter(&straight), "creating a converter") &&
        check(straight->Initialize(scaler.Get(), format, WICBitmapDitherTypeNone, nullptr, 0,
                                   WICBitmapPaletteTypeCustom),
              "converting it back") &&
        check(factory->CreateStream(&stream), "creating a stream") &&
        check(stream->InitializeFromFilename(argv[2], GENERIC_WRITE), "opening the output") &&
        check(factory->CreateEncoder(GUID_ContainerFormatPng, nullptr, &encoder),
              "creating a PNG encoder") &&
        check(encoder->Initialize(stream.Get(), WICBitmapEncoderNoCache), "starting the PNG") &&
        check(encoder->CreateNewFrame(&scaled, nullptr), "adding its frame") &&
        check(scaled->Initialize(nullptr), "starting the frame") &&
        check(scaled->SetSize(size, size), "setting its size") &&
        check(scaled->SetPixelFormat(&format), "setting its pixel format") &&
        check(scaled->WriteSource(straight.Get(), nullptr), "writing the pixels") &&
        check(scaled->Commit(), "finishing the frame") &&
        check(encoder->Commit(), "finishing the PNG");
    return ok ? 0 : 1;
}
