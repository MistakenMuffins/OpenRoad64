#include "fog_clouds.hpp"

#include <algorithm>
#include <cmath>

#include "mixing.hpp"

namespace {

// In metres. The sizes are the Atmos mod's.
constexpr float SQUARE = 12;
constexpr float LEAST_HALF_WIDTH = 3, MOST_HALF_WIDTH = 7;
constexpr float HEIGHT_OF_WIDTH = 0.6f;
constexpr float SUNK = 0.15f;  // of half its height, see also sprite.vert. Not more: where it goes into the ground one sees a line
constexpr float FARTHEST = 110;
// Before the bike: it fades out softly as one comes near, and is gone when one gets there.
constexpr float NEAR_GONE = 2, NEAR_FULL = 28;
constexpr float SEARCH_ABOVE = 40;            // the camera, so that hills are found too
constexpr float MOST_ALPHA = 0.78f;
constexpr float COMES_WITHIN = 0.2f;          // of the amount: from nothing to all of a cloud
constexpr float LEAST_SEEN = 0.02f;           // of a whole cloud; less isn't worth a picture
constexpr std::size_t MOST_GROUNDS = 4000;    // kept heights: about ten times as many as there are squares around a camera

// What is left to chance in each square.
enum Chance : std::uint32_t { IS_THERE, PLACE_X, PLACE_Y, CLOUD_SIZE, IS_MIRRORED };

// From 0 to 1, the same on every PC.
float chanceOf(std::int32_t column, std::int32_t row, Chance kind) {
    std::uint32_t mixed = static_cast<std::uint32_t>(column) * 1597334677u ^ static_cast<std::uint32_t>(row) * 3812015801u ^ (kind + 1) * 2798796415u;
    mixed = (mixed ^ mixed >> 15) * 2246822519u;
    mixed = (mixed ^ mixed >> 13) * 3266489917u;
    return static_cast<float>((mixed ^ mixed >> 16) & 0xFFFFF) / static_cast<float>(0x100000);
}

}  // namespace

void FogClouds::add(std::vector<Sprite>& sprites, TextureId picture, const FogCloudLook& look, const Vec3f& eye, const Vec2f& ahead, float bike_ahead, const Ground& ground) {
    if (!(look.amount > 0)) {
        return;
    }
    if (m_grounds.size() > MOST_GROUNDS) {
        m_grounds.clear();
    }
    const auto squareOf = [](float metres) { return static_cast<std::int32_t>(std::floor(metres / SQUARE)); };
    for (std::int32_t row = squareOf(eye.y - FARTHEST); row <= squareOf(eye.y + FARTHEST); row++) {
        for (std::int32_t column = squareOf(eye.x - FARTHEST); column <= squareOf(eye.x + FARTHEST); column++) {
            const float there = std::clamp((look.amount * (1 + COMES_WITHIN) - chanceOf(column, row, IS_THERE)) / COMES_WITHIN, 0.0f, 1.0f);
            const Vec3f place = {(static_cast<float>(column) + chanceOf(column, row, PLACE_X)) * SQUARE,
                                 (static_cast<float>(row) + chanceOf(column, row, PLACE_Y)) * SQUARE, eye.z};
            const float x = place.x - eye.x, y = place.y - eye.y;
            const float before = x * ahead.x + y * ahead.y;
            const float nearness = std::clamp((before - bike_ahead - NEAR_GONE) / (NEAR_FULL - NEAR_GONE), 0.0f, 1.0f);
            const float left_nearby = nearness * nearness * (3 - 2 * nearness);
            const float left_far_away = std::clamp(2 - 2 * std::hypot(x, y) / FARTHEST, 0.0f, 1.0f);
            const float seen = there * left_nearby * left_far_away;
            if (seen < LEAST_SEEN) {
                continue;
            }
            const std::optional<float> height = groundAt(column, row, place, ground);
            if (!height) {
                continue;
            }
            const float size = chanceOf(column, row, CLOUD_SIZE);
            Sprite& cloud = sprites.emplace_back();
            cloud.texture = picture;
            cloud.position = {place.x, place.y, 0};
            cloud.width = 2 * between(LEAST_HALF_WIDTH, MOST_HALF_WIDTH, size);
            cloud.height = cloud.width * HEIGHT_OF_WIDTH;
            cloud.position.z = *height + cloud.height / 2 * (1 - SUNK);
            cloud.stands_along = Vec2f{ahead.y, -ahead.x};
            cloud.mirror_x = chanceOf(column, row, IS_MIRRORED) < 0.5f;
            cloud.color = {look.color.red, look.color.green, look.color.blue, MOST_ALPHA * seen};
            cloud.in_fog = true;
            cloud.catches_light = true;
        }
    }
}

std::optional<float> FogClouds::groundAt(std::int32_t column, std::int32_t row, const Vec3f& place, const Ground& ground) {
    const std::uint64_t square = std::uint64_t(static_cast<std::uint32_t>(column)) << 32 | static_cast<std::uint32_t>(row);
    const auto [found, is_new] = m_grounds.try_emplace(square);
    if (is_new) {
        GroundPoint point;
        point.x = place.x * GROUND_UNITS_PER_METRE;
        point.y = place.y * GROUND_UNITS_PER_METRE;
        point.z = (place.z + SEARCH_ABOVE) * GROUND_UNITS_PER_METRE;
        RR_objInit(point);
        if (RR_objUpdateGround(ground, point)) {
            found->second = point.z / GROUND_UNITS_PER_METRE;
        }
    }
    return found->second;
}
