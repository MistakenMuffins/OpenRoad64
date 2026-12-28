// Patches of fog that lie on the ground all over the world, to ride through. From our Atmos mod for the recompiled game.
//
// There is no list of them: each square of the ground has its own one or none, which follows from the square's number.
// So they stay where they are, and everybody sees the same ones.
#pragma once

#include <cstdint>
#include <optional>
#include <unordered_map>
#include <vector>

#include "game/physics/ground.hpp"
#include "render/scene.hpp"

struct FogCloudLook {
    float amount = 0;  // Weather::fog_clouds
    Rgba color;
};

class FogClouds {
public:
    // Those around `eye`, for a camera that looks along `ahead`: level, with length 1. `bike_ahead`: how far in front of the
    // camera its bike is.
    void add(std::vector<Sprite>& sprites, TextureId picture, const FogCloudLook& look, const Vec3f& eye, const Vec2f& ahead, float bike_ahead,
             const Ground& ground);

private:
    std::optional<float> groundAt(std::int32_t column, std::int32_t row, const Vec3f& place, const Ground& ground);

    std::unordered_map<std::uint64_t, std::optional<float>> m_grounds;  // of the squares that were near, as a search takes long
};
