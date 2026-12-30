#include "blinking_pictures.hpp"

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <utility>

namespace {

constexpr int MOST_FRAMES = 32;

// In which frames a pixel is bright; 0 if it doesn't change much.
std::uint32_t framesOf(const Texture& texture, std::size_t pixel) {
    constexpr int LEAST_CHANGE = 90;
    std::uint8_t values[MOST_FRAMES];
    for (int i = 0; i < texture.frame_count; i++) {
        const std::uint8_t* const color = texture.pixels.data() + texture.frameBytes() * static_cast<std::size_t>(i) + 4 * pixel;
        values[i] = std::max({color[0], color[1], color[2]});
    }
    const auto [least, most] = std::minmax_element(values, values + texture.frame_count);
    std::uint32_t frames = 0;
    for (int i = 0; i < texture.frame_count && *most - *least >= LEAST_CHANGE; i++) {
        frames |= values[i] > (*least + *most) / 2 ? 1u << i : 0;
    }
    return frames;
}

}  // namespace

std::vector<BlinkingSpot> blinkingSpots(const Texture& texture) {
    constexpr float LEAST_PART = 0.01f;
    constexpr int LEAST_WIDTH = 3;  // pixels: less is the rim of something
    if (texture.frame_count < 2 || texture.frame_count > MOST_FRAMES) {
        return {};
    }
    const int width = texture.width, height = texture.height;
    std::vector<std::uint32_t> frames(static_cast<std::size_t>(width * height));
    for (std::size_t i = 0; i < frames.size(); i++) {
        frames[i] = framesOf(texture, i);
    }
    std::vector<BlinkingSpot> spots;
    for (std::size_t start = 0; start < frames.size(); start++) {
        const std::uint32_t on = frames[start];
        if (on == 0) {
            continue;
        }
        const std::uint8_t* const lit = texture.pixels.data() + texture.frameBytes() * static_cast<std::size_t>(std::countr_zero(on));
        std::vector<std::size_t> pixels = {start};
        frames[start] = 0;  // looked at
        std::int64_t x_sum = 0, y_sum = 0, colors[3] = {};
        for (std::size_t i = 0; i < pixels.size(); i++) {
            const int x = static_cast<int>(pixels[i]) % width, y = static_cast<int>(pixels[i]) / width;
            x_sum += x;
            y_sum += y;
            for (std::size_t c = 0; c < 3; c++) {
                colors[c] += lit[4 * pixels[i] + c];
            }
            for (const auto& [to_x, to_y] : {std::pair{x - 1, y}, {x + 1, y}, {x, y - 1}, {x, y + 1}}) {
                if (const auto next = static_cast<std::size_t>(to_y * width + to_x); to_x >= 0 && to_x < width && to_y >= 0 && to_y < height && frames[next] == on) {
                    frames[next] = 0;
                    pixels.push_back(next);
                }
            }
        }
        const auto count = static_cast<std::int64_t>(pixels.size());
        const int middle_x = static_cast<int>(x_sum / count), middle_y = static_cast<int>(y_sum / count);
        // A rim has nothing in its middle.
        const auto is_part = [&](int x, int y) { return std::ranges::find(pixels, static_cast<std::size_t>(y * width + x)) != pixels.end(); };
        const bool is_whole = middle_x >= LEAST_WIDTH / 2 && middle_x + LEAST_WIDTH / 2 < width && middle_y >= LEAST_WIDTH / 2 && middle_y + LEAST_WIDTH / 2 < height &&
                              is_part(middle_x, middle_y) && is_part(middle_x - 1, middle_y) && is_part(middle_x + 1, middle_y) && is_part(middle_x, middle_y - 1) && is_part(middle_x, middle_y + 1);
        const float part = static_cast<float>(count) / static_cast<float>(width * height);
        if (part < LEAST_PART || !is_whole) {
            continue;
        }
        // As strong as it gets: the picture's own is mixed with its glass and its frame.
        const std::int64_t strongest = std::max({colors[0], colors[1], colors[2], std::int64_t(1)});
        const auto part_of = [&](std::size_t c) { return static_cast<float>(colors[c]) / static_cast<float>(strongest); };
        // And a little white, the more the darker it is: one hardly sees a deep blue at night.
        const float white = std::max(0.4f - (0.3f * part_of(0) + 0.59f * part_of(1) + 0.11f * part_of(2)), 0.0f);
        const auto full = [&](std::size_t c) { return static_cast<std::uint8_t>(std::lround(std::lerp(part_of(c), 1.0f, white) * 255)); };
        spots.push_back({(static_cast<float>(x_sum) / static_cast<float>(count) + 0.5f) / static_cast<float>(width), (static_cast<float>(y_sum) / static_cast<float>(count) + 0.5f) / static_cast<float>(height),
                         part, {full(0), full(1), full(2)}, on});
    }
    return spots;
}

std::optional<Texture> withDarkFrame(const Texture& texture) {
    if (blinkingSpots(texture).empty()) {
        return std::nullopt;
    }
    Texture more = texture;
    const std::size_t bytes = texture.frameBytes();
    more.frame_count++;
    more.pixels.resize(texture.pixels.size() + bytes);
    const auto brightness = [&](std::size_t at) { return texture.pixels[at] + texture.pixels[at + 1] + texture.pixels[at + 2]; };
    for (std::size_t pixel = 0; pixel < bytes; pixel += 4) {
        std::size_t darkest = pixel;
        for (std::size_t at = pixel; at < texture.pixels.size(); at += bytes) {
            darkest = brightness(at) < brightness(darkest) ? at : darkest;
        }
        std::copy_n(texture.pixels.begin() + static_cast<std::ptrdiff_t>(darkest), 4, more.pixels.end() - static_cast<std::ptrdiff_t>(bytes - pixel));
    }
    return more;
}
