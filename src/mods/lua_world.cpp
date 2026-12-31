#include "mods/lua_world.hpp"

#include <algorithm>
#include <cmath>
#include <optional>
#include <vector>

#include "game/cars/beside_road.hpp"
#include "game/core/angles.hpp"
#include "game/physics/ground.hpp"
#include "game/physics/straight_line.hpp"
#include "game/race/racer_info.hpp"
#include "game/race/road_place.hpp"
#include "mods/lua_enum.hpp"
#include "mods/lua_things.hpp"

namespace {

constexpr int LOOKED_AT_PER_STEP = 5;    // triangles and walls, as fast as one of Lua's steps
constexpr int NODES_PER_STEP = 5;        // of the track's path
constexpr std::int64_t STEPS_PER_SEARCH = 20;

const WorldMap& mapOf(const World& world, const CallName& call) {
    if (world.content.map == nullptr) {
        fail("{}: this race knows nothing about its world", call.text());
    }
    return *world.content.map;
}
const TrackPath& trackOf(const World& world, const CallName& call) {
    const TrackPath* const path = roadPathOf(world);
    if (path == nullptr) {
        fail("{}: this track has no road", call.text());
    }
    return *path;
}

// One of the numbers that a function is given.
float numberOf(const Args& args, int which, const char* what, float least, float most) {
    const float number = toFloat(args.call(), what, args[which]);
    if (!(number >= least && number <= most)) {
        fail("{} needs {} from {} to {}, got {}", args.call().text(), what, least, most, number);
    }
    return number;
}
float coordinateOf(const Args& args, int which, const char* what) { return numberOf(args, which, what, -FARTHEST_ORDER, FARTHEST_ORDER); }

// The highest ground that isn't higher than `below`, else the lowest above that.
const GroundLevel* levelBelow(const std::vector<GroundLevel>& levels, float below) {
    const GroundLevel* found = nullptr;
    for (const GroundLevel& level : levels) {
        const bool is_below = level.height <= below;
        const bool is_found_below = found != nullptr && found->height <= below;
        if (found == nullptr || (is_below ? !is_found_below || level.height > found->height : !is_found_below && level.height < found->height)) {
            found = &level;
        }
    }
    return found;
}

int raceGroundAt(ScriptState& state, const Args& args) {
    constexpr float STEP = 1;  // metres: so much higher still counts as below `z`, as somebody's place may be a little in the ground
    const World& world = raceFor(state, args.call());
    args.expectAtMost(3);
    const float x = coordinateOf(args, 0, "an x");
    const float y = coordinateOf(args, 1, "a y");
    const float z = args[2].get_type() != sol::type::lua_nil ? coordinateOf(args, 2, "a z") + STEP : FARTHEST_ORDER;
    const std::vector<GroundLevel> levels = groundLevels({mapOf(world, args.call()), world.content.ride_tuning.surfaces}, x, y);
    state.sandbox.useSteps(STEPS_PER_SEARCH);
    const GroundLevel* const level = levelBelow(levels, z);
    if (level == nullptr) {
        return giveBack(args, sol::lua_nil);
    }
    giveBack(args, level->height);
    giveBack(args, enumToText(level->surface));
    return 2;
}

// As high as the road, or as the ground beside it: of several that which is nearest to the road's height.
float heightBeside(const Ground& ground, const Vec2f& pos, float road) {
    const std::vector<GroundLevel> levels = groundLevels(ground, pos.x, pos.y);
    const auto nearest = std::ranges::min_element(levels, {}, [&](const GroundLevel& level) { return std::fabs(level.height - road); });
    return nearest != levels.end() ? nearest->height : road;
}

int raceTrackPoint(ScriptState& state, const Args& args) {
    const World& world = raceFor(state, args.call());
    args.expectAtMost(2);
    const TrackPath& path = trackOf(world, args.call());
    const float distance = distInLap(path, numberOf(args, 0, "a distance", 0, FARTHEST_ORDER));
    const float side = args.count() == 2 ? coordinateOf(args, 1, "metres to the side") : 0;
    const Ground ground = {mapOf(world, args.call()), world.content.ride_tuning.surfaces};
    state.sandbox.useSteps(STEPS_PER_SEARCH + path.nodeCount() / NODES_PER_STEP);
    if (distance > path.path_length) {
        return giveBack(args, sol::lua_nil);
    }
    RacerInfo start;
    RR_racerInfoReset(path, start);
    int node = 0;
    float t = 0;
    RR_racerInfoPlaceAt(path, distance, start, node, t);
    const Bezier2 curve = path.nodeCurve(node);
    const Vec2f middle = RR_bezier2Point(curve, t);
    const Vec2f to_left = RR_bezier2Normal(curve, t);
    const Vec2f along = RR_bezier2Tangent(curve, t);
    const Vec2f pos = {middle.x - to_left.x * side, middle.y - to_left.y * side};
    const float road = roadHeight(path, ground, node, t);
    const float heading = std::atan2(along.y, along.x) * 180 / PI;
    giveBack(args, pos.x);
    giveBack(args, pos.y);
    giveBack(args, side == 0 ? road : heightBeside(ground, pos, road));
    giveBack(args, heading < 0 ? heading + 360 : heading);
    return 4;
}

int raceTrackPlace(ScriptState& state, const Args& args) {
    const World& world = raceFor(state, args.call());
    args.expectCount(2);
    const TrackPath& path = trackOf(world, args.call());
    const Vec2f pos = {coordinateOf(args, 0, "an x"), coordinateOf(args, 1, "a y")};
    state.sandbox.useSteps(STEPS_PER_SEARCH + path.nodeCount() / NODES_PER_STEP);
    const std::optional<RoadPlace> place = findRoadPlace(path, pos);
    if (!place) {
        return giveBack(args, sol::lua_nil);
    }
    giveBack(args, place->dist);
    giveBack(args, place->offset);
    return 2;
}

// Of a rider, a person or a vehicle not the place on the ground, or each bump would be in the way.
Vec3f eyesOf(const World& world, const Aim& aim) {
    constexpr float EYES = 1;  // metres
    Vec3f place = placeOf(world, aim);
    place.z += aim.kind == AimKind::PLACE ? 0 : EYES;
    return place;
}

int raceIsWayFree(ScriptState& state, const Args& args) {
    const World& world = raceFor(state, args.call());
    args.expectCount(2);
    const Vec3f from = eyesOf(world, aimFromLua(state, args.call(), args[0]));
    const Vec3f to = eyesOf(world, aimFromLua(state, args.call(), args[1]));
    const LineSearch search = lookAlong(world, mapOf(world, args.call()), from, to);
    state.sandbox.useSteps(STEPS_PER_SEARCH + search.looked_at / LOOKED_AT_PER_STEP);
    giveBack(args, !search.met);
    if (!search.met) {
        return 1;
    }
    giveBack(args, search.met->x);
    giveBack(args, search.met->y);
    giveBack(args, search.met->z);
    return 4;
}

// Trees, bushes and cactuses. race.things leaves them out, as they can't be taken and have no lights.
int raceTreesNear(ScriptState& state, const Args& args) {
    constexpr int TREES_PER_STEP = 20;    // looked through as fast as one of Lua's steps
    constexpr int STEPS_PER_TREE = 100;   // for its table
    const World& world = raceFor(state, args.call());
    args.expectCount(2);
    const Vec3f middle = placeOf(world, aimFromLua(state, args.call(), args[0]));
    const float metres = toMetres(args.call(), args[1]);
    const WorldMap& map = mapOf(world, args.call());
    struct Found {
        float dist_sq = 0;
        const SceneryItem* tree = nullptr;
    };
    std::vector<Found> found;
    std::size_t looked_at = 0;
    for (const WorldCell& cell : map.cells) {
        looked_at += cell.scenery.size();
        for (const SceneryItem& item : cell.scenery) {
            if (!item.is_here || !item.faces_camera) {
                continue;
            }
            if (const float dist_sq = RR_vec3DistanceSq(item.position, middle); dist_sq <= metres * metres) {
                found.push_back({dist_sq, &item});
            }
        }
    }
    state.sandbox.useSteps(static_cast<std::int64_t>(looked_at) / TREES_PER_STEP + static_cast<std::int64_t>(found.size()) * STEPS_PER_TREE);
    std::ranges::stable_sort(found, {}, &Found::dist_sq);
    sol::table list = state.sandbox.lua().create_table(static_cast<int>(found.size()));
    for (std::size_t i = 0; i < found.size(); i++) {
        const SceneryItem& tree = *found[i].tree;
        const float height = static_cast<float>(map.object_kinds[static_cast<std::size_t>(tree.kind)].height_cm) * 0.01f * tree.scale.z;
        list.raw_set(static_cast<int>(i) + 1, state.sandbox.lua().create_table_with("model", tree.model.text(), "x", tree.position.x, "y", tree.position.y, "z",
                                                                                   tree.position.z, "height", height));
    }
    return giveBack(args, list);
}

constexpr GameFunction WORLD_FUNCTIONS[] = {
    {"race", "groundAt", raceGroundAt},
    {"race", "trackPoint", raceTrackPoint},
    {"race", "trackPlace", raceTrackPlace},
    {"race", "isWayFree", raceIsWayFree},
    {"race", "treesNear", raceTreesNear},
};

}  // namespace

std::span<const GameFunction> worldFunctions() { return WORLD_FUNCTIONS; }
