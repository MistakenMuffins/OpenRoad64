#include "pictures.hpp"

#include <SDL3/SDL.h>

#include <algorithm>
#include <array>
#include <string_view>

namespace {

constexpr int LARGEST = 4096;

std::uint32_t u16At(std::span<const std::uint8_t> bytes, std::size_t at) { return bytes[at] | static_cast<std::uint32_t>(bytes[at + 1]) << 8; }
std::uint32_t u32At(std::span<const std::uint8_t> bytes, std::size_t at) { return u16At(bytes, at) | u16At(bytes, at + 2) << 16; }

using Rgba = std::array<std::uint8_t, 4>;

Rgba from565(std::uint32_t color) {
    const std::uint32_t red = color >> 11, green = color >> 5 & 63, blue = color & 31;
    return {static_cast<std::uint8_t>(red << 3 | red >> 2), static_cast<std::uint8_t>(green << 2 | green >> 4), static_cast<std::uint8_t>(blue << 3 | blue >> 2), 255};
}

Rgba mix(const Rgba& a, const Rgba& b, int part_a, int part_b) {
    Rgba mixed = {0, 0, 0, 255};
    for (std::size_t i = 0; i < 3; i++) {
        mixed[i] = static_cast<std::uint8_t>((a[i] * part_a + b[i] * part_b) / (part_a + part_b));
    }
    return mixed;
}

// 4 x 4 pixels.
std::array<Rgba, 16> colorBlock(std::span<const std::uint8_t> bytes, bool can_be_clear) {
    const std::uint32_t first = u16At(bytes, 0), second = u16At(bytes, 2), picks = u32At(bytes, 4);
    std::array<Rgba, 4> colors = {from565(first), from565(second)};
    if (first > second || !can_be_clear) {
        colors[2] = mix(colors[0], colors[1], 2, 1);
        colors[3] = mix(colors[0], colors[1], 1, 2);
    } else {
        colors[2] = mix(colors[0], colors[1], 1, 1);
        colors[3] = {0, 0, 0, 0};
    }
    std::array<Rgba, 16> block;
    for (std::size_t i = 0; i < 16; i++) {
        block[i] = colors[picks >> (2 * i) & 3];
    }
    return block;
}

void addSmoothAlpha(std::array<Rgba, 16>& block, std::span<const std::uint8_t> bytes) {
    std::array<int, 8> alphas = {bytes[0], bytes[1]};
    const bool is_fine = bytes[0] > bytes[1];
    for (int i = 2; i < 8; i++) {
        alphas[static_cast<std::size_t>(i)] = is_fine ? (alphas[0] * (8 - i) + alphas[1] * (i - 1)) / 7 : i < 6 ? (alphas[0] * (6 - i) + alphas[1] * (i - 1)) / 5 : i == 6 ? 0 : 255;
    }
    const std::uint64_t picks = u16At(bytes, 2) | static_cast<std::uint64_t>(u32At(bytes, 4)) << 16;
    for (std::size_t i = 0; i < 16; i++) {
        block[i][3] = static_cast<std::uint8_t>(alphas[picks >> (3 * i) & 7]);
    }
}

}  // namespace

std::optional<Picture> readPng(std::span<const std::uint8_t> file) {
    SDL_Surface* const loaded = SDL_LoadPNG_IO(SDL_IOFromConstMem(file.data(), file.size()), true);
    SDL_Surface* const surface = loaded != nullptr ? SDL_ConvertSurface(loaded, SDL_PIXELFORMAT_RGBA32) : nullptr;
    SDL_DestroySurface(loaded);
    if (surface == nullptr) {
        return std::nullopt;
    }
    Picture picture = {surface->w, surface->h, {}};
    for (int y = 0; y < surface->h; y++) {
        const auto* const row = static_cast<const std::uint8_t*>(surface->pixels) + static_cast<std::ptrdiff_t>(y) * surface->pitch;
        picture.rgba.insert(picture.rgba.end(), row, row + static_cast<std::ptrdiff_t>(surface->w) * 4);
    }
    SDL_DestroySurface(surface);
    return picture;
}

std::optional<Picture> readDds(std::span<const std::uint8_t> file) {
    constexpr std::size_t HEADER = 128, KIND = 84;
    const std::string_view text(reinterpret_cast<const char*>(file.data()), file.size());
    if (file.size() < HEADER || !text.starts_with("DDS ")) {
        return std::nullopt;
    }
    const std::string_view kind = text.substr(KIND, 4);
    const bool is_small = kind == "DXT1";
    if (!is_small && kind != "DXT3" && kind != "DXT5") {
        return std::nullopt;
    }
    Picture picture = {static_cast<int>(u32At(file, 16)), static_cast<int>(u32At(file, 12)), {}};
    if (picture.width <= 0 || picture.height <= 0 || picture.width > LARGEST || picture.height > LARGEST) {
        return std::nullopt;
    }
    const auto width = static_cast<std::size_t>(picture.width), height = static_cast<std::size_t>(picture.height);
    const std::size_t across = (width + 3) / 4, down = (height + 3) / 4, size = is_small ? 8 : 16;
    if (file.size() - HEADER < across * down * size) {
        return std::nullopt;
    }
    picture.rgba.resize(width * height * 4);
    for (std::size_t number = 0; number < across * down; number++) {
        const std::span<const std::uint8_t> bytes = file.subspan(HEADER + number * size, size);
        std::array<Rgba, 16> block = colorBlock(bytes.last(8), is_small);
        if (kind == "DXT5") {
            addSmoothAlpha(block, bytes.first(8));
        } else if (kind == "DXT3") {
            for (std::size_t i = 0; i < 16; i++) {
                block[i][3] = static_cast<std::uint8_t>((bytes[i / 2] >> (i % 2 * 4) & 15) * 17);
            }
        }
        for (std::size_t i = 0; i < 16; i++) {
            const std::size_t x = number % across * 4 + i % 4, y = number / across * 4 + i / 4;
            if (x < width && y < height) {
                std::ranges::copy(block[i], picture.rgba.begin() + static_cast<std::ptrdiff_t>((y * width + x) * 4));
            }
        }
    }
    return picture;
}

std::string writePng(const Picture& picture) {
    std::string png;
    SDL_Surface* const surface = SDL_CreateSurfaceFrom(picture.width, picture.height, SDL_PIXELFORMAT_RGBA32, const_cast<std::uint8_t*>(picture.rgba.data()), picture.width * 4);
    SDL_IOStream* const file = SDL_IOFromDynamicMem();
    if (surface != nullptr && file != nullptr && SDL_SavePNG_IO(surface, file, false)) {
        png.resize(static_cast<std::size_t>(std::max<Sint64>(SDL_GetIOSize(file), 0)));
        SDL_SeekIO(file, 0, SDL_IO_SEEK_SET);
        png.resize(SDL_ReadIO(file, png.data(), png.size()));
    }
    if (file != nullptr) {
        SDL_CloseIO(file);
    }
    SDL_DestroySurface(surface);
    return png;
}
