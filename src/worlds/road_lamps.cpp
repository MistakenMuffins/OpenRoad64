#include "road_lamps.hpp"

#include <algorithm>
#include <cmath>

#include "game/core/angles.hpp"
#include "road_edges.hpp"
#include "road_ground.hpp"

std::vector<WorldProp> lampsAlong(const WorldMap& map, const RoadLamps& lamps, const RoadShape& shape) {
    constexpr float BESIDE = 1.2f, ON_BRIDGE = 0.25f;  // metres from the road's edge
    constexpr float FROM_MOUTH = 12;                   // here riders turn off
    constexpr float MOST_BELOW = 3;                    // the ground, below the road's edge
    std::vector<WorldProp> props;
    if (shape.sections.size() < 2) {
        return props;
    }
    const float from = shape.start_mouth ? FROM_MOUTH : 0, to = shape.length - (shape.end_mouth ? FROM_MOUTH : 0);
    const auto put = [&](const RoadSection& section, bool is_left) {
        const RoadSection::Side& side = is_left ? section.left : section.right;
        const float way = (is_left ? 1.0f : -1.0f) * (shape.half_width + (side.is_bridge ? ON_BRIDGE : BESIDE));
        WorldProp prop;
        prop.model = lamps.model;
        prop.position = {section.middle.x + section.to_left.x * way, section.middle.y + section.to_left.y * way, side.height};
        if (!side.is_bridge) {
            const std::optional<GroundSample> ground = groundNear(map, prop.position.x, prop.position.y, side.height);
            if (!ground || ground->surface == Surface::ROAD || std::fabs(ground->height - side.height) > MOST_BELOW || isOnGameRoad(map, prop.position)) {
                return;
            }
            prop.position.z = ground->height;
        }
        // The arm reaches along the model's x axis.
        const Vec2f in = is_left ? Vec2f{-section.to_left.x, -section.to_left.y} : section.to_left;
        prop.turn.z = std::round(RR_atan2Fast(in.y, in.x) * 180 / PI * 100) / 100;
        props.push_back(std::move(prop));
    };
    bool is_left = lamps.sides != LampSides::RIGHT;
    for (float dist = from + std::min(lamps.every, to - from) / 2; dist < to; dist += lamps.every) {
        const auto next = std::ranges::lower_bound(shape.sections, dist, {}, &RoadSection::dist);
        const RoadSection& section = next != shape.sections.end() ? *next : shape.sections.back();
        put(section, is_left);
        if (lamps.sides == LampSides::BOTH) {
            put(section, !is_left);
        } else if (lamps.sides == LampSides::IN_TURNS) {
            is_left = !is_left;
        }
    }
    return props;
}
