#include "texture.hpp"

#include <algorithm>
#include <array>
#include <format>
#include <optional>

namespace {

constexpr int MAX_SIZE = 1024;  // pixels in a row or column; the largest here is 320
constexpr int MAX_FRAMES = 64;

// --- Pixels ---

struct Color {
    std::uint8_t red, green, blue, alpha;
};

// 5 bits each of red, green and blue, then 1 of alpha.
Color colorFrom16(std::uint16_t bits) {
    const auto widen = [bits](int shift) {
        const int value = bits >> shift & 31;
        return static_cast<std::uint8_t>(value << 3 | value >> 2);
    };
    return {widen(11), widen(6), widen(1), static_cast<std::uint8_t>((bits & 1) != 0 ? 255 : 0)};
}

// What the values of 4 or 8 bits in a picture stand for: colours from a palette, or brightness.
struct Palette {
    std::array<Color, 256> colors{};

    static Palette read(RomReader reader, int bits) {
        Palette palette;
        for (int i = 0; i < 1 << bits; i++) {
            palette.colors[i] = colorFrom16(reader.u16());
        }
        return palette;
    }
    static Palette brightness(int bits) {
        Palette palette;
        for (int i = 0; i < 1 << bits; i++) {
            const auto level = static_cast<std::uint8_t>(bits == 4 ? i * 17 : i);
            palette.colors[i] = {level, level, level, level};
        }
        return palette;
    }
};

// Pixels are packed: at 4 bits each, the left one of two is in the high half of the byte.
std::size_t packedSize(int width, int height, int bits) {
    return (std::size_t(width) * height * bits + 7) / 8;
}

Color colorAt(RomBytes packed, std::size_t index, int bits, const Palette& palette) {
    if (bits == 8) {
        return palette.colors[packed[index]];
    }
    return palette.colors[index % 2 == 0 ? packed[index / 2] >> 4 : packed[index / 2] & 15];
}

void setPixel(Texture& texture, std::size_t index, Color color) {
    std::uint8_t* const pixel = &texture.pixels[index * 4];
    pixel[0] = color.red;
    pixel[1] = color.green;
    pixel[2] = color.blue;
    pixel[3] = texture.draw_mode == DrawMode::SOLID ? 255 : color.alpha;
}

void checkSize(std::uint32_t width, std::uint32_t height) {
    if (width == 0 || height == 0 || width > MAX_SIZE || height > MAX_SIZE) {
        throw DamagedData(std::format("a picture of {} x {} pixels", width, height));
    }
}

// --- Textures ---

// The start of a texture (Texture in the decomp's model.h). The first frame's pixels follow.
struct TextureHeader {
    static constexpr std::uint32_t TYPE = 0x16;
    static constexpr std::uint32_t TYPE_ANIMATED = 0x17;
    static constexpr std::int64_t SIZE = 0x40;
    static constexpr std::uint16_t HAS_HOLES = 0x4000;
    static constexpr std::uint16_t IS_BRIGHTNESS = 0x8000;  // no palette

    std::string name;
    bool is_animated = false;
    int frame_count = 0;
    std::uint16_t flags = 0;
    std::uint16_t palette = 0;  // from a frame's pixels to its palette
    float frame_milliseconds = 0;
    std::uint32_t width = 0;
    std::uint32_t height = 0;
    int bits = 0;             // of each pixel
    std::int32_t frame_size = 0;  // from one frame's pixels to the next one's

    explicit TextureHeader(RomReader reader) {
        const std::uint32_t type = reader.u32();
        is_animated = type == TYPE_ANIMATED;
        if (type != TYPE && !is_animated) {
            throw DamagedData(std::format("a thing of type {:#x} instead of a texture", type));
        }
        reader.skip(8);  // size of everything, -1
        name = reader.text(20);
        frame_count = reader.u16();
        reader.skip(2);  // size of the palette in bytes; the game always loads a whole one
        flags = reader.u16();
        palette = reader.u16();
        frame_milliseconds = reader.f32();
        width = reader.u32();
        height = reader.u32();
        reader.skip(2);  // frame shown now, for the game
        bits = reader.s16();
        reader.skip(4);  // time it has been shown, for the game
        frame_size = reader.s32();
    }
};

// Rows are padded to 8 bytes, which only matters for the smallest textures.
int storedWidth(int width, int bits) {
    const int step = 64 / bits;
    return (width + step - 1) / step * step;
}

}  // namespace

Texture convertTexture(RomBytes file, std::int64_t offset, RowOrder order) {
    const TextureHeader header{RomReader(file, offset)};
    checkSize(header.width, header.height);
    if (header.bits != 4 && header.bits != 8) {
        throw DamagedData(std::format("a texture with {} bits per pixel", header.bits));
    }
    if (header.is_animated && (header.frame_count < 1 || header.frame_count > MAX_FRAMES || header.frame_milliseconds <= 0)) {
        throw DamagedData(std::format("a texture with {} frames of {} ms", header.frame_count, header.frame_milliseconds));
    }

    Texture texture;
    texture.original_name = header.name;
    texture.width = static_cast<int>(header.width);
    texture.height = static_cast<int>(header.height);
    texture.frame_count = header.is_animated ? header.frame_count : 1;
    texture.frame_seconds = header.is_animated ? header.frame_milliseconds / 1000 : 0;
    // As RR_textureSetCombine chooses.
    texture.draw_mode = (header.flags & TextureHeader::HAS_HOLES) != 0       ? DrawMode::CUT_OUT
                        : (header.flags & TextureHeader::IS_BRIGHTNESS) != 0 ? DrawMode::SEE_THROUGH
                                                                             : DrawMode::SOLID;
    texture.pixels.resize(texture.frameBytes() * texture.frame_count);

    const int stored_width = storedWidth(texture.width, header.bits);
    std::size_t index = 0;
    for (int frame = 0; frame < texture.frame_count; frame++) {
        const std::int64_t start = offset + TextureHeader::SIZE + std::int64_t(frame) * header.frame_size;
        const RomBytes packed = romPart(file, start, packedSize(stored_width, texture.height, header.bits));
        const Palette palette = (header.flags & TextureHeader::IS_BRIGHTNESS) != 0
                                    ? Palette::brightness(header.bits)
                                    : Palette::read(RomReader(file, start + header.palette), header.bits);
        for (int y = 0; y < texture.height; y++) {
            const int stored_y = order == RowOrder::BOTTOM_UP ? texture.height - 1 - y : y;
            for (int x = 0; x < texture.width; x++) {
                setPixel(texture, index++, colorAt(packed, std::size_t(stored_y) * stored_width + x, header.bits, palette));
            }
        }
    }
    return texture;
}

// --- Sprites ---

namespace {

// The start of a sprite bank (SpriteBank in the decomp's sprite.h).
struct SpriteBankHeader {
    std::uint32_t entries = 0;  // where the list of sprites is
    std::uint32_t entries_end = 0;
    std::uint32_t palettes = 0;  // where the list of the palettes' places in the data is

    explicit SpriteBankHeader(RomReader reader)
        : entries(reader.u32()), entries_end(reader.u32()), palettes(reader.u32()) {}
};

// One sprite in the list (SpriteEntry).
struct SpriteEntry {
    static constexpr std::uint32_t SIZE = 0x18;
    static constexpr std::uint16_t FORMAT_4_BIT = 4;
    static constexpr std::uint16_t FORMAT_8_BIT = 8;
    static constexpr std::uint16_t FORMAT_EMPTY = 24;  // four places with nothing in them
    static constexpr std::uint16_t IS_BRIGHTNESS = 0x1;
    static constexpr std::uint16_t IS_TILED = 0x2;
    static constexpr std::uint16_t HAS_HOLES = 0x4;

    std::uint32_t pixels = 0;  // in the data
    std::uint32_t tiles = 0;   // where in the bank the list of the tiles' pixels is, counted from `pixels`
    std::uint16_t height = 0;
    std::uint16_t width = 0;
    std::uint16_t row_width = 0;  // with the padding
    std::uint16_t format = 0;
    std::uint16_t flags = 0;
    std::uint16_t palette = 0;  // number in the list of palettes

    explicit SpriteEntry(RomReader reader)
        : pixels(reader.u32()), tiles(reader.u32()), height(reader.u16()), width(reader.u16()), row_width(reader.u16()),
          format(reader.u16()), flags(reader.u16()), palette(reader.u16()) {}
};

constexpr int TILE_WIDTH = 64;

}  // namespace

std::uint32_t countSprites(RomBytes bank) {
    const SpriteBankHeader header{RomReader(bank)};
    if (header.entries > header.entries_end || header.entries_end > bank.size()) {
        throw DamagedData("the list of sprites is outside of the bank");
    }
    return (header.entries_end - header.entries) / SpriteEntry::SIZE;
}

Texture convertSprite(RomBytes bank, RomBytes data, std::uint32_t number) {
    const SpriteBankHeader header{RomReader(bank)};
    const SpriteEntry entry{RomReader(bank, header.entries + std::int64_t(number) * SpriteEntry::SIZE)};
    Texture sprite;
    if (entry.format == SpriteEntry::FORMAT_EMPTY) {
        return sprite;
    }
    checkSize(entry.width, entry.height);
    checkSize(entry.row_width, entry.height);
    if (entry.width > entry.row_width || (entry.format != SpriteEntry::FORMAT_4_BIT && entry.format != SpriteEntry::FORMAT_8_BIT)) {
        throw DamagedData(std::format("a sprite of format {}, {} of {} pixels wide", entry.format, entry.width, entry.row_width));
    }
    const int bits = entry.format;
    const bool is_brightness = (entry.flags & SpriteEntry::IS_BRIGHTNESS) != 0;
    sprite.width = entry.width;
    sprite.height = entry.height;
    sprite.repeats = false;
    sprite.draw_mode = is_brightness                                        ? DrawMode::SEE_THROUGH
                       : (entry.flags & SpriteEntry::HAS_HOLES) != 0 ? DrawMode::CUT_OUT
                                                                            : DrawMode::SOLID;
    sprite.pixels.resize(sprite.frameBytes());

    Palette palette = Palette::brightness(bits);
    if (!is_brightness) {
        RomReader place(bank, header.palettes + std::int64_t(entry.palette) * 4);
        palette = Palette::read(RomReader(data, place.u32()), bits);
    }

    // Large sprites are cut into tiles that fit into the N64's texture memory. Each tile's rows are
    // stored from the bottom up.
    const bool is_tiled = (entry.flags & SpriteEntry::IS_TILED) != 0;
    const int tile_width = is_tiled ? TILE_WIDTH : entry.row_width;
    const int tile_height = is_tiled ? (bits == 4 ? 64 : 32) : entry.height;
    std::optional<RomReader> tiles;
    if (is_tiled) {
        tiles.emplace(bank, entry.tiles);
    }
    for (int top = 0; top < entry.height; top += tile_height) {
        const int rows = std::min<int>(tile_height, entry.height - top);
        for (int left = 0; left < entry.row_width; left += tile_width) {
            const int columns = std::min<int>(tile_width, entry.row_width - left);
            const std::int64_t start = std::int64_t(entry.pixels) + (is_tiled ? tiles->u32() : 0);
            const RomBytes packed = romPart(data, start, packedSize(columns, rows, bits));
            for (int y = 0; y < rows; y++) {
                for (int x = 0; x < std::min(columns, entry.width - left); x++) {
                    setPixel(sprite, std::size_t(top + rows - 1 - y) * entry.width + left + x,
                             colorAt(packed, std::size_t(y) * columns + x, bits, palette));
                }
            }
        }
    }
    return sprite;
}
