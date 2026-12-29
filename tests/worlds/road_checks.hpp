// Looks at the ground of a map as a wheel does that rolls over it.
#pragma once

#include <algorithm>
#include <cmath>
#include <cstdio>

#include "game/core/float_mode.hpp"
#include "game/physics/ground.hpp"
#include "worlds/road_maker.hpp"

struct RollResult {
    int gaps = 0;        // no ground at all
    int bumps = 0;       // a step that is higher than allowed
    float highest_bump = 0;
    float road_part = 0;  // how much of the way was on a road
};

// Every few centimetres from a to b, beginning on the ground that is nearest to `height`.
inline RollResult roll(const Ground& ground, const Vec2f& a, const Vec2f& b, float height, float most_bump) {
    constexpr float STEP = 0.05f;
    constexpr float ABOVE = 0.5f;  // a bike looks for the ground from its middle, not from its wheels
    const ConsoleFloats float_mode;
    RollResult result;
    GroundPoint wheel;
    const int steps = static_cast<int>(RR_vec2Distance(a, b) / STEP);
    float last = height;
    for (int i = 0; i <= steps; i++) {
        const float part = static_cast<float>(i) / static_cast<float>(steps);
        wheel.x = (a.x + (b.x - a.x) * part) * GROUND_UNITS_PER_METRE;
        wheel.y = (a.y + (b.y - a.y) * part) * GROUND_UNITS_PER_METRE;
        wheel.z = (last + ABOVE) * GROUND_UNITS_PER_METRE;
        if (!RR_objUpdateGround(ground, wheel)) {
            result.gaps++;
            continue;
        }
        const float now = wheel.z / GROUND_UNITS_PER_METRE;
        const float bump = i > 0 ? std::fabs(now - last) : 0;
        result.highest_bump = std::max(result.highest_bump, bump);
        result.bumps += bump > most_bump ? 1 : 0;
        result.road_part += wheel.now.surface == Surface::ROAD ? 1.0f / static_cast<float>(steps + 1) : 0;
        last = now;
    }
    return result;
}

struct RoadResult {
    int sections = 0;
    int bridges = 0;  // sections of them: not crossed
    int gaps = 0, bumps = 0;
    float highest_bump = 0;
    int not_on_road = 0;    // crossings whose middle isn't on the road
    float along_road = 1;   // how much of the whole way along it is on the road
    float highest_along = 0;
};

// Rolls over the road from side to side in many places, and all along it.
inline RoadResult rollOver(const Ground& ground, const RoadShape& shape, float most_bump) {
    RoadResult result;
    constexpr float BESIDE = 6;
    const auto at = [](const RoadSection& section, float out) { return Vec2f{section.middle.x + section.to_left.x * out, section.middle.y + section.to_left.y * out}; };
    for (std::size_t i = 1; i + 1 < shape.sections.size(); i++) {
        const RoadSection& section = shape.sections[i];
        const RoadSection& next = shape.sections[i + 1];
        RoadSection between = section;
        between.middle = {(section.middle.x * 2 + next.middle.x) / 3, (section.middle.y * 2 + next.middle.y) / 3};
        if (section.left.is_bridge || section.right.is_bridge || next.left.is_bridge || next.right.is_bridge) {
            result.bridges++;
            continue;  // one falls off
        }
        for (const RoadSection& here : {section, between}) {
            const float left = shape.half_width + here.left.run + BESIDE, right = -shape.half_width - here.right.run - BESIDE;
            for (const auto& [from, to, height] : {std::tuple{left, right, here.left.foot}, std::tuple{right, left, here.right.foot}}) {
                const RollResult rolled = roll(ground, at(here, from), at(here, to), height, most_bump);
                result.sections++;
                result.gaps += rolled.gaps;
                result.bumps += rolled.bumps;
                result.highest_bump = std::max(result.highest_bump, rolled.highest_bump);
                const float wanted = shape.half_width * 2 / (left - right);
                result.not_on_road += rolled.road_part < wanted * 0.9f ? 1 : 0;
            }
        }
    }
    float on_road = 0, all = 0;
    for (std::size_t i = 1; i + 2 < shape.sections.size(); i++) {
        const RoadSection& section = shape.sections[i];
        const RollResult rolled = roll(ground, section.middle, shape.sections[i + 1].middle, std::max(section.left.height, section.right.height), most_bump);
        result.gaps += rolled.gaps;
        result.highest_along = std::max(result.highest_along, rolled.highest_bump);
        on_road += rolled.road_part;
        all += 1;
    }
    result.along_road = all > 0 ? on_road / all : 0;
    std::printf("      %d crossings, %d on bridges: %d gaps, %d bumps, the highest %.2f m, %d not on the road; along it %.3f on the road, bumps up to %.2f m\n", result.sections, result.bridges, result.gaps,
                result.bumps, result.highest_bump, result.not_on_road, result.along_road, result.highest_along);
    return result;
}

inline bool isSameCell(const WorldCell& a, const WorldCell& b) {
    const auto same_square = [](const CellSquare& x, const CellSquare& y) {
        const auto same = [](const ListPart& p, const ListPart& q) { return p.first == q.first && p.count == q.count; };
        return same(x.ground, y.ground) && same(x.walls, y.walls) && same(x.scenery, y.scenery);
    };
    return a.exists == b.exists && a.scenery.size() == b.scenery.size() && a.scenery_numbers == b.scenery_numbers && a.ground_triangles == b.ground_triangles &&
           a.ground_corners.size() == b.ground_corners.size() && a.ground_groups.size() == b.ground_groups.size() && a.mesh.indices == b.mesh.indices &&
           std::ranges::equal(a.squares, b.squares, same_square);
}
