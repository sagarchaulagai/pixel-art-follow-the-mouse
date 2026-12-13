#include "wic_loader.h"
#include "win_raii.h"

#include <windows.h>
#include <shlwapi.h>
#include <wincodec.h>
#include <limits>

namespace dc {

namespace {

std::optional<DecodedBitmap> decodeFromDecoder(IWICImagingFactory* factory, IWICBitmapDecoder* decoder) {
    ComPtr<IWICBitmapFrameDecode> frame;
    if (FAILED(decoder->GetFrame(0, frame.put())) || !frame) {
        return std::nullopt;
    }

    UINT w = 0, h = 0;
    if (FAILED(frame->GetSize(&w, &h)) || w == 0 || h == 0 || w > 8192 || h > 8192) {
        return std::nullopt;
    }

    ComPtr<IWICFormatConverter> converter;
    if (FAILED(factory->CreateFormatConverter(converter.put())) || !converter) {
        return std::nullopt;
    }

    HRESULT hr = converter->Initialize(
        frame.get(),
        GUID_WICPixelFormat32bppPBGRA,
        WICBitmapDitherTypeNone,
        nullptr,
        0.0,
        WICBitmapPaletteTypeCustom
    );
    if (FAILED(hr)) {
        return std::nullopt;
    }

    const uint64_t stride64 = static_cast<uint64_t>(w) * 4ull;
    const uint64_t totalBytes64 = stride64 * static_cast<uint64_t>(h);
    if (totalBytes64 > 64ull * 1024ull * 1024ull) {
        // Guard against malformed huge images
        return std::nullopt;
    }

    DecodedBitmap bmp;
    bmp.width = static_cast<int>(w);
    bmp.height = static_cast<int>(h);
    bmp.pixels.resize(static_cast<size_t>(totalBytes64));

    hr = converter->CopyPixels(
        nullptr,
        static_cast<UINT>(stride64),
        static_cast<UINT>(totalBytes64),
        bmp.pixels.data()
    );
    if (FAILED(hr)) {
        return std::nullopt;
    }

    return bmp;
}

ComPtr<IWICImagingFactory> createWicFactory() {
    ComPtr<IWICImagingFactory> factory;
    ::CoCreateInstance(
        CLSID_WICImagingFactory2,
        nullptr,
        CLSCTX_INPROC_SERVER,
        IID_PPV_ARGS(factory.put())
    );
    if (!factory) {
        ::CoCreateInstance(
            CLSID_WICImagingFactory,
            nullptr,
            CLSCTX_INPROC_SERVER,
            IID_PPV_ARGS(factory.put())
        );
    }
    return factory;
}

} // namespace

std::optional<DecodedBitmap> decodePngFromFile(const std::wstring& path) {
    auto factory = createWicFactory();
    if (!factory) return std::nullopt;

    ComPtr<IWICBitmapDecoder> decoder;
    HRESULT hr = factory->CreateDecoderFromFilename(
        path.c_str(),
        nullptr,
        GENERIC_READ,
        WICDecodeMetadataCacheOnDemand,
        decoder.put()
    );
    if (FAILED(hr) || !decoder) return std::nullopt;

    return decodeFromDecoder(factory.get(), decoder.get());
}

std::optional<DecodedBitmap> decodePngFromMemory(const void* data, size_t sizeBytes) {
    if (!data || sizeBytes == 0 || sizeBytes > static_cast<size_t>(std::numeric_limits<UINT>::max())) {
        return std::nullopt;
    }

    auto factory = createWicFactory();
    if (!factory) return std::nullopt;

    ComPtr<IStream> stream;
    *stream.put() = ::SHCreateMemStream(
        static_cast<const BYTE*>(data),
        static_cast<UINT>(sizeBytes)
    );
    if (!stream) return std::nullopt;

    ComPtr<IWICBitmapDecoder> decoder;
    HRESULT hr = factory->CreateDecoderFromStream(
        stream.get(),
        nullptr,
        WICDecodeMetadataCacheOnDemand,
        decoder.put()
    );
    if (FAILED(hr) || !decoder) return std::nullopt;

    return decodeFromDecoder(factory.get(), decoder.get());
}

} // namespace dc
