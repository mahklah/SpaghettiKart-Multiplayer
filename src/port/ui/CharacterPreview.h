#pragma once

#include <cstddef>
#include <cstdint>
#include <vector>

namespace CharacterPreview {

struct RgbaImage {
    uint16_t width = 0;
    uint16_t height = 0;
    std::vector<uint8_t> pixels;
};

inline bool DecodeCi8Rgba(const uint8_t* indices, size_t indexCount, const uint8_t* palette, size_t paletteSize,
                          uint16_t width, uint16_t height, RgbaImage& output) {
    const size_t pixelCount = static_cast<size_t>(width) * height;
    if (indices == nullptr || palette == nullptr || width == 0 || height == 0 || indexCount < pixelCount ||
        paletteSize < 256 * 2) {
        return false;
    }

    output.width = width;
    output.height = height;
    output.pixels.resize(pixelCount * 4);
    for (size_t pixel = 0; pixel < pixelCount; ++pixel) {
        const uint8_t* entry = palette + indices[pixel] * 2;
        const uint16_t color = static_cast<uint16_t>(entry[0] << 8) | entry[1];
        const uint8_t high = static_cast<uint8_t>(color >> 8);
        const uint8_t low = static_cast<uint8_t>(color & 0xff);
        output.pixels[pixel * 4 + 0] = static_cast<uint8_t>((high >> 3) * 0xff / 0x1f);
        output.pixels[pixel * 4 + 1] = static_cast<uint8_t>((((high & 7) << 2) | (low >> 6)) * 0xff / 0x1f);
        output.pixels[pixel * 4 + 2] = static_cast<uint8_t>(((low >> 1) & 0x1f) * 0xff / 0x1f);
        output.pixels[pixel * 4 + 3] = static_cast<uint8_t>((low & 1) * 0xff);
    }
    return true;
}

} // namespace CharacterPreview
