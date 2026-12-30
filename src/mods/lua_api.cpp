#include "mods/lua_api.hpp"

#include <algorithm>
#include <bit>
#include <cmath>
#include <format>
#include <functional>
#include <initializer_list>
#include <optional>
#include <variant>

#include "assets/animation_file.hpp"
#include "assets/asset_names.hpp"
#include "assets/glb.hpp"
#include "assets/mod_assets.hpp"
#include "assets/heard_names.hpp"
#include "assets/model_places.hpp"
#include "core/lang.hpp"
#include "debug/log.hpp"
#include "game/core/angles.hpp"
#include "game/core/quat.hpp"
#include "game/physics/weapons.hpp"
#include "game/race/race.hpp"
#include "game/race/racer_info.hpp"
#include "game/race/rules.hpp"
#include "game/race/track_path.hpp"
#include "game/riders/cpu_rider.hpp"
#include "game/riders/pick.hpp"
#include "game/things/seats.hpp"
#include "mods/lua_seats.hpp"
#include "mods/lua_enum.hpp"
#include "mods/lua_lights.hpp"
#include "mods/lua_pieces.hpp"
#include "mods/lua_orders.hpp"
#include "mods/lua_objects.hpp"
#include "mods/lua_people.hpp"
#include "mods/lua_play.hpp"
#include "mods/lua_police.hpp"
#include "mods/lua_riders.hpp"
#include "mods/lua_save.hpp"
#include "mods/lua_talk.hpp"
#include "mods/lua_tasks.hpp"
#include "mods/lua_things.hpp"
#include "mods/lua_vehicles.hpp"
#include "mods/lua_world.hpp"
#include "mods/mod_files.hpp"
#include "mods/mod_lang.hpp"

namespace {

// Adding something takes memory outside of Lua too, so it counts as more than one step.
constexpr std::int64_t STEPS_PER_ADDED = 1000;
constexpr std::int64_t BYTES_PER_READ_STEP = 16;  // of a file that is looked at
constexpr int MAX_RANDOM_COUNT = 1 << 24;  // up to here a float holds every whole number
constexpr std::size_t MAX_LANG_ARGS = 8;

// --- When which function works ---

}  // namespace

const World& raceFor(const ScriptState& state, const CallName& call) {
    if (state.is_ui && (state.world == nullptr || state.moment == Moment::LOADING)) {
        fail("{} only works during a race; race.isRunning() tells whether there is one", call.text());
    }
    if (!state.is_ui && state.moment != Moment::RACE) {
        fail("{} only works during a race, in a function given to events.onRaceStart, events.onStep and so on", call.text());
    }
    return *state.world;
}

namespace {

void expectMayChange(const ScriptState& state, const CallName& call) {
    if (state.is_ui) {
        fail("{} changes the race, and ui.lua can only look at it: that belongs into main.lua", call.text());
    }
    if (state.mod->kind == ModKind::VISUAL) {
        fail("{} changes the race, and {} is a visual mod: use \"kind\": \"gameplay\" in its mod.json", call.text(), state.mod->id);
    }
}

}  // namespace

World& raceToChange(const ScriptState& state, const CallName& call) {
    if (!state.is_ui) {
        raceFor(state, call);  // an error at the wrong time
    }
    expectMayChange(state, call);
    return *state.changeable;
}

Content& contentToChange(const ScriptState& state, const CallName& call) {
    if (!state.is_ui && state.moment != Moment::LOADING) {
        fail("{} only works while the mod loads, so that all players have the same", call.text());
    }
    expectMayChange(state, call);
    return state.changeable->content;
}

namespace {

// --- Who somebody is ---

const RiderProfile& toProfile(const World& world, const CallName& call, const sol::object& given) {
    const TextId id = toId(call, "a rider's ID", given);
    const RiderProfile* const profile = world.content.riders.profiles.find(id);
    if (profile == nullptr) {
        fail("{}: there is no rider '{}'", call.text(), id.text());
    }
    return *profile;
}

std::string readRiderName(const Options& options, const char* option) {
    const std::string name = options.text(option);
    if (name.empty() || name.size() > MAX_RIDER_NAME || !isPlainText(name) || name.find_first_of("\r\n\t") != std::string::npos) {
        fail("{} must be 1 to {} bytes of text in one line", options.placeOf(option).text(), MAX_RIDER_NAME);
    }
    return name;
}

// The computer looks at the styles, and gives the tires their grip, when it begins to ride: so it begins once more.
void setCharacter(Rider& rider, const RiderCharacter& character) {
    rider.character = character;
    rider.cpu.is_ready = false;
}

// --- race ---

int raceAddRider(ScriptState& state, const Args& args) {
    World& world = raceToChange(state, args.call());
    args.expectCount(1);
    const Options options(args, 0, {"name", "bike", "control", "profile", "x", "y", "z", "heading", "speed", "in_race"});
    const RiderProfile* const profile = options.has("profile") ? &toProfile(world, options.placeOf("profile"), options.get("profile")) : nullptr;
    const std::string name = options.has("name") || profile == nullptr ? readRiderName(options, "name") : profile->names[0];
    if (!options.has("bike") && world.content.bikes.size() == 0) {
        fail("{}: no mod has added a bike", args.call().text());
    }
    const TextId bike = options.has("bike")  ? toId(options.placeOf("bike"), "a bike's ID", options.get("bike"))
                        : profile != nullptr ? profile->bike
                                             : world.content.bikes[0].id;
    if (world.content.bikes.find(bike) == nullptr) {
        fail("{}: there is no bike '{}'", args.call().text(), bike.text());
    }
    const RiderControl control =
        options.has("control") ? toEnum<RiderControl>(options.placeOf("control"), options.get("control")) : RiderControl::COMPUTER;
    Rider joining;
    readJoining(options, joining);
    state.sandbox.useSteps(STEPS_PER_ADDED);
    const RiderId id = addRider(world, name, bike, control);
    world.riders.find(id)->is_beside_race = joining.is_beside_race;
    world.riders.find(id)->join_place = joining.join_place;
    if (profile != nullptr) {
        Rider& rider = *world.riders.find(id);
        rider.figure = originalFigure(RR_skinPickUnused(world, profile->skin));
        rider.gang = profile->gang;
        rider.character = characterOf(toId(options.placeOf("profile"), "a rider's ID", options.get("profile")), *profile);
    }
    return giveBack(args, riderForLua(state, id));
}

int raceRiders(ScriptState& state, const Args& args) {
    const World& world = raceFor(state, args.call());
    args.expectCount(0);
    std::vector<RiderId> ids;
    for (const auto [id, rider] : world.riders) {
        ids.push_back(id);
    }
    return giveBack(args, ridersForLua(state, ids));
}

int raceTrack(ScriptState& state, const Args& args) {
    args.expectCount(0);
    return giveBack(args, raceFor(state, args.call()).track.text());
}

int raceIsRunning(ScriptState& state, const Args& args) {
    args.expectCount(0);
    return giveBack(args, state.moment != Moment::LOADING && state.world != nullptr && state.world->is_running);
}

int raceStep(ScriptState& state, const Args& args) {
    args.expectCount(0);
    return giveBack(args, raceFor(state, args.call()).step);
}

int raceStepsPerSecond(ScriptState& state, const Args& args) {
    args.expectCount(0);
    return giveBack(args, raceFor(state, args.call()).rules.steps_per_second);
}

int raceChange(ScriptState& state, const Args& args) {
    World& world = raceToChange(state, args.call());
    const TextId track = args.id("a track's ID");
    const TrackKind* const kind = world.content.tracks.find(track);
    if (kind == nullptr) {
        fail("{}: there is no track '{}'", args.call().text(), track.text());
    }
    if (!kind->path || kind->path->nodes.empty()) {
        fail("{}: track '{}' has no road to race on. content.addTrack takes one from `like`", args.call().text(), track.text());
    }
    world.request = RaceRequest{track};
    return 0;
}

// Damage that everybody's blows do, whatever they have picked up.
int raceEverybodysPower(ScriptState& state, const Args& args) {
    args.expectCount(0);
    return giveBack(args, enumToText(raceFor(state, args.call()).race.everybodys_power));
}
int raceSetEverybodysPower(ScriptState& state, const Args& args) {
    raceToChange(state, args.call()).race.everybodys_power = toEnum<PowerUp>(args.call(), args.only());
    return 0;
}

int raceVehicleLights(ScriptState& state, const Args& args) {
    args.expectCount(0);
    return giveBack(args, raceFor(state, args.call()).road_lights.vehicles);
}
int raceSetVehicleLights(ScriptState& state, const Args& args) {
    raceToChange(state, args.call()).road_lights.vehicles = toBool(args.call(), "true or false", args.only());
    return 0;
}
int raceStreetLights(ScriptState& state, const Args& args) {
    args.expectCount(0);
    return giveBack(args, raceFor(state, args.call()).road_lights.street_lamps);
}
int raceSetStreetLights(ScriptState& state, const Args& args) {
    raceToChange(state, args.call()).road_lights.street_lamps = toBool(args.call(), "true or false", args.only());
    return 0;
}
int raceWindowLights(ScriptState& state, const Args& args) {
    args.expectCount(0);
    return giveBack(args, raceFor(state, args.call()).road_lights.windows);
}
int raceSetWindowLights(ScriptState& state, const Args& args) {
    raceToChange(state, args.call()).road_lights.windows = toBool(args.call(), "true or false", args.only());
    return 0;
}

LightKind toSignal(const CallName& call, const sol::object& given) {
    const auto kind = toEnum<LightKind>(call, given);
    if (!isSignal(kind)) {
        fail("{} is for signals such as LightKind.RED, got {}", call.text(), describe(given));
    }
    return kind;
}
int raceSetSignal(ScriptState& state, const Args& args) {
    World& world = raceToChange(state, args.call());
    if (args.count() != 3) {
        args.expectCount(2);
    }
    const LightKind kind = toSignal(args.call(), args[0]);
    const bool is_on = toBool(args.call(), "true or false", args[1]);
    if (args.count() == 3) {
        world.signals.setAt(toThing(args.call(), world, args[2]), lightBit(kind), is_on);
    } else {
        world.signals.setAll(kind, is_on);
    }
    return 0;
}
int raceSignal(ScriptState& state, const Args& args) {
    const World& world = raceFor(state, args.call());
    if (args.count() != 2) {
        args.expectCount(1);
    }
    const LightKind kind = toSignal(args.call(), args[0]);
    const LightRules rules = args.count() == 2 ? world.signals.rulesOf(toThing(args.call(), world, args[1])) : LightRules();
    return giveBack(args, (rules.lit(world.signals.on) & lightBit(kind)) != 0);
}

int raceSetThingLights(ScriptState& state, const Args& args) {
    World& world = raceToChange(state, args.call());
    const LightOrder order = readLights(args, 1);
    world.signals.setAt(toThing(args.call(), world, args[0]), order.kinds, order.is_on);
    return 0;
}
int raceThingLights(ScriptState& state, const Args& args) {
    const World& world = raceFor(state, args.call());
    const LightRules rules = world.signals.rulesOf(toThing(args.call(), world, args[0]));
    return giveLights(args, rules.lit(switchedOn(world.road_lights.street_lamps, world.signals.on)), 1);
}

int racePickups(ScriptState& state, const Args& args) {
    args.expectCount(0);
    sol::table list = state.sandbox.lua().create_table();
    for (const PickupPlace& pickup : raceFor(state, args.call()).race.pickups) {
        const Vec3f& place = pickup.position;
        list.add(state.sandbox.lua().create_table_with("kind", enumToText(pickup.kind), "x", place.x, "y", place.y, "z", place.z));
    }
    return giveBack(args, list);
}
int raceAddPickup(ScriptState& state, const Args& args) {
    World& world = raceToChange(state, args.call());
    args.expectCount(4);
    const auto kind = toEnum<PickupKind>(args.call(), args[0]);
    const auto number = [&](int which) { return toFloat(args.call(), "a kind and three numbers", args[which]); };
    state.sandbox.useSteps(STEPS_PER_ADDED);
    world.race.pickups.push_back({kind, {number(1), number(2), number(3)}});
    return 0;
}
int raceClearPickups(ScriptState& state, const Args& args) {
    args.expectCount(0);
    raceToChange(state, args.call()).race.pickups.clear();
    return 0;
}

int raceExit(ScriptState& state, const Args& args) {
    args.expectCount(0);
    raceToChange(state, args.call()).request = RaceRequest{};
    return 0;
}

int raceRiderCount(ScriptState& state, const Args& args) {
    args.expectCount(0);
    return giveBack(args, raceFor(state, args.call()).riders.size());
}

int racePhase(ScriptState& state, const Args& args) {
    args.expectCount(0);
    return giveBack(args, enumToText(raceFor(state, args.call()).race.phase));
}

int raceTime(ScriptState& state, const Args& args) {
    args.expectCount(0);
    return giveBack(args, raceFor(state, args.call()).race.time);
}

int raceClock(ScriptState& state, const Args& args) {
    args.expectCount(0);
    return giveBack(args, raceFor(state, args.call()).race.clock);
}

int raceIsBigGame(ScriptState& state, const Args& args) {
    args.expectCount(0);
    return giveBack(args, raceFor(state, args.call()).rules.is_big_game);
}

int raceMode(ScriptState& state, const Args& args) {
    args.expectCount(0);
    return giveBack(args, enumToText(raceFor(state, args.call()).rules.mode));
}

int raceLevelOf(ScriptState& state, const Args& args) {
    args.expectCount(0);
    return giveBack(args, enumToText(raceFor(state, args.call()).rules.level));
}

int lapCount(const World& world) {
    const TrackPath* const path = racePathOf(world);
    return path != nullptr ? lapsAfterFirst(*path, world.rules.mode) + 1 : 1;
}

int raceLaps(ScriptState& state, const Args& args) {
    args.expectCount(0);
    return giveBack(args, lapCount(raceFor(state, args.call())));
}

int raceIsCircuit(ScriptState& state, const Args& args) {
    args.expectCount(0);
    const TrackPath* const path = racePathOf(raceFor(state, args.call()));
    return giveBack(args, path != nullptr && path->start != 0 && !modeRules(*state.world).roams);
}

// 3, 2, 1, and 0 for a while after the start.
int raceCountdown(ScriptState& state, const Args& args) {
    args.expectCount(0);
    switch (countdownSign(raceFor(state, args.call()))) {
    case CountdownSign::THREE: return giveBack(args, 3);
    case CountdownSign::TWO: return giveBack(args, 2);
    case CountdownSign::ONE: return giveBack(args, 1);
    case CountdownSign::GO: return giveBack(args, 0);
    case CountdownSign::NONE: break;
    }
    return giveBack(args, sol::lua_nil);
}

// Who has finished comes first, by time; then the others as they are on the road, and last who is out. Where points decide,
// only they count. The computer's police don't take part; players who are the police come before all others, by points.
int raceResults(ScriptState& state, const Args& args) {
    const World& world = raceFor(state, args.call());
    args.expectCount(0);
    std::vector<RiderId> ids;
    for (const auto [id, rider] : world.riders) {
        if (!rider.is_beside_race && (!rider.info.is_cop || (modeRules(world).player_is_cop && isSomebodys(rider)))) {
            ids.push_back(id);
        }
    }
    if (hasScore(world.rules.mode) && !modeRules(world).player_is_cop) {
        std::ranges::stable_sort(ids, {}, [&world](RiderId id) { return world.riders.find(id)->score_place; });
        return giveBack(args, ridersForLua(state, ids));
    }
    std::ranges::stable_sort(ids, {}, [&world](RiderId id) {
        const Rider& rider = *world.riders.find(id);
        const int group = rider.info.is_cop ? -1 : rider.info.finished ? 0 : rider.info.wrecked || rider.info.busted ? 2 : 1;
        return std::pair(group, rider.info.is_cop ? rider.score_place : rider.info.finished ? rider.info.race_time : rider.order);
    });
    return giveBack(args, ridersForLua(state, ids));
}

int raceOwnRiders(ScriptState& state, const Args& args) {
    const World& world = raceFor(state, args.call());
    args.expectCount(0);
    if (!state.is_ui) {
        fail("{} only works in ui.lua: the race itself is the same for everybody", args.call().text());
    }
    std::vector<RiderId> ids = state.own_riders;
    std::erase_if(ids, [&world](RiderId id) { return world.riders.find(id) == nullptr; });
    return giveBack(args, ridersForLua(state, ids));
}

int raceTimeTextForLua(ScriptState&, const Args& args) {
    const float seconds = args.number("a time in seconds");
    return giveBack(args, raceTimeText(static_cast<int>(std::clamp(seconds, 0.0f, 1e7f) * 100 + 0.01f)));
}

// --- sky ---

int skyChangeSun(ScriptState& state, const Args& args) {
    World& world = raceToChange(state, args.call());
    args.expectCount(1);
    const Options options(args, 0, {"height", "rises"});
    const float height = toFloat(options.placeOf("height"), "a number of degrees", options.get("height"));
    if (height < -90 || height > 90) {
        fail("{} must be from -90 to 90 degrees", options.placeOf("height").text());
    }
    if (options.has("rises")) {
        world.sky.sun_rises = toBool(options.placeOf("rises"), "true or false", options.get("rises"));
    }
    world.sky.sun_height = height;
    return 0;
}

int skySunHeight(ScriptState& state, const Args& args) {
    args.expectCount(0);
    return giveNumber(args, raceFor(state, args.call()).sky.sun_height);
}

int raceSetTimeSpeed(ScriptState& state, const Args& args) {
    World& world = raceToChange(state, args.call());
    args.expectCount(1);
    const float speed = args.number("a number, 1 for the usual speed");
    if (!(speed >= SLOWEST_TIME && speed <= FASTEST_TIME)) {
        fail("{} must be from {} to {}", args.call().text(), SLOWEST_TIME, FASTEST_TIME);
    }
    world.time_speed = speed;
    return 0;
}

int raceTimeSpeed(ScriptState& state, const Args& args) {
    args.expectCount(0);
    return giveNumber(args, raceFor(state, args.call()).time_speed);
}

int skySetDayLength(ScriptState& state, const Args& args) {
    World& world = raceToChange(state, args.call());
    args.expectCount(1);
    const float minutes = args.number("a number of minutes");
    if (!(minutes >= 0 && minutes <= LONGEST_DAY)) {
        fail("{} must be from 0 to {} minutes", args.call().text(), LONGEST_DAY);
    }
    world.sky.day_minutes = minutes;
    return 0;
}

int skyDayLength(ScriptState& state, const Args& args) {
    args.expectCount(0);
    return giveNumber(args, raceFor(state, args.call()).sky.day_minutes);
}

int skySetWeatherLength(ScriptState& state, const Args& args) {
    World& world = raceToChange(state, args.call());
    args.expectCount(1);
    const float minutes = args.number("a number of minutes");
    if (!(minutes >= 0 && minutes <= LONGEST_DAY)) {
        fail("{} must be from 0 to {} minutes", args.call().text(), LONGEST_DAY);
    }
    world.sky.weather_minutes = minutes;
    return 0;
}

int skyWeatherLength(ScriptState& state, const Args& args) {
    args.expectCount(0);
    return giveNumber(args, raceFor(state, args.call()).sky.weather_minutes);
}

int skySetWeather(ScriptState& state, const Args& args) {
    World& world = raceToChange(state, args.call());
    args.expectCount(1);
    const Options options(args, 0, {"rain", "snow", "fog", "fog_clouds", "clouds", "darkness", "wind", "lightning", "wet_road", "heat"});
    Weather weather = world.sky.weather;  // a mistake in one part changes none
    for (const auto& [name, part] : WEATHER_PARTS) {
        if (options.has(name)) {
            weather.*part = toFloat(options.placeOf(name), "a number from 0 to 1", options.get(name));
            if (!(weather.*part >= 0 && weather.*part <= 1)) {
                fail("{} must be from 0 to 1", options.placeOf(name).text());
            }
        }
    }
    world.sky.weather = weather;
    return 0;
}

int skyWeather(ScriptState& state, const Args& args) {
    args.expectCount(0);
    const Weather& weather = raceFor(state, args.call()).sky.weather;
    sol::table parts = state.sandbox.lua().create_table();
    for (const auto& [name, part] : WEATHER_PARTS) {
        parts[name] = weather.*part;
    }
    return giveBack(args, parts);
}

// --- content ---

// A bike has over a hundred values that have to fit together, so a new one begins as another. The first one there is, if
// the mod names none.
template <typename Kind>
void readLike(const Options& options, const ContentList<Kind>& list, Kind& kind) {
    if (options.has("like")) {
        const TextId id = toId(options.placeOf("like"), "an ID", options.get("like"));
        const Kind* const like = list.find(id);
        if (like == nullptr) {
            fail("{}: there is no '{}'", options.placeOf("like").text(), id.text());
        }
        if constexpr (requires { kind.name_key; }) {
            const std::string name_key = kind.name_key;
            kind = *like;
            kind.name_key = name_key;
        } else {
            kind = *like;
        }
    }
}

void readBike(const Options& options, const Content& content, BikeKind& bike) {
    readLike(options, content.bikes, bike);
    if (options.has("like") && bike.looks_like.empty()) {
        bike.looks_like = toId(options.placeOf("like"), "an ID", options.get("like"));
    }
    bike.name_key = options.has("name_key") ? options.text("name_key") : bike.name_key;
    BikeParams& params = bike.tuning.bike;
    BodyParams& body = bike.tuning.body;
    // What belongs to a value changes with it.
    const float mass = body.mass;
    options.readPositive("mass", body.mass);
    if (mass > 0) {
        const float scale = body.mass / mass;
        body.inertia = RR_vec3Scale(body.inertia, scale);
        body.inv_inertia = RR_vec3Scale(body.inv_inertia, 1 / scale);
    }
    const float torque = params.max_torque;
    options.readPositive("max_torque", params.max_torque);
    if (torque > 0) {
        params.idle_torque *= params.max_torque / torque;
        params.redline_torque *= params.max_torque / torque;
    }
    const float rpm = params.max_rpm;
    options.readPositive("max_rpm", params.max_rpm);
    if (rpm > 0) {
        params.peak_rpm *= params.max_rpm / rpm;
    }
    options.readPositive("max_braking_torque", params.max_braking_torque);
}
constexpr std::initializer_list<const char*> BIKE_OPTIONS = {"name_key", "like", "mass", "max_torque", "max_rpm", "max_braking_torque"};

void readTrack(const Options& options, const Content& content, TrackKind& track) {
    readLike(options, content.tracks, track);
    track.name_key = options.has("name_key") ? options.text("name_key") : track.name_key;
}
constexpr std::initializer_list<const char*> TRACK_OPTIONS = {"name_key", "like"};

// A style is a list of numbers. Outside of these limits the driving would divide by nothing or steer the wrong way.
template <typename Style>
struct StyleNumber {
    const char* name;
    float Style::*member;
    float least = 0;
    float most = 1e6f;
};
constexpr StyleNumber<DriveStyle> DRIVE_NUMBERS[] = {
    {"steer_stiffness", &DriveStyle::steer_stiffness, 1},
    {"max_error", &DriveStyle::max_error},
    {"grip_bonus", &DriveStyle::grip_bonus, -0.9f, 10},
    {"slide_bonus", &DriveStyle::slide_bonus, -0.9f, 10},
    {"corner_grip", &DriveStyle::corner_grip, 0.05f, 10},
    {"brake_grip", &DriveStyle::brake_grip, 0.05f, 10},
    {"front_slip_limit", &DriveStyle::front_slip_limit, 0, 10},
    {"rear_slip_limit", &DriveStyle::rear_slip_limit, 0, 10},
    {"edge_margin", &DriveStyle::edge_margin, 0, 100},
    {"dodge_stiffness", &DriveStyle::dodge_stiffness, 0.01f, 1000},
    {"gap_stiffness", &DriveStyle::gap_stiffness, 0.01f, 1000},
};
constexpr std::initializer_list<const char*> DRIVE_OPTIONS = {"like", "steer_stiffness", "max_error", "grip_bonus", "slide_bonus", "corner_grip", "brake_grip",
                                                              "front_slip_limit", "rear_slip_limit", "edge_margin", "dodge_stiffness", "gap_stiffness"};
constexpr StyleNumber<PaceStyle> PACE_NUMBERS[] = {
    {"throttle", &PaceStyle::throttle, 0, 1},
    {"ahead_throttle", &PaceStyle::ahead_throttle, 0, 1},
    {"ahead_throttle_range", &PaceStyle::ahead_throttle_range, 0.01f},
    {"ahead_throttle_gap", &PaceStyle::ahead_throttle_gap},
    {"ahead_speed", &PaceStyle::ahead_speed, 0, 10},
    {"ahead_speed_range", &PaceStyle::ahead_speed_range, 0.01f},
    {"ahead_speed_gap", &PaceStyle::ahead_speed_gap},
    {"rubber_band_scale", &PaceStyle::rubber_band_scale, 0.01f, 1000},
    {"pack_length_min", &PaceStyle::pack_length_min, -1},
    {"pack_length_max", &PaceStyle::pack_length_max, -1},
};
constexpr std::initializer_list<const char*> PACE_OPTIONS = {"like", "throttle", "ahead_throttle", "ahead_throttle_range", "ahead_throttle_gap", "ahead_speed",
                                                             "ahead_speed_range", "ahead_speed_gap", "rubber_band_scale", "pack_length_min", "pack_length_max"};
constexpr StyleNumber<FightStyle> FIGHT_NUMBERS[] = {
    {"main_chance", &FightStyle::main_chance},
    {"main_range", &FightStyle::main_range},
    {"main_side", &FightStyle::main_side, -100, 100},
    {"near_chance", &FightStyle::near_chance},
    {"near_range", &FightStyle::near_range},
    {"near_side", &FightStyle::near_side, -100, 100},
    {"close_range", &FightStyle::close_range},
    {"close_in", &FightStyle::close_in, -100, 100},
    {"target_time", &FightStyle::target_time},
    {"decide_delay_min", &FightStyle::decide_delay_min},
    {"decide_delay_max", &FightStyle::decide_delay_max},
    {"attack_delay_min", &FightStyle::attack_delay_min},
    {"attack_delay_max", &FightStyle::attack_delay_max},
    {"react_delay", &FightStyle::react_delay},
    {"behind_chance", &FightStyle::behind_chance},
    {"usual_chance", &FightStyle::usual_chance},
    {"own_gang_chance", &FightStyle::own_gang_chance},
    {"rival_gang_chance", &FightStyle::rival_gang_chance},
    {"second_gang_chance", &FightStyle::second_gang_chance},
    {"second_rival_chance", &FightStyle::second_rival_chance},
    {"solo_chance", &FightStyle::solo_chance},
    {"solo_rival_chance", &FightStyle::solo_rival_chance},
    {"police_chance", &FightStyle::police_chance},
    {"no_gang_chance", &FightStyle::no_gang_chance},
    {"player_chance", &FightStyle::player_chance},
    {"computer_chance", &FightStyle::computer_chance},
    {"bumped_grudge", &FightStyle::bumped_grudge, -1000, 1000},
    {"attacked_grudge", &FightStyle::attacked_grudge, -1000, 1000},
    {"hit_grudge", &FightStyle::hit_grudge, -1000, 1000},
    {"knocked_out_grudge", &FightStyle::knocked_out_grudge, -1000, 1000},
    {"ever_bumped_grudge", &FightStyle::ever_bumped_grudge, -1000, 1000},
    {"ever_attacked_grudge", &FightStyle::ever_attacked_grudge, -1000, 1000},
    {"ever_hit_grudge", &FightStyle::ever_hit_grudge, -1000, 1000},
    {"knockouts_grudge", &FightStyle::knockouts_grudge, -1000, 1000},
    {"gang_attacked_grudge", &FightStyle::gang_attacked_grudge, -1000, 1000},
    {"gang_hit_grudge", &FightStyle::gang_hit_grudge, -1000, 1000},
    {"gang_knocked_out_grudge", &FightStyle::gang_knocked_out_grudge, -1000, 1000},
    {"gang_ever_attacked_grudge", &FightStyle::gang_ever_attacked_grudge, -1000, 1000},
    {"gang_ever_hit_grudge", &FightStyle::gang_ever_hit_grudge, -1000, 1000},
    {"gang_knockouts_grudge", &FightStyle::gang_knockouts_grudge, -1000, 1000},
    {"special_progress", &FightStyle::special_progress},
    {"special_chance", &FightStyle::special_chance},
    {"win_taunt_chance", &FightStyle::win_taunt_chance},
    {"taunt_delay", &FightStyle::taunt_delay},
    {"taunt_chance", &FightStyle::taunt_chance},
    {"taunt_gap", &FightStyle::taunt_gap},
};
constexpr std::initializer_list<const char*> FIGHT_OPTIONS = {"like", "main_chance", "main_range", "main_side", "near_chance", "near_range",
                                                              "near_side", "close_range", "close_in", "target_time", "decide_delay_min",
                                                              "decide_delay_max", "attack_delay_min", "attack_delay_max", "react_delay",
                                                              "behind_chance", "usual_chance", "own_gang_chance", "rival_gang_chance",
                                                              "second_gang_chance", "second_rival_chance", "solo_chance", "solo_rival_chance",
                                                              "police_chance", "no_gang_chance", "player_chance", "computer_chance",
                                                              "bumped_grudge", "attacked_grudge", "hit_grudge", "knocked_out_grudge",
                                                              "ever_bumped_grudge", "ever_attacked_grudge", "ever_hit_grudge",
                                                              "knockouts_grudge", "gang_attacked_grudge", "gang_hit_grudge",
                                                              "gang_knocked_out_grudge", "gang_ever_attacked_grudge", "gang_ever_hit_grudge",
                                                              "gang_knockouts_grudge", "special_progress", "special_chance", "win_taunt_chance",
                                                              "taunt_delay", "taunt_chance", "taunt_gap"};

template <typename Style>
void readNumbers(const Options& options, std::span<const StyleNumber<Style>> numbers, Style& style) {
    for (const StyleNumber<Style>& number : numbers) {
        if (!options.has(number.name)) {
            continue;
        }
        const CallName place = options.placeOf(number.name);
        const float value = toFloat(place, "a number", options.get(number.name));
        if (value < number.least || value > number.most) {
            fail("{} must be from {} to {}", place.text(), number.least, number.most);
        }
        style.*number.member = value;
    }
}

void readDriveStyle(const Options& options, const Content& content, DriveStyle& style) {
    readLike(options, content.riders.drive_styles, style);
    readNumbers<DriveStyle>(options, DRIVE_NUMBERS, style);
}
void readPaceStyle(const Options& options, const Content& content, PaceStyle& style) {
    readLike(options, content.riders.pace_styles, style);
    readNumbers<PaceStyle>(options, PACE_NUMBERS, style);
    if (style.pack_length_max < style.pack_length_min) {
        fail("{} is less than pack_length_min", options.placeOf("pack_length_max").text());
    }
}
void readFightStyle(const Options& options, const Content& content, FightStyle& style) {
    readLike(options, content.riders.fight_styles, style);
    readNumbers<FightStyle>(options, FIGHT_NUMBERS, style);
}

// An ID of something that is there.
template <typename Kind>
void readKnown(const Options& options, const char* name, const ContentList<Kind>& list, TextId& id) {
    if (options.has(name)) {
        const TextId given = toId(options.placeOf(name), "an ID", options.get(name));
        if (list.find(given) == nullptr) {
            fail("{}: there is no '{}'", options.placeOf(name).text(), given.text());
        }
        id = given;
    }
}

void readProfile(const Options& options, const Content& content, RiderProfile& profile) {
    readLike(options, content.riders.profiles, profile);
    if (options.has("name")) {
        profile.names.fill(readRiderName(options, "name"));
    }
    if (options.has("second_name")) {
        profile.names[1] = readRiderName(options, "second_name");
    }
    if (options.has("level")) {
        profile.level = toEnum<RaceLevel>(options.placeOf("level"), options.get("level"));
    }
    if (options.has("gang")) {
        profile.gang = toEnum<Gang>(options.placeOf("gang"), options.get("gang"));
    }
    readKnown(options, "bike", content.bikes, profile.bike);
    if (options.has("weapon")) {
        profile.weapon = toEnum<Weapon>(options.placeOf("weapon"), options.get("weapon"));
        if (profile.weapon == Weapon::NONE) {
            fail("{} is something to fight with, at least Weapon.HANDS", options.placeOf("weapon").text());
        }
    }
    readKnown(options, "drive_style", content.riders.drive_styles, profile.drive);
    readKnown(options, "fight_style", content.riders.fight_styles, profile.fight);
    readKnown(options, "pace_style", content.riders.pace_styles, profile.pace);
}
constexpr std::initializer_list<const char*> PROFILE_OPTIONS = {"like", "name", "second_name", "level", "gang", "bike", "weapon", "drive_style", "fight_style", "pace_style"};

}  // namespace

TextId readNewId(const ScriptState& state, const Args& args) {
    TextId id = toId(args.call(), "an ID", args[0]);
    if (id.mod() != state.mod->id) {
        fail("{}: the ID must begin with this mod's own, '{}:', got '{}'", args.call().text(), state.mod->id, id.text());
    }
    return id;
}

namespace {

template <typename Kind>
int addKind(ScriptState& state, const Args& args, ContentList<Kind>& list, std::initializer_list<const char*> known,
            void (*read)(const Options&, const Content&, Kind&)) {
    Content& content = contentToChange(state, args.call());
    args.expectCount(2);
    const TextId id = readNewId(state, args);
    const Options options(args, 1, known);
    if constexpr (requires { &Kind::name_key; }) {
        options.text("name_key");  // an error if there is none
    }
    if constexpr (std::is_same_v<Kind, RiderProfile>) {
        options.text("name");
    }
    Kind kind = list.size() > 0 ? list[0].value : Kind{};
    if constexpr (std::is_same_v<Kind, BikeKind>) {
        if (list.size() > 0 && kind.looks_like.empty()) {
            kind.looks_like = list[0].id;
        }
    }
    read(options, content, kind);
    state.sandbox.useSteps(STEPS_PER_ADDED);
    if (!list.add(id, std::move(kind))) {
        fail("{}: '{}' is there already", args.call().text(), id.text());
    }
    return 0;
}

template <typename Kind>
int changeKind(ScriptState& state, const Args& args, ContentList<Kind>& list, std::initializer_list<const char*> known,
               void (*read)(const Options&, const Content&, Kind&)) {
    Content& content = contentToChange(state, args.call());
    args.expectCount(2);
    const TextId id = toId(args.call(), "an ID", args[0]);
    Kind* const kind = list.find(id);
    if (kind == nullptr) {
        fail("{}: there is no '{}'; if it is another mod's, name that mod in \"needs\"", args.call().text(), id.text());
    }
    Kind changed = *kind;
    read(Options(args, 1, known), content, changed);
    *kind = std::move(changed);
    return 0;
}

const Content& contentToRead(const ScriptState& state, const CallName& call) {
    return state.is_ui ? raceFor(state, call).content : state.world->content;
}

template <typename Kind>
int listIds(ScriptState& state, const Args& args, const ContentList<Kind>& kinds) {
    args.expectCount(0);
    sol::table list = state.sandbox.lua().create_table();
    int number = 0;
    for (const auto& entry : kinds) {
        list.raw_set(++number, entry.id.text());
    }
    return giveBack(args, list);
}

template <typename Kind>
const Kind& findKind(const Args& args, const ContentList<Kind>& kinds) {
    const TextId id = args.id("an ID");
    const Kind* const kind = kinds.find(id);
    if (kind == nullptr) {
        fail("{}: there is no '{}'", args.call().text(), id.text());
    }
    return *kind;
}

int contentAddBike(ScriptState& state, const Args& args) {
    return addKind(state, args, contentToChange(state, args.call()).bikes, BIKE_OPTIONS, readBike);
}
int contentAddTrack(ScriptState& state, const Args& args) {
    return addKind(state, args, contentToChange(state, args.call()).tracks, TRACK_OPTIONS, readTrack);
}
int contentChangeBike(ScriptState& state, const Args& args) {
    return changeKind(state, args, contentToChange(state, args.call()).bikes, BIKE_OPTIONS, readBike);
}
int contentChangeTrack(ScriptState& state, const Args& args) {
    return changeKind(state, args, contentToChange(state, args.call()).tracks, TRACK_OPTIONS, readTrack);
}
int contentBikes(ScriptState& state, const Args& args) {
    return listIds(state, args, contentToRead(state, args.call()).bikes);
}
int contentTracks(ScriptState& state, const Args& args) {
    return listIds(state, args, contentToRead(state, args.call()).tracks);
}
int contentBike(ScriptState& state, const Args& args) {
    const BikeKind& bike = findKind(args, contentToRead(state, args.call()).bikes);
    return giveBack(args, state.sandbox.lua().create_table_with("name_key", bike.name_key, "mass", bike.tuning.body.mass, "max_torque",
                                                                bike.tuning.bike.max_torque, "max_rpm", bike.tuning.bike.max_rpm,
                                                                "max_braking_torque", bike.tuning.bike.max_braking_torque));
}
int contentTrack(ScriptState& state, const Args& args) {
    const TrackKind& track = findKind(args, contentToRead(state, args.call()).tracks);
    return giveBack(args, state.sandbox.lua().create_table_with("name_key", track.name_key, "length", track.path ? track.path->path_length : 0));
}

int contentAddRider(ScriptState& state, const Args& args) {
    return addKind(state, args, contentToChange(state, args.call()).riders.profiles, PROFILE_OPTIONS, readProfile);
}
int contentChangeRider(ScriptState& state, const Args& args) {
    return changeKind(state, args, contentToChange(state, args.call()).riders.profiles, PROFILE_OPTIONS, readProfile);
}
int contentRiders(ScriptState& state, const Args& args) {
    return listIds(state, args, contentToRead(state, args.call()).riders.profiles);
}
int contentRider(ScriptState& state, const Args& args) {
    const RiderProfile& profile = findKind(args, contentToRead(state, args.call()).riders.profiles);
    sol::table values = state.sandbox.lua().create_table_with("name", profile.names[0], "second_name", profile.names[1], "gang", enumToText(profile.gang), "bike",
                                                              profile.bike.text(), "weapon", enumToText(profile.weapon), "drive_style", profile.drive.text(), "fight_style", profile.fight.text(),
                                                              "pace_style", profile.pace.text());
    if (profile.level) {
        values.raw_set("level", enumToText(*profile.level));
    }
    return giveBack(args, values);
}

template <typename Style>
int giveStyle(ScriptState& state, const Args& args, const ContentList<Style>& list, std::span<const StyleNumber<Style>> numbers) {
    const Style& style = findKind(args, list);
    sol::table values = state.sandbox.lua().create_table();
    for (const StyleNumber<Style>& number : numbers) {
        values.raw_set(number.name, style.*number.member);
    }
    return giveBack(args, values);
}
int contentAddDriveStyle(ScriptState& state, const Args& args) {
    return addKind(state, args, contentToChange(state, args.call()).riders.drive_styles, DRIVE_OPTIONS, readDriveStyle);
}
int contentChangeDriveStyle(ScriptState& state, const Args& args) {
    return changeKind(state, args, contentToChange(state, args.call()).riders.drive_styles, DRIVE_OPTIONS, readDriveStyle);
}
int contentDriveStyles(ScriptState& state, const Args& args) {
    return listIds(state, args, contentToRead(state, args.call()).riders.drive_styles);
}
int contentDriveStyle(ScriptState& state, const Args& args) {
    return giveStyle<DriveStyle>(state, args, contentToRead(state, args.call()).riders.drive_styles, DRIVE_NUMBERS);
}
int contentAddPaceStyle(ScriptState& state, const Args& args) {
    return addKind(state, args, contentToChange(state, args.call()).riders.pace_styles, PACE_OPTIONS, readPaceStyle);
}
int contentChangePaceStyle(ScriptState& state, const Args& args) {
    return changeKind(state, args, contentToChange(state, args.call()).riders.pace_styles, PACE_OPTIONS, readPaceStyle);
}
int contentPaceStyles(ScriptState& state, const Args& args) {
    return listIds(state, args, contentToRead(state, args.call()).riders.pace_styles);
}
int contentPaceStyle(ScriptState& state, const Args& args) {
    return giveStyle<PaceStyle>(state, args, contentToRead(state, args.call()).riders.pace_styles, PACE_NUMBERS);
}
int contentAddFightStyle(ScriptState& state, const Args& args) {
    return addKind(state, args, contentToChange(state, args.call()).riders.fight_styles, FIGHT_OPTIONS, readFightStyle);
}
int contentChangeFightStyle(ScriptState& state, const Args& args) {
    return changeKind(state, args, contentToChange(state, args.call()).riders.fight_styles, FIGHT_OPTIONS, readFightStyle);
}
int contentFightStyles(ScriptState& state, const Args& args) {
    return listIds(state, args, contentToRead(state, args.call()).riders.fight_styles);
}
int contentFightStyle(ScriptState& state, const Args& args) {
    return giveStyle<FightStyle>(state, args, contentToRead(state, args.call()).riders.fight_styles, FIGHT_NUMBERS);
}

// --- Attachments ---

// { x = 0.1, z = 0.2 }: what isn't given stays.
void readVector(const Options& options, const char* name, float most, Vec3f& vector) {
    if (!options.has(name)) {
        return;
    }
    const Options parts(options.placeOf(name), options.get(name), {"x", "y", "z"});
    const auto read = [&](const char* axis, float& value) {
        if (parts.has(axis)) {
            value = toFloat(options.placeOf(name), "numbers for x, y and z", parts.get(axis));
            if (!(std::abs(value) <= most)) {
                fail("{}: {} must be from {} to {}", options.placeOf(name).text(), axis, -most, most);
            }
        }
    };
    read("x", vector.x);
    read("y", vector.y);
    read("z", vector.z);
}
constexpr float MAX_ATTACHMENT_DISTANCE = 10, MAX_ATTACHMENT_TURN = 360;  // metres, degrees
void readPlacing(const Options& options, Vec3f& position, Vec3f& turn) {
    readVector(options, "position", MAX_ATTACHMENT_DISTANCE, position);
    readVector(options, "turn", MAX_ATTACHMENT_TURN, turn);
}

std::string readPlaceName(const CallName& call, const sol::object& given) {
    const std::string name = toText(call, "the name of a place", given);
    if (!isSafeName(name)) {
        fail("{}: a place needs a name of 1 to {} small letters, digits and '_', got {}", call.text(), MAX_NAME_LENGTH, describe(given));
    }
    return name;
}

// The game's own places, and those that mods have added.
void expectPlace(const CallName& call, const Content& content, AttachTo on, const std::string& place) {
    const std::span<const std::string_view> usual = on == AttachTo::RIDER ? std::span<const std::string_view>(RIDER_PLACES) : BIKE_PLACES;
    if (std::ranges::find(usual, place) != usual.end() || std::ranges::find(content.attachments.places, place, &PlaceChange::place) != content.attachments.places.end()) {
        return;
    }
    std::string known;
    for (const std::string_view name : usual) {
        known += (known.empty() ? "" : ", ") + std::string(name);
    }
    fail("{}: there is no place '{}' on a {}: {}", call.text(), place, on == AttachTo::RIDER ? "rider" : "bike", known);
}

}  // namespace

std::optional<ModelBox> expectModel(ScriptState& state, const CallName& call, const TextId& model) {
    if (model.mod() == "base") {
        if (!isGameModel(model)) {
            fail("{}: the game has no model '{}'", call.text(), model.text());
        }
        const auto& boxes = state.world->content.model_boxes;
        const auto box = boxes ? boxes->find(model) : std::map<TextId, ModelBox>::const_iterator();
        return boxes && box != boxes->end() ? std::optional(box->second) : std::nullopt;
    }
    const ModAsset asset = findModAsset(state.loading, model);
    if (asset.mod == nullptr || !asset.path.ends_with(".glb")) {
        fail("{}: there is no file {}.glb in {}", call.text(), assetPath(model), model.mod());
    }
    state.sandbox.useSteps(STEPS_PER_ADDED + static_cast<std::int64_t>(asset.mod->files.at(asset.path).size()) / BYTES_PER_READ_STEP);
    std::string problem;
    const std::optional<GlbModel> read = checkGlb(asset.mod->files.at(asset.path), problem);
    if (!read) {
        fail("{}: {}/{}: {}", call.text(), asset.mod->info.id, asset.path, problem);
    }
    if (state.changeable != nullptr && !read->model.lights.empty()) {
        state.changeable->content.file_lights[model] = read->model.lights;
    }
    return ModelBox{read->model.lowest, read->model.highest};
}

namespace {

int contentAddAttachment(ScriptState& state, const Args& args) {
    Content& content = contentToChange(state, args.call());
    args.expectCount(2);
    const TextId id = readNewId(state, args);
    const Options options(args, 1, {"model", "on", "place", "position", "turn", "scale", "for_everybody", "skin", "animation"});
    AttachmentKind kind;
    kind.model = toId(options.placeOf("model"), "a model's ID", options.get("model"));
    kind.on = toEnum<AttachTo>(options.placeOf("on"), options.get("on"));
    kind.place = readPlaceName(options.placeOf("place"), options.get("place"));
    expectPlace(options.placeOf("place"), content, kind.on, kind.place);
    readPlacing(options, kind.position, kind.turn);
    if (options.has("scale")) {
        constexpr float LEAST = 0.01f, MOST = 100;
        kind.scale = toFloat(options.placeOf("scale"), "a number", options.get("scale"));
        if (!(kind.scale >= LEAST && kind.scale <= MOST)) {
            fail("{} must be from {} to {}", options.placeOf("scale").text(), LEAST, MOST);
        }
    }
    if (options.has("for_everybody")) {
        kind.for_everybody = toBool(options.placeOf("for_everybody"), "true or false", options.get("for_everybody"));
        const auto usual = std::ranges::count_if(content.attachments.kinds, [](const auto& entry) { return entry.value.for_everybody; });
        if (kind.for_everybody && static_cast<std::size_t>(usual) >= MAX_ATTACHMENTS) {
            fail("{}: there are {} such things already, and nobody can have more", options.placeOf("for_everybody").text(), MAX_ATTACHMENTS);
        }
    }
    if (options.has("skin")) {
        kind.skin = skinFromLua(options.placeOf("skin"), options.get("skin"));
    }
    if (options.has("animation")) {
        kind.animation = toId(options.placeOf("animation"), "an animation's ID", options.get("animation"));
        if (!figureOfModel(kind.model)) {
            fail("{}: only for the game's riders and people, such as base:model_rider_sport_man. What moves in a file of yours moves by itself", options.placeOf("animation").text());
        }
        expectFigureAnimation(options.placeOf("animation"), content, kind.animation);
    }
    // Looking at a file with large pictures takes a while, so only once.
    if (std::ranges::none_of(content.attachments.kinds, [&](const auto& entry) { return entry.value.model == kind.model; })) {
        expectModel(state, options.placeOf("model"), kind.model);
    }
    state.sandbox.useSteps(STEPS_PER_ADDED);
    if (!content.attachments.kinds.add(id, std::move(kind))) {
        fail("{}: '{}' is there already", args.call().text(), id.text());
    }
    return 0;
}

// A rider's model needs his bones, and so an own file: one of the game's would only be what `replaces` is for.
int contentAddRiderModel(ScriptState& state, const Args& args) {
    constexpr std::size_t MOST_RIDER_MODELS = 64;
    Content& content = contentToChange(state, args.call());
    args.expectCount(2);
    const TextId id = readNewId(state, args);
    const Options options(args, 1, {"sport", "cruiser"});
    const auto read = [&](const char* name) {
        const TextId model = toId(options.placeOf(name), "a model's ID", options.get(name));
        if (model.mod() == "base" && !isRiderModel(model)) {
            fail("{}: '{}' is no model of a rider, such as base:model_rider_sport_man", options.placeOf(name).text(), model.text());
        }
        const auto is_known = [&](const auto& entry) { return entry.value.sport == model || entry.value.cruiser == model; };
        if (std::ranges::none_of(content.rider_models, is_known)) {
            expectModel(state, options.placeOf(name), model);
        }
        return model;
    };
    RiderModel model;
    model.sport = read("sport");
    model.cruiser = options.has("cruiser") ? read("cruiser") : model.sport;
    if (content.rider_models.size() >= MOST_RIDER_MODELS) {
        fail("{}: there are {} models already", args.call().text(), MOST_RIDER_MODELS);
    }
    state.sandbox.useSteps(STEPS_PER_ADDED);
    if (!content.rider_models.add(id, std::move(model))) {
        fail("{}: '{}' is there already", args.call().text(), id.text());
    }
    return 0;
}
int contentRiderModels(ScriptState& state, const Args& args) { return listIds(state, args, contentToRead(state, args.call()).rider_models); }

int contentAddVoice(ScriptState& state, const Args& args) {
    constexpr std::size_t MOST_VOICES = 256;
    Content& content = contentToChange(state, args.call());
    args.expectCount(2);
    const TextId id = readNewId(state, args);
    const Options options(args, 1, {"light", "hard", "knocked_out"});
    const auto read = [&](const char* name) {
        if (!options.has(name)) {
            return TextId();
        }
        const TextId group = toId(options.placeOf(name), "a group of sounds", options.get(name));
        const bool is_file = std::ranges::any_of(std::array{"sound_", "song_", "effect_"}, [&](const char* kind) { return group.text().starts_with(std::string(group.mod()) + ":" + kind); });
        if (numberIn(SOUND_GROUPS, group) < 0 && (is_file || !state.playable.contains(group))) {
            fail("{}: there is no group of sounds '{}'. Your own ones are in the mod.json, as \"sound_groups\"", options.placeOf(name).text(), group.text());
        }
        return group;
    };
    RiderVoice voice;
    voice.light = read("light");
    voice.hard = read("hard");
    voice.knocked_out = read("knocked_out");
    if (content.rider_voices.size() >= MOST_VOICES) {
        fail("{}: there are {} voices already", args.call().text(), MOST_VOICES);
    }
    state.sandbox.useSteps(STEPS_PER_ADDED);
    if (!content.rider_voices.add(id, std::move(voice))) {
        fail("{}: '{}' is there already", args.call().text(), id.text());
    }
    return 0;
}
int contentVoices(ScriptState& state, const Args& args) { return listIds(state, args, contentToRead(state, args.call()).rider_voices); }

// How long it takes, and what comes then. Stops the script if there is no such file or something is wrong with it.
MovementLength expectAnimation(ScriptState& state, const CallName& call, const TextId& animation) {
    const ModAsset asset = findModAsset(state.loading, animation);
    if (asset.mod == nullptr || !isMovementFile(asset.path)) {
        fail("{}: there is no file {}.glb or .json in {}", call.text(), assetPath(animation), animation.mod());
    }
    state.sandbox.useSteps(STEPS_PER_ADDED + static_cast<std::int64_t>(asset.mod->files.at(asset.path).size()) / BYTES_PER_READ_STEP);
    std::string problem;
    const std::optional<MovementLength> read = checkMovement(asset.path, asset.mod->files.at(asset.path), problem);
    if (!read) {
        fail("{}: {}/{}: {}", call.text(), asset.mod->info.id, asset.path, problem);
    }
    return *read;
}

int contentAddAnimation(ScriptState& state, const Args& args) {
    Content& content = contentToChange(state, args.call());
    args.expectCount(2);
    const TextId id = readNewId(state, args);
    const Options options(args, 1, {"animation", "cruiser"});
    GestureKind kind;
    kind.animation = toId(options.placeOf("animation"), "an animation's ID", options.get("animation"));
    const MovementLength length = expectAnimation(state, options.placeOf("animation"), kind.animation);
    kind.seconds = length.seconds;
    kind.end = length.end;
    if (options.has("cruiser")) {
        kind.on_cruiser = toId(options.placeOf("cruiser"), "an animation's ID", options.get("cruiser"));
        // Both take as long as the longer one, so that the race goes the same way on every bike.
        kind.seconds = std::max(kind.seconds, expectAnimation(state, options.placeOf("cruiser"), kind.on_cruiser).seconds);
    }
    state.sandbox.useSteps(STEPS_PER_ADDED);
    if (!content.gestures.kinds.add(id, std::move(kind))) {
        fail("{}: '{}' is there already", args.call().text(), id.text());
    }
    return 0;
}

int contentAnimations(ScriptState& state, const Args& args) { return listIds(state, args, contentToRead(state, args.call()).gestures.kinds); }

int contentAddToGroup(ScriptState& state, const Args& args) {
    Content& content = contentToChange(state, args.call());
    if (args.count() != 2) {
        args.expectCount(3);
    }
    const TextId group = toId(args.call(), "a group's ID", args[0]);
    if (group.mod() == "base" && group.text() != RIDER_TAUNTS && group.text() != RIDER_FINISHES) {
        fail("{}: the game has no group '{}'", args.call().text(), group.text());
    }
    GestureMember member;
    member.gesture = toId(args.call(), "an animation's ID", args[1]);
    if (content.gestures.kinds.find(member.gesture) == nullptr) {
        fail("{}: there is no animation '{}'", args.call().text(), member.gesture.text());
    }
    if (args.count() == 3) {
        const Options options(args, 2, {"weight", "seat", "min_speed", "max_speed"});
        constexpr float MOST = 1000;
        options.readPositive("weight", member.weight);
        if (member.weight > MOST) {
            fail("{} can't be more than {}", options.placeOf("weight").text(), MOST);
        }
        if (options.has("seat")) {
            const SeatKind seat = toEnum<SeatKind>(options.placeOf("seat"), options.get("seat"));
            member.on_sport = seat == SeatKind::SPORT;
            member.on_cruiser = seat == SeatKind::CRUISER;
        }
        for (const auto& [name, speed] : {std::pair{"min_speed", &member.min_speed}, std::pair{"max_speed", &member.max_speed}}) {
            *speed = options.has(name) ? toFloat(options.placeOf(name), "a number", options.get(name)) : *speed;
        }
        if (member.min_speed > member.max_speed) {
            fail("{} can't be more than max_speed", options.placeOf("min_speed").text());
        }
    }
    constexpr std::size_t MOST_MEMBERS = 1000;
    std::vector<GestureMember>& members = content.gestures.groups[group];
    if (members.size() >= MOST_MEMBERS) {
        fail("{}: '{}' has {} animations already", args.call().text(), group.text(), MOST_MEMBERS);
    }
    state.sandbox.useSteps(STEPS_PER_ADDED);
    members.push_back(std::move(member));
    return 0;
}

int contentAttachments(ScriptState& state, const Args& args) {
    return listIds(state, args, contentToRead(state, args.call()).attachments.kinds);
}
int contentAttachment(ScriptState& state, const Args& args) {
    const AttachmentKind& kind = findKind(args, contentToRead(state, args.call()).attachments.kinds);
    return giveBack(args, state.sandbox.lua().create_table_with("model", kind.model.text(), "on", enumToText(kind.on), "place", kind.place, "scale", kind.scale,
                                                                "for_everybody", kind.for_everybody));
}

// Adds a place to one model of a bike or rider, or puts one elsewhere.
int contentSetPlace(ScriptState& state, const Args& args) {
    Content& content = contentToChange(state, args.call());
    args.expectCount(3);
    PlaceChange change;
    change.model = toId(args.call(), "a model's ID", args[0]);
    const bool is_rider = isRiderModel(change.model);
    if (!is_rider && !isBikeModel(change.model)) {
        fail("{}: '{}' is no model of a bike or rider, such as base:model_bike_dumoto_500 or base:model_rider_sport_man", args.call().text(), change.model.text());
    }
    change.place = readPlaceName(args.call(), args[1]);
    const Options options(args, 2, {"from", "position", "turn"});
    change.from = options.has("from") ? readPlaceName(options.placeOf("from"), options.get("from")) : change.place;
    expectPlace(options.placeOf("from"), content, is_rider ? AttachTo::RIDER : AttachTo::BIKE, change.from);
    readPlacing(options, change.position, change.turn);
    state.sandbox.useSteps(STEPS_PER_ADDED);
    content.attachments.places.push_back(std::move(change));
    return 0;
}

// --- Lights, on bikes and any other model ---

// The first one takes the place of all that the thing has by itself. Whether there is such a model is only known where it is drawn.
int contentAddLight(ScriptState& state, const Args& args) {
    Content& content = contentToChange(state, args.call());
    args.expectCount(3);
    const TextId thing = toId(args.call(), "the ID of a bike or a model", args[0]);
    ObjectLight light;
    light.kind = toEnum<LightKind>(args.call(), args[1]);
    const Options options(args, 2, {"position", "glow", "turn", "color", "halo", "direction", "reach", "angle", "seconds", "intensity"});
    constexpr float FARTHEST = 50;  // metres
    readVector(options, "position", FARTHEST, light.position);
    if (options.has("direction")) {
        light.way = {0, 0, 0};
        readVector(options, "direction", 1000, light.way);
        const float length = std::sqrt(RR_vec3Dot(light.way, light.way));
        if (!(length > 1e-6f)) {
            fail("{}: can't be 0 in all three", options.placeOf("direction").text());
        }
        light.way = RR_vec3Scale(light.way, 1 / length);
    }
    const auto readNumber = [&](const char* name, float least, float most, float& number) {
        if (options.has(name)) {
            number = toFloat(options.placeOf(name), "a number", options.get(name));
            if (!(number >= least && number <= most)) {
                fail("{}: should be from {} to {}", options.placeOf(name).text(), least, most);
            }
        }
    };
    readNumber("reach", 1, MOST_SPOT_REACH, light.reach);
    readNumber("angle", 1, MOST_SPOT_ANGLE, light.angle);
    readNumber("seconds", LEAST_BLINK, MOST_BLINK, light.blink_seconds);
    readNumber("intensity", 0, MOST_INTENSITY, light.intensity);
    if (options.has("glow")) {
        light.glow = toFloat(options.placeOf("glow"), "a number from 0 to 20", options.get("glow"));
        if (!(light.glow >= 0 && light.glow <= LARGEST_GLOW)) {
            fail("{}: should be from 0 to {}", options.placeOf("glow").text(), LARGEST_GLOW);
        }
    }
    light.halo = usualHalo(light.kind, light.glow, content.bikes.find(thing) != nullptr);
    if (options.has("halo")) {
        light.halo = toFloat(options.placeOf("halo"), "a number from 0 to 6", options.get("halo"));
        if (!(light.halo >= 0 && light.halo <= LARGEST_HALO)) {
            fail("{}: should be from 0 to {}", options.placeOf("halo").text(), LARGEST_HALO);
        }
    }
    if (options.has("turn")) {
        constexpr float MOST = 360;
        light.turn = toFloat(options.placeOf("turn"), "a number of degrees", options.get("turn"));
        if (!(std::abs(light.turn) <= MOST)) {
            fail("{}: should be from {} to {}", options.placeOf("turn").text(), -MOST, MOST);
        }
    }
    if (options.has("color")) {
        const Options parts(options.placeOf("color"), options.get("color"), {"red", "green", "blue"});
        const auto read = [&](const char* name, std::uint8_t& value) {
            const float part = parts.has(name) ? toFloat(options.placeOf("color"), "numbers for red, green and blue", parts.get(name)) : 0;
            if (!(part >= 0 && part <= 1)) {
                fail("{}: {} must be from 0 to 1", options.placeOf("color").text(), name);
            }
            value = static_cast<std::uint8_t>(std::lround(part * 255));
        };
        read("red", light.color.red);
        read("green", light.color.green);
        read("blue", light.color.blue);
    }
    std::vector<ObjectLight>& lights = content.object_lights[thing];
    if (lights.size() >= MOST_OBJECT_LIGHTS) {
        fail("{}: '{}' has {} lights already", args.call().text(), thing.text(), MOST_OBJECT_LIGHTS);
    }
    state.sandbox.useSteps(STEPS_PER_ADDED);
    lights.push_back(light);
    return 0;
}
int contentIgnoreLighting(ScriptState& state, const Args& args) {
    Content& content = contentToChange(state, args.call());
    args.expectCount(1);
    content.ignore_light.insert(args.id("the ID of a bike or a model"));
    state.sandbox.useSteps(STEPS_PER_ADDED);
    return 0;
}
int contentRemoveLights(ScriptState& state, const Args& args) {
    contentToChange(state, args.call()).object_lights[args.id("the ID of a bike or a model")].clear();
    return 0;
}

// --- events ---

}  // namespace

int addHandler(ScriptState& state, const Args& args, RaceEvent event) {
    const bool is_only_for_ui = event == RaceEvent::RIDE || event == RaceEvent::RACE_END;
    if (state.is_ui && !is_only_for_ui && event != RaceEvent::RACE_START) {
        fail("{} doesn't work in ui.lua, which only shows the race: it belongs into main.lua", args.call().text());
    }
    if (!state.is_ui && is_only_for_ui) {
        fail("{} only works in ui.lua: what it tells is for messages, sounds and the like", args.call().text());
    }
    // In a race it would add one more every time. The console is typed by hand, so there it is fine.
    if (state.moment != Moment::LOADING && !state.mod->is_console) {
        fail("{} only works while the mod loads, not inside another event", args.call().text());
    }
    const bool has_options = (event == RaceEvent::ZONE_ENTER || event == RaceEvent::ZONE_LEAVE) && args.count() == 2;
    const sol::object function = has_options ? args[0] : args.only();
    expectFunction(args.call(), function);
    const bool wants_all = has_options && Options(args, 1, {"all"}).isOn("all");
    state.handlers[static_cast<std::size_t>(event)].push_back({state.mod, function, wants_all});
    return 0;
}

namespace {

int eventsOnRaceStart(ScriptState& state, const Args& args) {
    return addHandler(state, args, RaceEvent::RACE_START);
}
int eventsOnRaceEnd(ScriptState& state, const Args& args) {
    return addHandler(state, args, RaceEvent::RACE_END);
}
int eventsOnStep(ScriptState& state, const Args& args) {
    return addHandler(state, args, RaceEvent::STEP);
}
int eventsOnHit(ScriptState& state, const Args& args) {
    return addHandler(state, args, RaceEvent::HIT);
}
int eventsOnBlow(ScriptState& state, const Args& args) {
    return addHandler(state, args, RaceEvent::BLOW);
}
int eventsOnPickup(ScriptState& state, const Args& args) {
    return addHandler(state, args, RaceEvent::PICKUP);
}
int eventsOnPersonHit(ScriptState& state, const Args& args) {
    return addHandler(state, args, RaceEvent::PERSON_HIT);
}
int eventsOnFinish(ScriptState& state, const Args& args) {
    return addHandler(state, args, RaceEvent::FINISH);
}
int eventsOnZoneEnter(ScriptState& state, const Args& args) {
    return addHandler(state, args, RaceEvent::ZONE_ENTER);
}
int eventsOnZoneLeave(ScriptState& state, const Args& args) {
    return addHandler(state, args, RaceEvent::ZONE_LEAVE);
}
int eventsOnRide(ScriptState& state, const Args& args) {
    return addHandler(state, args, RaceEvent::RIDE);
}

// --- random: the race's own numbers, so asking for one changes the race ---

int randomInt(ScriptState& state, const Args& args) {
    World& world = raceToChange(state, args.call());
    const float count = args.number("a count");
    if (count < 1 || count > MAX_RANDOM_COUNT || count != std::floor(count)) {
        fail("{} needs a whole number from 1 to {}", args.call().text(), MAX_RANDOM_COUNT);
    }
    return giveBack(args, RR_randI(world.random, static_cast<int>(count)) + 1);  // Lua's lists begin at 1
}

int randomFloat(ScriptState& state, const Args& args) {
    World& world = raceToChange(state, args.call());
    return giveBack(args, RR_randF(world.random, args.number("the largest number")));
}

// --- Functions without a table ---

int logLine(ScriptState& state, const Args& args) {
    std::string text = state.mod->id + ":";
    for (int i = 0; i < args.count() && text.size() < MAX_SCRIPT_LOG; i++) {
        text += " " + luaToText(args.lua(), i + 1);
    }
    if (text.size() > MAX_SCRIPT_LOG) {
        text.resize(MAX_SCRIPT_LOG);
        text += "...";
    }
    lua_Debug place = {};
    if (lua_getstack(args.lua(), 1, &place) != 0) {
        lua_getinfo(args.lua(), "Sl", &place);
    }
    if (logWants(LOG_LEVEL_INFO)) {
        writeLog(LOG_LEVEL_INFO, "lua", place.short_src, std::max(place.currentline, 0), text);
    }
    return 0;
}

// The words are the main thread's, and the host's scripts run beside it. Nor would it help there:
// each player has a language of their own, so scripts share the key and not the words.
int langTextForLua(ScriptState& state, const Args& args) {
    if (!isLanguageThread() || (!state.is_ui && state.moment == Moment::RACE)) {
        fail("langText doesn't work in the race's scripts, as every player has their own language: use the key itself");
    }
    if (args.count() != 1 && args.count() != 2) {
        fail("langText takes a key and maybe {{ name = value }}, got {} values", args.count());
    }
    const std::string key = toText(args.call(), "a key", args[0]);
    std::array<std::pair<std::string, std::string>, MAX_LANG_ARGS> given;
    if (args.count() == 2) {
        const sol::object values = args[1];
        if (values.get_type() != sol::type::table) {
            fail("langText needs its values as {{ name = value }}, got {}", describe(values));
        }
        std::size_t count = 0;
        for (const auto& [name, value] : values.as<sol::table>()) {
            if (count == MAX_LANG_ARGS) {
                fail("langText takes at most {} values", MAX_LANG_ARGS);
            }
            value.push(args.lua());
            given[count++] = {toText(args.call(), "names for its values", name), luaToText(args.lua(), -1)};
            lua_pop(args.lua(), 1);
        }
    }
    // Always all of them, as the list's length is fixed when compiling. Names left empty fit nothing.
    static_assert(MAX_LANG_ARGS == 8);
    const auto arg = [&given](std::size_t i) { return LangArg{given[i].first, given[i].second}; };
    return giveBack(args, langText(key, {arg(0), arg(1), arg(2), arg(3), arg(4), arg(5), arg(6), arg(7)}));
}

// Runs another file of the same mod once, and gives back what it returned. The name is only looked
// up among the mod's files in memory, so it can't lead to any other file.
int requireFile(ScriptState& state, const Args& args) {
    lua_State* const lua = args.lua();
    ScriptMod& mod = *state.mod;
    const std::string name = toText(args.call(), "the name of a file of this mod", args.only());
    const auto file = mod.files.find(name + ".lua");
    if (file == mod.files.end()) {
        fail("require: {} has no file '{}.lua'", mod.id, name.substr(0, 100));
    }
    const auto [module, is_new] = mod.modules.try_emplace(name);
    if (!is_new) {
        if (!module->second.valid()) {
            fail("require: '{}' needs itself, maybe through another file", name);
        }
        return giveBack(args, module->second);
    }
    // If it fails, forgets that it was loading: trying again then gives the same error, and not the
    // one above. An error of Lua's also cleans up here, being a C++ exception.
    struct Loading {
        ScriptMod& mod;
        const std::string& name;
        bool is_done = false;
        ~Loading() {
            if (!is_done) {
                mod.modules.erase(name);
            }
        }
    } loading{mod, name};
    if (const auto error = state.sandbox.compile(*mod.memory, file->second, mod.id + "/" + file->first, mod.globals)) {
        throw ScriptProblem(error->text);
    }
    lua_call(lua, 0, 1);
    loading.is_done = true;
    if (lua_isnil(lua, -1)) {
        lua_pop(lua, 1);
        lua_pushboolean(lua, 1);
    }
    module->second = sol::object(lua, -1);
    return 1;
}

// --- Riders ---

int riderAddDamage(World&, Rider& rider, const Args& args) {
    addDamage(rider, args.number("a number"));
    return 0;
}
int riderSetHealth(World&, Rider& rider, const Args& args) {
    setHealth(rider, args.number("a number from 0 to 100"));
    return 0;
}
int riderAddScore(World&, Rider& rider, const Args& args) {
    const double score = static_cast<double>(rider.score) + std::trunc(args.number("a number"));
    rider.score = static_cast<std::uint32_t>(std::clamp(score, 0.0, static_cast<double>(UINT32_MAX)));
    return 0;
}

// Who rides for them. A rider of the computer that is given to a player only rolls on, unless a player at some PC has them.
int riderSetControl(World&, Rider& rider, const Args& args) {
    rider.control = toEnum<RiderControl>(args.call(), args.only());
    return 0;
}
// Their styles and gang. Name, bike and clothes stay.
int riderSetProfile(World& world, Rider& rider, const Args& args) {
    const RiderProfile& profile = toProfile(world, args.call(), args.only());
    rider.gang = profile.gang;
    setCharacter(rider, characterOf(toId(args.call(), "a rider's ID", args.only()), profile));
    return 0;
}
int riderSetStyles(World& world, Rider& rider, const Args& args) {
    args.expectCount(1);
    const Options options(args, 0, {"drive", "fight", "pace"});
    RiderCharacter character = rider.character;
    readKnown(options, "drive", world.content.riders.drive_styles, character.drive);
    readKnown(options, "fight", world.content.riders.fight_styles, character.fight);
    readKnown(options, "pace", world.content.riders.pace_styles, character.pace);
    setCharacter(rider, character);
    return 0;
}

int riderSetBodyHealth(World&, Rider& rider, const Args& args) {
    rider.body.health = std::clamp(args.number("a number"), 0.0f, rider.body.max_health);
    return 0;
}

// One that can be carried.
Weapon toCarried(const Args& args) {
    const auto weapon = toEnum<Weapon>(args.call(), args.only());
    if (!isCarried(weapon)) {
        fail("{} needs something to carry, not {}", args.call().text(), enumToText(weapon));
    }
    return weapon;
}
// Whether he could take it.
int riderGiveWeapon(World&, Rider& rider, const Args& args) { return giveBack(args, RR_riderAddWeapon(rider, toCarried(args))); }
// Whether he had it.
int riderTakeWeapon(World&, Rider& rider, const Args& args) {
    const Weapon weapon = toCarried(args);
    const bool had_it = rider.machine.weapon_count[weapon] > 0;
    removeWeapon(rider, weapon);
    return giveBack(args, had_it);
}
int riderSelectWeapon(World&, Rider& rider, const Args& args) {
    const auto weapon = toEnum<Weapon>(args.call(), args.only());
    const bool has_it = weapon == Weapon::HANDS || (isCarried(weapon) && rider.machine.weapon_count[weapon] > 0);
    if (has_it) {
        rider.body.attack.selected = weapon;
    }
    return giveBack(args, has_it);
}
int riderGivePowerUp(World&, Rider& rider, const Args& args) {
    args.expectCount(2);
    const auto kind = toEnum<PowerUp>(args.call(), args[0]);
    const float seconds = std::max(toFloat(args.call(), "a kind and a number of seconds", args[1]), 0.0f);
    rider.body.attack.power_up = seconds > 0 ? kind : PowerUp::NONE;
    rider.body.attack.power_up_time = rider.body.attack.power_up == PowerUp::NONE ? 0 : seconds;
    return 0;
}

TextId toAttachment(const World& world, const Args& args) {
    TextId id = toId(args.call(), "an attachment's ID", args.only());
    if (world.content.attachments.kinds.find(id) == nullptr) {
        fail("{}: there is no attachment '{}'", args.call().text(), id.text());
    }
    return id;
}
// Whether he has it now.
int riderAttach(World& world, Rider& rider, const Args& args) {
    return giveBack(args, attach(rider, toAttachment(world, args)));
}
// Whether he had it.
int riderDetach(World& world, Rider& rider, const Args& args) {
    return giveBack(args, detach(rider, toAttachment(world, args)));
}

// `nil`: his own again.
int riderSetModel(World& world, Rider& rider, const Args& args) {
    if (args.only().is<sol::nil_t>()) {
        rider.model = {};
        return 0;
    }
    const TextId id = toId(args.call(), "the ID of a rider's model, or nil", args.only());
    if (world.content.rider_models.find(id) == nullptr) {
        fail("{}: no mod has added a rider's model '{}'", args.call().text(), id.text());
    }
    rider.model = id;
    return 0;
}
// The same.
int riderSetVoice(World& world, Rider& rider, const Args& args) {
    if (args.only().is<sol::nil_t>()) {
        rider.voice = {};
        return 0;
    }
    const TextId id = toId(args.call(), "the ID of a voice, or nil", args.only());
    if (world.content.rider_voices.find(id) == nullptr) {
        fail("{}: no mod has added a voice '{}'", args.call().text(), id.text());
    }
    rider.voice = id;
    return 0;
}

bool canGesture(const Rider& rider) { return !rider.machine.tumbling; }
// Whether he makes it now.
int riderPlayAnimation(World& world, Rider& rider, const Args& args) {
    const TextId id = args.id("an animation's ID");
    if (world.content.gestures.kinds.find(id) == nullptr) {
        fail("{}: there is no animation '{}'", args.call().text(), id.text());
    }
    if (canGesture(rider)) {
        startGesture(world, rider, id);
    }
    return giveBack(args, canGesture(rider));
}
// Whether there was one for him.
int riderPlayFrom(World& world, Rider& rider, const Args& args) {
    const TextId group = args.id("a group's ID");
    if (!world.content.gestures.groups.contains(group)) {
        fail("{}: no mod has added anything to a group '{}'", args.call().text(), group.text());
    }
    return giveBack(args, canGesture(rider) && startFromGroup(world, rider, world.random, group.text(), 0, GestureUse::PLAIN));
}
int riderStopAnimation(World&, Rider& rider, const Args& args) {
    args.expectCount(0);
    rider.gesture = {};
    return 0;
}

// Without a kind it is his own switch, as a player has it on a button. No switch for all has a say in that one. Nil: as from the
// start, on when it is dark.
int riderSetLights(World&, Rider& rider, const Args& args) {
    const LightOrder order = readLights(args);
    if (order.kinds == ALL_LAMPS) {
        rider.has_lights = order.is_on.value_or(true);
        rider.lights.set(ALL_LAMPS, std::nullopt);
    } else {
        rider.lights.set(order.kinds, order.is_on);
    }
    return 0;
}
int riderHasLights(ScriptState& state, const Rider& rider, const Args& args) {
    return giveLights(args, rider.lights.lit(switchedOn(rider.has_lights, state.world->signals.on)));
}

int riderLights(ScriptState& state, const Rider& rider, const Args& args) {
    args.expectCount(0);
    return giveBack(args, lightsForLua(state, lightsOf(*state.world, rider)));
}

int riderPieces(ScriptState& state, const Rider& rider, const Args& args) { return givePieces(state, args, piecesOf(*state.world, rider), bikeModelOf(*state.world, rider), rider.machine.body.quat); }
int riderSetHiddenPieces(World& world, Rider& rider, const Args& args) {
    hidePieces(args, piecesOf(world, rider).size(), rider.hidden_pieces);
    return 0;
}

// Reading. How many values they were given is looked at before.
int riderAnimation(const World&, const Rider& rider, const Args& args) {
    return rider.gesture.kind.empty() ? giveBack(args, sol::lua_nil) : giveBack(args, rider.gesture.kind.text());
}
int riderModelNow(const World&, const Rider& rider, const Args& args) {
    return rider.model.empty() ? giveBack(args, sol::lua_nil) : giveBack(args, rider.model.text());
}
int riderVoiceNow(const World&, const Rider& rider, const Args& args) {
    return rider.voice.empty() ? giveBack(args, sol::lua_nil) : giveBack(args, rider.voice.text());
}
int riderName(const World&, const Rider& rider, const Args& args) { return giveBack(args, rider.name); }
int riderBike(const World&, const Rider& rider, const Args& args) { return giveBack(args, rider.bike.text()); }
int riderControl(const World&, const Rider& rider, const Args& args) { return giveBack(args, enumToText(rider.control)); }
int riderGang(const World&, const Rider& rider, const Args& args) { return giveBack(args, enumToText(rider.gang)); }
// Nothing for players, whom nobody has given one.
int riderProfile(const World&, const Rider& rider, const Args& args) {
    const std::string& id = rider.character.profile.text();
    return id.empty() ? giveBack(args, sol::lua_nil) : giveBack(args, id);
}
int riderStyles(const World& world, const Rider& rider, const Args& args) {
    const RiderProfile& profile = profileOf(world, rider);
    const auto either = [](const TextId& own, const TextId& usual) { return (own.text().empty() ? usual : own).text(); };
    sol::table styles = sol::state_view(args.lua()).create_table_with("drive", either(rider.character.drive, profile.drive), "fight",
                                                                     either(rider.character.fight, profile.fight), "pace", either(rider.character.pace, profile.pace));
    return giveBack(args, styles);
}
int riderHealth(const World&, const Rider& rider, const Args& args) { return giveNumber(args, healthOf(rider)); }
int riderMaxHealth(const World&, const Rider&, const Args& args) { return giveBack(args, 100); }
int riderBodyHealth(const World&, const Rider& rider, const Args& args) { return giveBack(args, std::max(rider.body.health, 0.0f)); }
int riderMaxBodyHealth(const World&, const Rider& rider, const Args& args) { return giveBack(args, rider.body.max_health); }
// Before the race's first step he has none yet.
int riderWeapon(const World&, const Rider& rider, const Args& args) {
    const Weapon selected = rider.body.attack.selected;
    return giveBack(args, enumToText(selected == Weapon::NONE ? Weapon::HANDS : selected));
}
int riderPowerUp(const World&, const Rider& rider, const Args& args) {
    const RiderAttack& attack = rider.body.attack;
    giveBack(args, enumToText(attack.power_up));
    giveBack(args, attack.power_up == PowerUp::NONE ? 0 : std::max(attack.power_up_time, 0.0f));
    return 2;
}
int riderIsAttacking(const World&, const Rider& rider, const Args& args) { return giveBack(args, rider.body.attack.attacking); }
int riderIsStunned(const World&, const Rider& rider, const Args& args) { return giveBack(args, rider.body.stun_time > 0); }
int riderIsBlinded(const World&, const Rider& rider, const Args& args) { return giveBack(args, rider.body.blind_time > 0); }
int riderIsIt(const World&, const Rider& rider, const Args& args) { return giveBack(args, rider.info.is_it); }
int riderPosition(const World&, const Rider& rider, const Args& args) {
    const Vec3f& place = rider.body.body.pos;
    giveBack(args, place.x);
    giveBack(args, place.y);
    giveBack(args, place.z);
    return 3;
}
int riderScore(const World&, const Rider& rider, const Args& args) { return giveBack(args, rider.score); }
int riderPeopleHit(const World&, const Rider& rider, const Args& args) { return giveBack(args, rider.people_hit); }
// The race counts places from its first step on; before that, as they stand on the grid.
int riderPlace(const World& world, const Rider& rider, const Args& args) {
    if (rider.is_beside_race || modeRules(world).roams) {
        return giveBack(args, sol::lua_nil);
    }
    return rider.place != 0           ? giveBack(args, rider.place)
           : world.race.is_set_up ? giveBack(args, rider.order + 1)
                                  : giveBack(args, sol::lua_nil);
}
int riderLap(const World& world, const Rider& rider, const Args& args) { return giveBack(args, std::min(rider.info.lap + 1, lapCount(world))); }
int riderLaps(const World& world, const Rider&, const Args& args) { return giveBack(args, lapCount(world)); }
// The race's clock, which stops for him when he has finished or is out. It runs on for police and riders beside the race.
int riderTime(const World& world, const Rider& rider, const Args& args) {
    const bool is_done = rider.info.finished || rider.info.wrecked || rider.info.busted;
    return giveBack(args, is_done ? static_cast<double>(rider.info.race_time) / 100 : static_cast<double>(world.race.time));
}
int riderIsRacing(const World&, const Rider& rider, const Args& args) { return giveBack(args, rider.info.racing); }
int riderIsFinished(const World&, const Rider& rider, const Args& args) { return giveBack(args, rider.info.finished); }
int riderIsWrecked(const World&, const Rider& rider, const Args& args) { return giveBack(args, rider.info.wrecked); }
int riderIsBusted(const World&, const Rider& rider, const Args& args) { return giveBack(args, rider.info.busted); }
int riderIsWoman(const World&, const Rider& rider, const Args& args) { return giveBack(args, rider.figure.is_woman); }
int riderIsPolice(const World&, const Rider& rider, const Args& args) { return giveBack(args, rider.info.is_cop); }
int riderIsOnBike(const World&, const Rider& rider, const Args& args) { return giveBack(args, rider.machine.rider_on && !isSeated(rider)); }

float shownSpeed(const Rider& rider) { return std::max(rider.machine.speedometer, 0.0f); }
int riderSpeed(const World&, const Rider& rider, const Args& args) { return giveBack(args, shownSpeed(rider)); }
int riderMph(const World&, const Rider& rider, const Args& args) {
    constexpr float MPH_PER_MPS = 2.237f;
    return giveBack(args, shownSpeed(rider) * MPH_PER_MPS);
}
int riderRpm(const World&, const Rider& rider, const Args& args) { return giveBack(args, rider.machine.avg_rpm); }
int riderMaxRpm(const World&, const Rider& rider, const Args& args) { return giveBack(args, rider.machine.params.max_rpm); }
int riderGear(const World&, const Rider& rider, const Args& args) { return giveBack(args, rider.machine.gear); }

// Along the track since the start, laps included. Nothing if the race doesn't know it yet, or in a free roam, which has no track.
std::optional<float> distanceOf(const World& world, const Rider& rider) {
    if (modeRules(world).roams) {
        return std::nullopt;
    }
    const auto found = std::ranges::find(world.race.order, rider.machine.racer, &TrackPos::rider);
    return found != world.race.order.end() ? std::optional(found->dist) : std::nullopt;
}
int riderDistance(const World& world, const Rider& rider, const Args& args) {
    const std::optional<float> distance = distanceOf(world, rider);
    return distance ? giveBack(args, *distance) : giveBack(args, sol::lua_nil);
}
int riderDistanceLeft(const World& world, const Rider& rider, const Args& args) {
    const std::optional<float> distance = distanceOf(world, rider);
    const TrackPath* const path = racePathOf(world);
    if (rider.info.finished) {
        return giveBack(args, 0);
    }
    if (!distance || path == nullptr || !hasFinish(world.rules.mode)) {
        return giveBack(args, sol::lua_nil);
    }
    return giveBack(args, std::max(finishDist(*path, world.rules.mode) - *distance, 0.0f));
}

// Behind the first player who is still in the race.
int riderMetresBehindLeader(const World& world, const Rider& rider, const Args& args) {
    const std::optional<float> distance = distanceOf(world, rider);
    const auto leader = static_cast<std::size_t>(world.race.leader);
    if (!distance || leader >= world.race.order.size()) {
        return giveBack(args, sol::lua_nil);
    }
    return giveBack(args, world.race.order[leader].dist - *distance);
}
int riderWaterDepth(const World&, const Rider& rider, const Args& args) { return giveBack(args, rider.machine.water_depth); }
// The rider nearest to him on the track, and how many metres that one is ahead.
int riderNearest(ScriptState& state, const Rider& rider, const Args& args) {
    if (rider.info.nearest_gap == NO_GAP || state.world->riders.find(rider.info.nearest) == nullptr) {
        return giveBack(args, sol::lua_nil);
    }
    giveBack(args, riderForLua(state, rider.info.nearest));
    giveBack(args, rider.info.nearest_gap);
    return 2;
}
// The number of the button, or nothing if another mod has it that isn't there. "horn" is the script's own mod's.
std::optional<std::size_t> buttonNumber(const ScriptState& state, const Args& args) {
    const std::string name = toText(args.call(), "a button's name", args.only());
    std::optional<TextId> id = TextId::parse(name);
    id = id ? id : TextId::parse(state.mod->id + ":" + name);
    const std::vector<TextId>& known = state.world->content.mod_inputs;
    const auto found = id ? std::ranges::find(known, *id) : known.end();
    if (found == known.end() && (!id || id->mod() == state.mod->id)) {
        fail("{}: {} has no input '{}' in its mod.json", args.call().text(), state.mod->id, name.substr(0, 60));
    }
    return found != known.end() ? std::optional(static_cast<std::size_t>(found - known.begin())) : std::nullopt;
}
int riderIsPressed(ScriptState& state, const Rider& rider, const Args& args) {
    const std::optional<std::size_t> button = buttonNumber(state, args);
    return giveBack(args, button && rider.mod_buttons.has(*button));
}
int riderWasPressed(ScriptState& state, const Rider& rider, const Args& args) {
    const std::optional<std::size_t> button = buttonNumber(state, args);
    return giveBack(args, button && rider.mod_buttons.has(*button) && !rider.mod_buttons_before.has(*button));
}
// Which way to go, and whether that is only the way back to the track.
int riderSign(const World& world, const Rider& rider, const Args& args) {
    const TrackPath* const path = racePathOf(world);
    const RacerArrow arrow = path != nullptr && distanceOf(world, rider) ? RR_racerArrow(*path, world, rider) : RacerArrow();
    if (arrow.kind == TurnKind::NONE) {
        return giveBack(args, sol::lua_nil);
    }
    giveBack(args, enumToText(arrow.kind));
    giveBack(args, arrow.reason != RacerArrow::Reason::TURN);
    return 2;
}

// All that he carries, as { [Weapon.CHAIN] = 2 }.
int riderWeapons(ScriptState& state, const Rider& rider, const Args& args) {
    sol::table list = state.sandbox.lua().create_table();
    for (int i = static_cast<int>(Weapon::HANDS) + 1; i < WEAPON_COUNT; i++) {
        const auto weapon = static_cast<Weapon>(i);
        if (const int count = rider.machine.weapon_count[weapon]; count > 0) {
            list.raw_set(enumToText(weapon), count);
        }
    }
    return giveBack(args, list);
}

int riderAttachments(ScriptState& state, const Rider& rider, const Args& args) {
    sol::table list = state.sandbox.lua().create_table();
    int number = 0;
    for (const TextId& kind : rider.attachments) {
        list.raw_set(++number, kind.text());
    }
    return giveBack(args, list);
}

// The move that he makes now, and with which hand or foot.
int riderAttack(ScriptState& state, const Rider& rider, const Args& args) {
    args.expectCount(0);
    const RiderAttack& attack = rider.body.attack;
    if (!attack.attacking) {
        return giveBack(args, sol::lua_nil);
    }
    return giveBack(args, state.sandbox.lua().create_table_with("side", attack.side > 0 ? "left" : "right", "weapon", enumToText(attack.weapon), "move",
                                                                enumToText(attack.move), "shows_weapon", attack.shows_weapon));
}

constexpr RiderFunction RIDER_FUNCTIONS[] = {
    {"addDamage", nullptr, riderAddDamage},
    {"setHealth", nullptr, riderSetHealth},
    {"addScore", nullptr, riderAddScore},
    {"setControl", nullptr, riderSetControl},
    {"setProfile", nullptr, riderSetProfile},
    {"setStyles", nullptr, riderSetStyles},
    {"setBodyHealth", nullptr, riderSetBodyHealth},
    {"giveWeapon", nullptr, riderGiveWeapon},
    {"takeWeapon", nullptr, riderTakeWeapon},
    {"selectWeapon", nullptr, riderSelectWeapon},
    {"givePowerUp", nullptr, riderGivePowerUp},
    {"attach", nullptr, riderAttach},
    {"playAnimation", nullptr, riderPlayAnimation},
    {"playFrom", nullptr, riderPlayFrom},
    {"stopAnimation", nullptr, riderStopAnimation},
    {"animation", riderAnimation},
    {"detach", nullptr, riderDetach},
    {"attachments", nullptr, nullptr, riderAttachments},
    {"setModel", nullptr, riderSetModel},
    {"model", riderModelNow},
    {"setVoice", nullptr, riderSetVoice},
    {"voice", riderVoiceNow},
    {"setLights", nullptr, riderSetLights},
    {"hasLights", nullptr, nullptr, riderHasLights, true},
    {"lights", nullptr, nullptr, riderLights},
    {"pieces", nullptr, nullptr, riderPieces},
    {"setHiddenPieces", nullptr, riderSetHiddenPieces},
    {"name", riderName},
    {"bike", riderBike},
    {"control", riderControl},
    {"gang", riderGang},
    {"profile", riderProfile},
    {"styles", riderStyles},
    {"health", riderHealth},
    {"maxHealth", riderMaxHealth},
    {"bodyHealth", riderBodyHealth},
    {"maxBodyHealth", riderMaxBodyHealth},
    {"weapon", riderWeapon},
    {"weapons", nullptr, nullptr, riderWeapons},
    {"powerUp", riderPowerUp},
    {"isAttacking", riderIsAttacking},
    {"attack", nullptr, nullptr, riderAttack},
    {"isStunned", riderIsStunned},
    {"isBlinded", riderIsBlinded},
    {"isIt", riderIsIt},
    {"isPressed", nullptr, nullptr, riderIsPressed, true},
    {"wasPressed", nullptr, nullptr, riderWasPressed, true},
    {"position", riderPosition},
    {"score", riderScore},
    {"peopleHit", riderPeopleHit},
    {"place", riderPlace},
    {"lap", riderLap},
    {"laps", riderLaps},
    {"time", riderTime},
    {"isInRace", nullptr},
    {"isRacing", riderIsRacing},
    {"isFinished", riderIsFinished},
    {"isWrecked", riderIsWrecked},
    {"isBusted", riderIsBusted},
    {"isPolice", riderIsPolice},
    {"isWoman", riderIsWoman},
    {"isOnBike", riderIsOnBike},
    {"speed", riderSpeed},
    {"mph", riderMph},
    {"rpm", riderRpm},
    {"maxRpm", riderMaxRpm},
    {"gear", riderGear},
    {"distance", riderDistance},
    {"distanceLeft", riderDistanceLeft},
    {"metresBehindLeader", riderMetresBehindLeader},
    {"waterDepth", riderWaterDepth},
    {"nearest", nullptr, nullptr, riderNearest},
    {"sign", riderSign},
};

constexpr GameFunction GAME_FUNCTIONS[] = {
    {"race", "addRider", raceAddRider},
    {"race", "riders", raceRiders},
    {"race", "track", raceTrack},
    {"race", "isRunning", raceIsRunning},
    {"race", "step", raceStep},
    {"race", "stepsPerSecond", raceStepsPerSecond},
    {"race", "setTimeSpeed", raceSetTimeSpeed},
    {"race", "timeSpeed", raceTimeSpeed},
    {"race", "riderCount", raceRiderCount},
    {"race", "phase", racePhase},
    {"race", "time", raceTime},
    {"race", "clock", raceClock},
    {"race", "mode", raceMode},
    {"race", "isBigGame", raceIsBigGame},
    {"race", "level", raceLevelOf},
    {"race", "laps", raceLaps},
    {"race", "isCircuit", raceIsCircuit},
    {"race", "countdown", raceCountdown},
    {"race", "results", raceResults},
    {"race", "ownRiders", raceOwnRiders},
    {"race", "timeText", raceTimeTextForLua},
    {"race", "change", raceChange},
    {"race", "exit", raceExit},
    {"race", "everybodysPower", raceEverybodysPower},
    {"race", "setEverybodysPower", raceSetEverybodysPower},
    {"race", "vehicleLights", raceVehicleLights},
    {"race", "setVehicleLights", raceSetVehicleLights},
    {"race", "streetLights", raceStreetLights},
    {"race", "setStreetLights", raceSetStreetLights},
    {"race", "windowLights", raceWindowLights},
    {"race", "setWindowLights", raceSetWindowLights},
    {"race", "setSignal", raceSetSignal},
    {"race", "signal", raceSignal},
    {"race", "setThingLights", raceSetThingLights},
    {"race", "thingLights", raceThingLights},
    {"race", "pickups", racePickups},
    {"race", "addPickup", raceAddPickup},
    {"race", "clearPickups", raceClearPickups},
    {"sky", "changeSun", skyChangeSun},
    {"sky", "sunHeight", skySunHeight},
    {"sky", "setDayLength", skySetDayLength},
    {"sky", "dayLength", skyDayLength},
    {"sky", "setWeatherLength", skySetWeatherLength},
    {"sky", "weatherLength", skyWeatherLength},
    {"sky", "setWeather", skySetWeather},
    {"sky", "weather", skyWeather},
    {"content", "addBike", contentAddBike},
    {"content", "changeBike", contentChangeBike},
    {"content", "bike", contentBike},
    {"content", "bikes", contentBikes},
    {"content", "addTrack", contentAddTrack},
    {"content", "changeTrack", contentChangeTrack},
    {"content", "track", contentTrack},
    {"content", "tracks", contentTracks},
    {"content", "addRider", contentAddRider},
    {"content", "changeRider", contentChangeRider},
    {"content", "rider", contentRider},
    {"content", "riders", contentRiders},
    {"content", "addDriveStyle", contentAddDriveStyle},
    {"content", "changeDriveStyle", contentChangeDriveStyle},
    {"content", "driveStyle", contentDriveStyle},
    {"content", "driveStyles", contentDriveStyles},
    {"content", "addFightStyle", contentAddFightStyle},
    {"content", "changeFightStyle", contentChangeFightStyle},
    {"content", "fightStyle", contentFightStyle},
    {"content", "fightStyles", contentFightStyles},
    {"content", "addPaceStyle", contentAddPaceStyle},
    {"content", "changePaceStyle", contentChangePaceStyle},
    {"content", "paceStyle", contentPaceStyle},
    {"content", "paceStyles", contentPaceStyles},
    {"content", "addAttachment", contentAddAttachment},
    {"content", "attachment", contentAttachment},
    {"content", "attachments", contentAttachments},
    {"content", "addRiderModel", contentAddRiderModel},
    {"content", "addVoice", contentAddVoice},
    {"content", "voices", contentVoices},
    {"content", "riderModels", contentRiderModels},
    {"content", "addAnimation", contentAddAnimation},
    {"content", "animations", contentAnimations},
    {"content", "addToGroup", contentAddToGroup},
    {"content", "setPlace", contentSetPlace},
    {"content", "addLight", contentAddLight},
    {"content", "removeLights", contentRemoveLights},
    {"content", "ignoreLighting", contentIgnoreLighting},
    {"events", "on", eventsOn},
    {"events", "send", eventsSend},
    {"mods", "get", modsGet},
    {"mods", "offer", modsOffer},
    {"events", "onRaceStart", eventsOnRaceStart},
    {"events", "onRaceEnd", eventsOnRaceEnd},
    {"events", "onStep", eventsOnStep},
    {"events", "onHit", eventsOnHit},
    {"events", "onBlow", eventsOnBlow},
    {"events", "onPickup", eventsOnPickup},
    {"events", "onPersonHit", eventsOnPersonHit},
    {"events", "onFinish", eventsOnFinish},
    {"events", "onZoneEnter", eventsOnZoneEnter},
    {"events", "onZoneLeave", eventsOnZoneLeave},
    {"events", "onRide", eventsOnRide},
    {"random", "int", randomInt},
    {"random", "float", randomFloat},
    {"", "log", logLine},
    {"", "print", logLine},
    {"", "langText", langTextForLua},
    {"", "require", requireFile},
};

// The functions of ours that Lua calls have the state and an entry of the lists above as upvalues.
template <typename Entry>
const Entry& entryOf(lua_State* lua) {
    return *static_cast<const Entry*>(lua_touserdata(lua, lua_upvalueindex(2)));
}
ScriptState& stateOf(lua_State* lua) {
    return *static_cast<ScriptState*>(lua_touserdata(lua, lua_upvalueindex(1)));
}
template <typename Entry>
void pushUpvalues(lua_State* lua, ScriptState& state, const Entry& entry) {
    lua_pushlightuserdata(lua, &state);
    lua_pushlightuserdata(lua, const_cast<Entry*>(&entry));
}

int callGameFunction(lua_State* lua) {
    return runForLua(lua, [lua] {
        const auto& function = entryOf<GameFunction>(lua);
        return function.run(stateOf(lua), Args(lua, function.module, function.name));
    });
}

std::uint64_t toKey(RiderId id) {
    return static_cast<std::uint64_t>(id.index) << 32 | id.generation;
}
RiderId fromKey(std::uint64_t key) {
    return {static_cast<std::uint32_t>(key >> 32), static_cast<std::uint32_t>(key)};
}

int callRiderFunction(lua_State* lua) {
    return runForLua(lua, [lua] {
        ScriptState& state = stateOf(lua);
        const auto& function = entryOf<RiderFunction>(lua);
        const auto key = static_cast<std::uint64_t>(lua_tointeger(lua, lua_upvalueindex(3)));
        const auto self = state.riders.find(key);
        const Args args(lua, "rider", function.name, self != state.riders.end() ? self->second.pointer() : nullptr);
        const RiderId id = fromKey(key);
        const bool is_change = function.change != nullptr || function.change_others != nullptr;
        World* const changeable = is_change ? &raceToChange(state, args.call()) : nullptr;
        const World& world = raceFor(state, args.call());
        const Rider* const rider = world.riders.find(id);
        if (!is_change && !function.has_value) {
            args.expectCount(0);
        }
        if (function.read == nullptr && !is_change && function.read_others == nullptr) {
            return giveBack(args, rider != nullptr);  // isInRace
        }
        if (rider == nullptr) {
            fail("{}: this rider is no longer in the race", args.call().text());
        }
        if (function.change_others != nullptr) {
            return function.change_others(state, *changeable, *changeable->riders.find(id), args);
        }
        return function.change != nullptr        ? function.change(*changeable, *changeable->riders.find(id), args)
               : function.read_others != nullptr ? function.read_others(state, *rider, args)
                                                 : function.read(world, *rider, args);
    });
}

// --- shared: values that all players see. A mod's `shared.laps` is the World's "my_mod:laps" ---

TextId sharedId(const ScriptState& state, const sol::object& key, bool is_change) {
    const std::string name = toText({"", "shared"}, "a name", key);
    std::optional<TextId> id = TextId::parse(name);
    if (!id && !state.mod->is_console) {
        id = TextId::parse(state.mod->id + ":" + name);
    }
    if (!id) {
        fail("shared needs {} of small letters, digits and '_', got {}", state.mod->is_console ? "a name such as 'my_mod:laps'," : "a name",
             describe(key));
    }
    if (is_change && !state.mod->is_console && id->mod() != state.mod->id) {
        fail("shared['{}'] belongs to another mod, which alone can change it", id->text());
    }
    return *id;
}

// "shared.laps", for messages. Only good as long as the ID.
CallName callName(const TextId& id) {
    return {"shared", id.text().c_str() + id.mod().size() + 1};
}

sol::object toLuaValue(sol::state_view lua, const SharedValue& value) {
    const double* const number = std::get_if<double>(&value);
    if (number != nullptr && *number == std::floor(*number) && std::abs(*number) < 1e15) {
        return sol::make_object(lua, static_cast<lua_Integer>(*number));
    }
    return std::visit([&lua](const auto& given) { return sol::make_object(lua, given); }, value);
}

sol::object readShared(const ScriptState& state, sol::state_view lua, const sol::object& key) {
    const TextId id = sharedId(state, key, false);
    const World& world = raceFor(state, callName(id));
    const auto found = world.shared_values.find(id);
    if (found == world.shared_values.end()) {
        return sol::make_object(lua, sol::lua_nil);
    }
    return toLuaValue(lua, found->second);
}

// Nothing if a value of that type can't be shared.
std::optional<SharedValue> toShared(const CallName& call, const sol::object& value) {
    if (value.get_type() == sol::type::boolean) {
        return value.as<bool>();
    }
    if (value.get_type() == sol::type::number && std::isfinite(value.as<double>())) {
        return value.as<double>();
    }
    if (value.get_type() != sol::type::string) {
        return std::nullopt;
    }
    std::string text = value.as<std::string>();
    if (text.size() > MAX_SHARED_TEXT || !isPlainText(text)) {
        fail("{}: a shared text can have {} bytes of plain text", call.text(), MAX_SHARED_TEXT);
    }
    return text;
}

void writeShared(ScriptState& state, const sol::object& key, const sol::object& value) {
    const TextId id = sharedId(state, key, true);
    const CallName call = callName(id);
    World& world = raceToChange(state, call);
    if (value.get_type() == sol::type::lua_nil) {
        world.shared_values.erase(id);
        return;
    }
    const std::optional<SharedValue> shared = toShared(call, value);
    if (!shared) {
        fail("{} can be true, false, a number, a text or nil, got {}", call.text(), describe(value));
    }
    state.sandbox.useSteps(STEPS_PER_ADDED / 10);
    world.shared_values[id] = *shared;
}

sol::table makeShared(ScriptState& state) {
    sol::state_view lua = state.sandbox.lua();
    sol::table rules = lua.create_table();
    rules.set_function("__index", [&state](const sol::object&, const sol::object& key, sol::this_state now) { return readShared(state, now.L, key); });
    rules.set_function("__newindex", [&state](const sol::object&, const sol::object& key, const sol::object& value) { writeShared(state, key, value); });
    rules.raw_set("__metatable", false);
    sol::table shared = lua.create_table();
    shared[sol::metatable_key] = rules;
    return shared;
}

// --- options: what the player has set. A mod's `options.laps` is "my_mod:laps", and it can read another's by that name ---

// During a race those that change it are in its content: online they are the host's.
sol::object readOption(const ScriptState& state, sol::state_view lua, const sol::object& key) {
    const std::string name = toText({"", "options"}, "an option's name", key);
    std::optional<TextId> id = TextId::parse(name);
    id = id ? id : TextId::parse(state.mod->id + ":" + name);
    const auto known = id ? state.options.find(*id) : state.options.end();
    if (known == state.options.end()) {
        if (id && id->mod() != state.mod->id) {
            return sol::make_object(lua, sol::lua_nil);  // that mod isn't there, or is another version
        }
        fail("{} has no option '{}' in its mod.json", state.mod->id, name.substr(0, 60));
    }
    if (known->second.is_personal && !state.is_ui) {
        fail("options['{}'] is only for each player himself, so the race can't know it: read it in ui.lua", id->text());
    }
    if (state.world != nullptr && !known->second.is_personal) {
        if (const auto in_race = state.world->content.mod_options.find(*id); in_race != state.world->content.mod_options.end()) {
            return toLuaValue(lua, in_race->second);
        }
    }
    return toLuaValue(lua, known->second.value);
}

sol::table makeOptions(ScriptState& state) {
    sol::state_view lua = state.sandbox.lua();
    const sol::object read = sol::make_object(lua, sol::as_function([&state](const sol::object&, const sol::object& key, sol::this_state now) { return readOption(state, now.L, key); }));
    return strictTable(lua, "options", lua.create_table(), read);
}

}  // namespace

void takeOptions(ScriptState& state, std::span<const Mod> mods) {
    for (const Mod& mod : mods) {
        for (const ModOption& option : mod.options) {
            state.options[*TextId::parse(mod.info.id + ":" + option.id)] = {valueOf(mod, option), isPersonal(mod, option)};
        }
        takePlayable(state, mod);
    }
}

void addModules(ScriptState& state, ScriptMod& mod, std::initializer_list<std::span<const GameFunction>> lists) {
    sol::state_view lua = state.sandbox.lua();
    lua_State* const raw = lua.lua_state();
    std::map<std::string, sol::table> modules;
    for (const std::span<const GameFunction> functions : lists) {
        for (const GameFunction& function : functions) {
            pushUpvalues(raw, state, function);
            lua_pushcclosure(raw, callGameFunction, 2);
            const sol::object made(raw, -1);
            lua_pop(raw, 1);
            if (*function.module == '\0') {
                mod.globals.raw_set(function.name, made);
                continue;
            }
            const auto [module, is_new] = modules.try_emplace(function.module);
            if (is_new) {
                module->second = lua.create_table();
            }
            module->second.raw_set(function.name, made);
        }
    }
    for (const auto& [name, content] : modules) {
        mod.globals.raw_set(name, strictTable(lua, name, content));
    }
}

ScriptMod& addScriptMod(ScriptState& state, const std::string& id, ModKind kind) {
    ScriptMod& mod = state.mods.emplace_back();
    mod.id = id;
    mod.kind = kind;
    mod.memory = &state.sandbox.addMemory(MAX_SCRIPT_MEMORY);
    mod.globals = state.sandbox.makeGlobals();
    addModules(state, mod, {GAME_FUNCTIONS, playFunctions(), orderFunctions(), taskFunctions(), policeFunctions(), peopleFunctions(), vehicleFunctions(), worldFunctions(), riderFunctions(), saveFunctions(), objectFunctions()});
    mod.globals.raw_set("shared", makeShared(state));
    mod.globals.raw_set("options", makeOptions(state));
    sol::state_view lua = state.sandbox.lua();
    addEnum<RiderControl>(lua, mod.globals);
    addEnum<Gang>(lua, mod.globals);
    addEnum<GameMode>(lua, mod.globals);
    addEnum<RaceLevel>(lua, mod.globals);
    addEnum<RacePhase>(lua, mod.globals);
    addEnum<Handling>(lua, mod.globals);
    addEnum<TurnKind>(lua, mod.globals);
    addEnum<Surface>(lua, mod.globals);
    addEnum<Weapon>(lua, mod.globals);
    addEnum<AttackMove>(lua, mod.globals);
    addEnum<PowerUp>(lua, mod.globals);
    addEnum<PickupKind>(lua, mod.globals);
    addEnum<RideEventKind>(lua, mod.globals);
    addEnum<RideButton>(lua, mod.globals);
    addEnum<AttachTo>(lua, mod.globals);
    addEnum<SeatKind>(lua, mod.globals);
    addEnum<LightKind>(lua, mod.globals);
    addEnum<RideTask>(lua, mod.globals);
    addEnum<PersonState>(lua, mod.globals);
    addEnum<VehicleKind>(lua, mod.globals);
    addEnum<CarTask>(lua, mod.globals);
    addEnum<PoliceDuty>(lua, mod.globals);
    addEnum<ChaseEnd>(lua, mod.globals);
    return mod;
}

std::optional<ScriptError> loadScripts(ScriptState& state, ScriptMod& mod, const Mod& source, const std::string& main_file) {
    for (const auto& [path, contents] : source.files) {
        if (path.ends_with(".lua")) {
            mod.files.emplace(path, contents);
        }
    }
    const auto main = mod.files.find(main_file);
    if (main == mod.files.end()) {
        return std::nullopt;  // only pictures or words
    }
    if (auto error = state.sandbox.compile(*mod.memory, main->second, mod.id + "/" + main->first, mod.globals)) {
        return error;
    }
    return state.sandbox.call(*mod.memory, 0, 0, LOAD_LIMIT);
}

void logScriptError(ScriptState& state, const ScriptMod& mod, const ScriptError& error) {
    const unsigned failures = ++state.failures[error.file + ":" + std::to_string(error.line)];
    if (std::has_single_bit(failures)) {
        const std::string times = failures > 1 ? std::format(" (failed here {} times)", failures) : "";
        writeLog(LOG_LEVEL_ERROR, "lua", error.file, error.line, std::format("{}: {}{}\n{}", mod.id, error.text, times, error.stack));
    }
}

void reportScriptError(ScriptState& state, ScriptMod& mod, const ScriptError& error) {
    constexpr int MAX_COSTLY_ERRORS = 3;  // then the mod is switched off, or every step would be slow
    logScriptError(state, mod, error);
    if (error.is_costly && ++mod.costly_errors == MAX_COSTLY_ERRORS && !mod.is_console) {
        mod.is_off = true;
        writeLog(LOG_LEVEL_ERROR, "lua", error.file, error.line,
                 mod.id + " used too much time or memory " + std::to_string(MAX_COSTLY_ERRORS) + " times: its events are off until the mods are loaded again");
    }
}

sol::object riderForLua(ScriptState& state, RiderId id) {
    sol::state_view lua = state.sandbox.lua();
    if (!id) {
        return sol::make_object(lua, sol::lua_nil);
    }
    const std::uint64_t key = toKey(id);
    if (const auto found = state.riders.find(key); found != state.riders.end()) {
        return found->second;
    }
    // Each rider has functions of its own, for rider.addDamage() without a colon. They are made when
    // a script first asks for them, as most are never used.
    const sol::object missing = sol::make_object(lua, sol::as_function([&state, key](sol::table functions, const sol::object& name) -> sol::object {
        const std::string wanted = name.get_type() == sol::type::string ? name.as<std::string>() : "";
        for (const std::span<const RiderFunction> functions_of : {std::span<const RiderFunction>(RIDER_FUNCTIONS), orderRiderFunctions(), seatRiderFunctions(), taskRiderFunctions(), policeRiderFunctions(), peopleRiderFunctions(), vehicleRiderFunctions(), valueRiderFunctions(), motionRiderFunctions()}) {
            for (const RiderFunction& function : functions_of) {
                if (wanted != function.name) {
                    continue;
                }
                lua_State* const raw = functions.lua_state();
                pushUpvalues(raw, state, function);
                lua_pushinteger(raw, static_cast<lua_Integer>(key));
                lua_pushcclosure(raw, callRiderFunction, 3);
                const sol::object made(raw, -1);
                lua_pop(raw, 1);
                functions.raw_set(wanted, made);
                return made;
            }
        }
        fail("a rider has no {}", describe(name));
    }));
    sol::table rider = strictTable(lua, "rider", lua.create_table(), missing);
    sol::table rules = rider[sol::metatable_key];
    rules.set_function("__tostring", [&state, id](const sol::object&) {
        const Rider* const found = state.world != nullptr ? state.world->riders.find(id) : nullptr;
        return found != nullptr ? "rider " + found->name : "a rider who left";
    });
    state.riders.emplace(key, rider);
    state.rider_tables.emplace(rider.pointer(), id);
    return rider;
}

RiderId riderFromLua(const ScriptState& state, const sol::object& given) {
    const auto found = given.get_type() == sol::type::table ? state.rider_tables.find(given.pointer()) : state.rider_tables.end();
    return found != state.rider_tables.end() ? found->second : RiderId();
}

sol::table rideEventForLua(ScriptState& state, const RideEvent& event) {
    sol::table table = state.sandbox.lua().create_table_with("kind", enumToText(event.kind), "rider", riderForLua(state, event.rider), "other",
                                                             riderForLua(state, event.other), "strength", event.strength, "x", event.place.x, "y",
                                                             event.place.y, "z", event.place.z);
    if (event.weapon != Weapon::NONE) {
        table.raw_set("weapon", enumToText(event.weapon));
    }
    if (event.move != AttackMove::NONE) {
        table.raw_set("move", enumToText(event.move), "knocks_out", event.knocks_out);
    }
    if (event.vehicle) {
        table.raw_set("is_vehicle", true, "vehicle", vehicleForLua(state, event.vehicle));
    }
    if (event.other_vehicle) {
        table.raw_set("other_vehicle", vehicleForLua(state, event.other_vehicle));
    }
    if (event.object) {
        table.raw_set("object", objectForLua(state, event.object));
    }
    if (event.person) {
        table.raw_set("person", personForLua(state, event.person));
    }
    if (event.pickup) {
        table.raw_set("pickup", enumToText(*event.pickup));
    }
    return table;
}

sol::table ridersForLua(ScriptState& state, std::span<const RiderId> ids) {
    sol::table list = state.sandbox.lua().create_table(static_cast<int>(ids.size()));
    int number = 0;
    for (const RiderId id : ids) {
        list.raw_set(++number, riderForLua(state, id));
    }
    return list;
}

void forgetOldRiders(ScriptState& state) {
    forgetOldThings(state.people, [&state](std::uint64_t key) { return state.world->people.find(idOf<Person>(key)) != nullptr; });
    forgetOldThings(state.objects, [&state](std::uint64_t key) { return state.world->objects.find(idOf<MovingObject>(key)) != nullptr; });
    forgetOldThings(state.vehicles, [&state](std::uint64_t key) { return state.world->vehicles.find(idOf<Vehicle>(key)) != nullptr; });
    std::erase_if(state.riders, [&state](const auto& entry) {
        const bool has_left = state.world->riders.find(fromKey(entry.first)) == nullptr;
        if (has_left) {
            state.rider_tables.erase(entry.second.pointer());
        }
        return has_left;
    });
}
