#include "mods/lua_riders.hpp"

#include <cmath>

#include "game/core/angles.hpp"
#include "game/race/racer_info.hpp"
#include "game/riders/cpu_rider.hpp"
#include "mods/lua_things.hpp"

namespace {

constexpr float FASTEST_JOIN = 100;  // metres a second

// --- Values ---

int riderSetValues(World& world, Rider& rider, const Args& args) {
    args.expectCount(1);
    const Options options(args, 0, {"grip", "power", "top_speed", "gravity", "damage_taken", "damage_dealt"});
    RiderValues values = rider.machine.values;  // a mistake in one of them changes none
    for (const RiderValueRange& range : RIDER_VALUES) {
        values.*range.member = options.number(range.name, range.least, range.most, values.*range.member);
    }
    const bool has_new_grip = values.grip != rider.machine.values.grip;
    rider.machine.values = values;
    if (has_new_grip) {
        refreshGrip(world, rider);
    }
    return 0;
}
int riderValues(ScriptState& state, const Rider& rider, const Args& args) {
    sol::table values = state.sandbox.lua().create_table();
    for (const RiderValueRange& range : RIDER_VALUES) {
        values.raw_set(range.name, rider.machine.values.*range.member);
    }
    return giveBack(args, values);
}

// --- In the race or out of it ---

int riderIsBesideRace(const World&, const Rider& rider, const Args& args) { return giveBack(args, rider.is_beside_race); }

// Gives whether it will happen.
int wish(Rider& rider, const Args& args, StateOrder wanted, bool is_possible) {
    args.expectCount(0);
    if (is_possible) {
        rider.wish = wanted;
    }
    return giveBack(args, is_possible);
}
bool isRacing(const World& world, const Rider& rider) { return world.race.phase == RacePhase::RACING && rider.info.racing; }

int riderPutBack(World& world, Rider& rider, const Args& args) {
    const bool rides_along = rider.is_beside_race && !rider.info.wrecked && world.race.phase == RacePhase::RACING;
    return wish(rider, args, StateOrder::PUT_BACK, (isRacing(world, rider) || rides_along) && rider.machine.health >= 0);
}
int riderFinish(World& world, Rider& rider, const Args& args) { return wish(rider, args, StateOrder::FINISH, isRacing(world, rider)); }
int riderBust(World& world, Rider& rider, const Args& args) { return wish(rider, args, StateOrder::BUST, isRacing(world, rider)); }

int raceRemoveRider(ScriptState& state, const Args& args) {
    World& world = raceToChange(state, args.call());
    const RiderId id = toRider(state, args.call(), args.only());
    const Rider& rider = *world.riders.find(id);
    if (isSomebodys(rider)) {
        fail("{}: {} is a player, who can't be removed", args.call().text(), rider.name);
    }
    if (rider.info.is_cop) {
        fail("{}: {} is one of the police, see race.removePolice", args.call().text(), rider.name);
    }
    world.riders.remove(id);
    return 0;
}

// --- Places on the track ---

// Four values: x, y, about how high the road is there, and which way it goes.
int racePlaceAt(ScriptState& state, const Args& args) {
    const World& world = raceFor(state, args.call());
    if (args.count() == 0) {
        args.expectCount(1);
    }
    args.expectAtMost(2);
    const float distance = toFloat(args.call(), "a number of metres", args[0]);
    const float offset = args.count() == 2 ? toFloat(args.call(), "a number of metres", args[1]) : 0;
    if (!(std::fabs(offset) <= FARTHEST_FROM_ROAD)) {
        fail("{}: at most {} metres beside the road, got {}", args.call().text(), FARTHEST_FROM_ROAD, offset);
    }
    const TrackPath* const path = roadPathOf(world);
    if (path == nullptr || !(distance >= 0 && distance <= FARTHEST_ORDER) || distInLap(*path, distance) > path->path_length) {
        return giveBack(args, sol::lua_nil);
    }
    state.sandbox.useSteps(path->nodeCount() / 2);
    RacerInfo start;
    RR_racerInfoReset(*path, start);
    int node = 0;
    float t = 0;
    RR_racerInfoPlaceAt(*path, distInLap(*path, distance), start, node, t);
    const Bezier2 curve = path->nodeCurve(node);
    const Vec2f middle = RR_bezier2Point(curve, t);
    const Vec2f to_left = RR_bezier2Normal(curve, t);
    const auto level = static_cast<std::size_t>(node / 2);
    const float height = path->road_levels[level].height;
    const float next_height = level + 1 < path->road_levels.size() ? path->road_levels[level + 1].height : height;
    giveBack(args, middle.x - to_left.x * offset);
    giveBack(args, middle.y - to_left.y * offset);
    giveBack(args, height + (next_height - height) * t);
    const float heading = std::atan2(-to_left.x, to_left.y) * 180 / PI;
    giveBack(args, heading < 0 ? heading + 360 : heading);
    return 4;
}

constexpr RiderFunction VALUE_RIDER_FUNCTIONS[] = {
    {"setValues", nullptr, riderSetValues},
    {"values", nullptr, nullptr, riderValues},
    {"isBesideRace", riderIsBesideRace},
    {"putBack", nullptr, riderPutBack},
    {"finish", nullptr, riderFinish},
    {"bust", nullptr, riderBust},
};

constexpr GameFunction RIDER_RACE_FUNCTIONS[] = {
    {"race", "removeRider", raceRemoveRider},
    {"race", "placeAt", racePlaceAt},
};

}  // namespace

std::span<const RiderFunction> valueRiderFunctions() { return VALUE_RIDER_FUNCTIONS; }
std::span<const GameFunction> riderFunctions() { return RIDER_RACE_FUNCTIONS; }

void readJoining(const Options& options, Rider& rider) {
    rider.is_beside_race = options.has("in_race") && !options.isOn("in_race");
    if (!options.has("x") && !options.has("y")) {
        for (const char* const name : {"z", "heading", "speed"}) {
            if (options.has(name)) {
                fail("{} goes with `x` and `y`", options.placeOf(name).text());
            }
        }
        return;
    }
    rider.join_place = {true,
                        {readCoordinate(options, "x"), readCoordinate(options, "y"), options.number("z", -FARTHEST_ORDER, FARTHEST_ORDER, 0)},
                        toRadians(options.number("heading", -MOST_DEGREES, MOST_DEGREES, 0)),
                        options.number("speed", 0, FASTEST_JOIN, 0)};
}
