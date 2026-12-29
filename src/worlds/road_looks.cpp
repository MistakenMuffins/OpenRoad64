#include "road_looks.hpp"

#include <array>
#include <cmath>
#include <string_view>

namespace {

using enum MiddleLine;

constexpr float ONE_PIXEL = 1.5f / 128, TWO_PIXELS = 2.0f / 128;  // edge lines so wide, beside the first pixel

// In the order of RoadLook.
constexpr std::array<RoadLookInfo, ROAD_LOOK_COUNT> LOOKS = {{
    {"", PLAIN_ASPHALT, 12, 0, NONE, false},
    {"world.look.painted", PLAIN_ASPHALT, 12, 0, NONE, false},
    {"world.look.two_lanes", TEXTURE_RD_2LANE2YL_WL_532, 12.5f, TWO_PIXELS, DOUBLE, true},
    {"world.look.two_lanes_dashed", TEXTURE_RD_2LANEDYL_WL_758, 12, TWO_PIXELS, DASHED, true},
    {"world.look.three_lanes", TEXTURE_RD_3LANE_2YL_1DL_704, 21, ONE_PIXEL, DOUBLE, false},
    {"world.look.turn_lane", TEXTURE_RD_3LANE_MIDTRNLANE_868, 21, ONE_PIXEL, DOUBLE, false},
    {"world.look.four_lanes", TEXTURE_RD_4LANE_2YL_WL_590, 23.5f, ONE_PIXEL, DOUBLE, true},
    {"world.look.street", TEXTURE_RD_2LANE2YL_635, 10.5f, 0, DOUBLE, true},
    {"world.look.street_dashed", TEXTURE_RD_2LANEDYL_757, 12, 0, DASHED, true},
    {"world.look.four_lane_street", TEXTURE_RD_4LANE_2YL_467, 24, 0, DOUBLE, true},
    {"world.look.five_lane_street", TEXTURE_RD_5LANE_MIDTRNLANE_130, 24, 0, DOUBLE, false},
    {"world.look.six_lane_street", TEXTURE_RD_6LANE_2YL_84, 35.5f, 0, DOUBLE, true},
    {"world.look.dirt", TEXTURE_DR_2LANEDIRT_708, 10.5f, 0, NONE, false},
    {"world.look.plain", PLAIN_ASPHALT, 12, 0, NONE, true},
    {"world.look.plain_edge_lines", EDGE_LINES, 12, TWO_PIXELS, NONE, true},
}};

// How the names of the game's pictures begin. The first one that fits counts.
struct Family {
    std::string_view name;
    RoadLook look;
};
constexpr Family FAMILIES[] = {
    {"base:texture_rd_2lane2yl_wl", RoadLook::TWO_LANES},
    {"base:texture_rd_2lane2yl", RoadLook::STREET},
    {"base:texture_rd_2lanedyl_wl", RoadLook::TWO_LANES_DASHED},
    {"base:texture_rd_2lanedyl", RoadLook::STREET_DASHED},
    {"base:texture_rd_3lane_midtrnlane", RoadLook::TURN_LANE},
    {"base:texture_rd_3lane", RoadLook::THREE_LANES},
    {"base:texture_rd_4lane_2yl_wl", RoadLook::FOUR_LANES},
    {"base:texture_rd_4lane_2yl", RoadLook::FOUR_LANE_STREET},
    {"base:texture_rd_5lane", RoadLook::FIVE_LANE_STREET},
    {"base:texture_rd_6lane", RoadLook::SIX_LANE_STREET},
    {"base:texture_dr_2lanedirt", RoadLook::DIRT},
    {"base:texture_rd_intersect", RoadLook::AUTOMATIC},
    {"base:texture_rd_schoolxwalk", RoadLook::AUTOMATIC},
    {"base:texture_rd_rrtracks_blackto", RoadLook::AUTOMATIC},
};

bool isSame(const LightColor& a, const LightColor& b) { return a.red == b.red && a.green == b.green && a.blue == b.blue; }

}  // namespace

const RoadLookInfo& infoOf(RoadLook look) { return LOOKS[static_cast<std::size_t>(look)]; }

RoadLook lookOf(const WorldRoad& road) {
    if (road.look != RoadLook::AUTOMATIC) {
        return road.look;
    }
    const WorldRoad usual;
    if (!isSame(road.color, usual.color) || !isSame(road.line_color, usual.line_color)) {
        return RoadLook::PAINTED;
    }
    const MiddleLine middle = road.middle == SOLID ? DOUBLE : road.middle;  // the game has no single one
    RoadLook nearest = RoadLook::PLAIN;
    float least = 1e9f;
    for (std::size_t i = 0; i < LOOKS.size(); i++) {
        const float off = std::fabs(LOOKS[i].width - road.width);
        if (LOOKS[i].is_automatic && LOOKS[i].middle == middle && (LOOKS[i].edge_line > 0) == road.has_edge_lines && off < least) {
            least = off;
            nearest = static_cast<RoadLook>(i);
        }
    }
    return nearest;
}

GroundRoad groundRoadOf(const TextId& picture) {
    for (const Family& family : FAMILIES) {
        if (picture.text().starts_with(family.name)) {
            return {true, family.look};
        }
    }
    return {};
}
