#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace dc {

struct DecodedBitmap {
    int width = 0;
    int height = 0;
    // Premultiplied 32-bit BGRA pixels (stride = width * 4), exact format for UpdateLayeredWindow
    std::vector<uint8_t> pixels;

    size_t byteSize() const noexcept { return pixels.size(); }
    bool valid() const noexcept {
        return width > 0 && height > 0 &&
               pixels.size() == static_cast<size_t>(width) * static_cast<size_t>(height) * 4u;
    }
};

// Decodes a PNG file from disk into 32bpp PBGRA using WIC.
// Uses a transient WIC factory so no persistent codec memory is retained between decodes.
std::optional<DecodedBitmap> decodePngFromFile(const std::wstring& path);

// Decodes a PNG from an in-memory buffer (e.g. Win32 RCDATA resource) into 32bpp PBGRA using WIC.
std::optional<DecodedBitmap> decodePngFromMemory(const void* data, size_t sizeBytes);

} // namespace dc
