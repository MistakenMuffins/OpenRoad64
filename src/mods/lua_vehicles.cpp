#include "mods/lua_vehicles.hpp"

#include <algorithm>
#include <cmath>
#include <iterator>
#include <optional>
#include <utility>
#include <vector>

#include "assets/asset_names.hpp"
#include "game/cars/car_driver.hpp"
#include "game/cars/car_signals.hpp"
#include "game/cars/car_tuning.hpp"
#include "game/cars/free_cars.hpp"
#include "game/core/angles.hpp"
#include "game/core/numbers.hpp"
#include "game/things/seats.hpp"
#include "game/traffic/spawn.hpp"
#include "game/traffic/traffic.hpp"
#include "mods/lua_lights.hpp"
#include "mods/lua_motion.hpp"
#include "mods/lua_things.hpp"

namespace {

constexpr std::int64_t STEPS_PER_VEHICLE = 1000;  // to add one: it takes memory outside of Lua too
constexpr int VEHICLES_PER_STEP = 10;             // looked through as fast as one of Lua's steps
constexpr float SLOWEST_ORDER = 0.1f;             // metres a second

void countSearch(ScriptState& state, const World& world) { state.sandbox.useSteps(static_cast<int>(world.vehicles.size()) / VEHICLES_PER_STEP); }

int raceVehicles(ScriptState& state, const Args& args) {
    args.expectCount(0);
    const World& world = raceFor(state, args.call());
    sol::table list = state.sandbox.lua().create_table(static_cast<int>(world.vehicles.size()));
    int number = 0;
    for (const auto [id, vehicle] : world.vehicles) {
        list.raw_set(++number, vehicleForLua(state, id));
    }
    return giveBack(args, list);
}

const Vehicle& vehicleOf(const World& world, std::uint64_t key, const Args& args) {
    const Vehicle* const vehicle = world.vehicles.find(idOf<Vehicle>(key));
    if (vehicle == nullptr) {
        fail("{}: this vehicle is no longer in the race", args.call().text());
    }
    return *vehicle;
}

template <typename Read>
int readVehicle(ScriptState& state, std::uint64_t key, const Args& args, const Read& read) {
    args.expectCount(0);
    return giveBack(args, read(vehicleOf(raceFor(state, args.call()), key, args)));
}

const Vehicle& vehicleToRead(ScriptState& state, std::uint64_t key, const Args& args) { return vehicleOf(raceFor(state, args.call()), key, args); }
int vehicleSpeed(ScriptState& state, std::uint64_t key, const Args& args) {
    return readVehicle(state, key, args, [](const Vehicle& vehicle) { return vehicle.body.speed; });
}
int vehicleDistance(ScriptState& state, std::uint64_t key, const Args& args) {
    return readVehicle(state, key, args, [](const Vehicle& vehicle) { return vehicle.dist; });
}
// How something looks, by its number in WorldMap::object_kinds. Null if the content doesn't say.
const TextId* modelOf(const World& world, int object_kind) {
    const auto kind = static_cast<std::size_t>(object_kind);
    const bool has_name = world.content.things && kind < world.content.things->placed_models.size() && !world.content.things->placed_models[kind].empty();
    return has_name ? &world.content.things->placed_models[kind] : nullptr;
}
int vehicleModel(ScriptState& state, std::uint64_t key, const Args& args) {
    args.expectCount(0);
    const World& world = raceFor(state, args.call());
    const Vehicle& vehicle = vehicleOf(world, key, args);
    if (vehicle.added >= 0) {
        return giveBack(args, world.content.added_vehicles[static_cast<std::uint32_t>(vehicle.added)].id.text());
    }
    const TextId* const model = modelOf(world, vehicle.object_kind);
    return model != nullptr ? giveBack(args, model->text()) : giveBack(args, sol::lua_nil);
}
int vehicleKind(ScriptState& state, std::uint64_t key, const Args& args) {
    return readVehicle(state, key, args, [](const Vehicle& vehicle) { return enumToText(vehicle.kind); });
}
int vehicleIsPolice(ScriptState& state, std::uint64_t key, const Args& args) {
    return readVehicle(state, key, args, [](const Vehicle& vehicle) { return vehicle.kind == VehicleKind::POLICE_CAR; });
}
int vehicleIsOncoming(ScriptState& state, std::uint64_t key, const Args& args) {
    return readVehicle(state, key, args, [](const Vehicle& vehicle) { return vehicle.dir < 0; });
}
int vehicleIsInRace(ScriptState& state, std::uint64_t key, const Args& args) {
    args.expectCount(0);
    return giveBack(args, raceFor(state, args.call()).vehicles.find(idOf<Vehicle>(key)) != nullptr);
}

Vehicle& policeCarToChange(ScriptState& state, std::uint64_t key, const Args& args) {
    World& world = raceToChange(state, args.call());
    if (vehicleOf(world, key, args).kind != VehicleKind::POLICE_CAR) {
        fail("{} only works for a police car", args.call().text());
    }
    return *world.vehicles.find(idOf<Vehicle>(key));
}
// Whether it does.
int vehicleStartChase(ScriptState& state, std::uint64_t key, const Args& args) {
    Vehicle& car = policeCarToChange(state, key, args);
    return giveBack(args, startChase(*state.world, car, toRider(state, args.call(), args.only())));
}
int vehicleEndChase(ScriptState& state, std::uint64_t key, const Args& args) {
    args.expectCount(0);
    endChase(policeCarToChange(state, key, args));
    return 0;
}
int vehicleIsChasing(ScriptState& state, std::uint64_t key, const Args& args) {
    return readVehicle(state, key, args, [&](const Vehicle& vehicle) { return static_cast<bool>(chasedBy(*state.world, vehicle)); });
}
int vehicleChaseTarget(ScriptState& state, std::uint64_t key, const Args& args) {
    return readVehicle(state, key, args, [&](const Vehicle& vehicle) { return riderForLua(state, chasedBy(*state.world, vehicle)); });
}

// --- Free ones ---

Vehicle& vehicleToChange(ScriptState& state, std::uint64_t key, const Args& args) {
    World& world = raceToChange(state, args.call());
    vehicleOf(world, key, args);
    return *world.vehicles.find(idOf<Vehicle>(key));
}
int vehicleSetPosition(ScriptState& state, std::uint64_t key, const Args& args) {
    if (const TrackPath* const path = racePathOf(raceFor(state, args.call()))) {
        state.sandbox.useSteps(path->nodeCount() / 2);  // far away it looks for its place on the road
    }
    return changeMotion<vehicleToChange, changePosition<Vehicle>>(state, key, args);
}

int vehicleTakeOver(ScriptState& state, std::uint64_t key, const Args& args) {
    args.expectCount(0);
    takeOver(*state.world, vehicleToChange(state, key, args));
    return 0;
}
int vehicleGiveBack(ScriptState& state, std::uint64_t key, const Args& args) {
    args.expectCount(0);
    Vehicle& car = vehicleToChange(state, key, args);
    if (Rider* const driver = state.changeable->riders.find(driverOf(*state.world, idOf<Vehicle>(key)))) {
        driver->seat.drives = false;  // and only sits in it from now on
    }
    giveBack(*state.world, car);
    return 0;
}
int vehicleIsFree(ScriptState& state, std::uint64_t key, const Args& args) {
    return readVehicle(state, key, args, [](const Vehicle& vehicle) { return vehicle.is_free && !vehicle.is_roaming; });
}

int vehicleSetValues(ScriptState& state, std::uint64_t key, const Args& args) {
    args.expectCount(1);
    const Options options(args, 0, {"grip", "steering", "power", "braking", "top_speed"});
    Vehicle& car = vehicleToChange(state, key, args);
    CarValues values = car.values;  // a mistake in one of them changes none
    for (const CarValueRange& range : CAR_VALUES) {
        values.*range.member = options.number(range.name, range.least, range.most, values.*range.member);
    }
    car.values = values;
    return 0;
}
int vehicleValues(ScriptState& state, std::uint64_t key, const Args& args) {
    return readVehicle(state, key, args, [&](const Vehicle& vehicle) {
        sol::table values = state.sandbox.lua().create_table();
        for (const CarValueRange& range : CAR_VALUES) {
            values.raw_set(range.name, vehicle.values.*range.member);
        }
        return values;
    });
}

// --- Orders: also for those of the traffic ---

// `false` takes one back.
int vehicleSetOrders(ScriptState& state, std::uint64_t key, const Args& args) {
    Vehicle& car = vehicleToChange(state, key, args);
    args.expectCount(1);
    const Options options(args, 0, {"offset", "speed", "most_speed", "minds_others", "minds_riders"});
    const auto isFalse = [&](const char* name) {
        const sol::object given = options.get(name);
        return given.get_type() == sol::type::boolean && !given.as<bool>();
    };
    CarOrders orders = car.orders;  // a mistake in one of them changes none
    if (options.has("offset")) {
        orders.has_offset = !isFalse("offset");
        orders.offset = orders.has_offset ? options.number("offset", -FARTHEST_ORDER, FARTHEST_ORDER) : 0;
    }
    for (const auto& [name, speed] : {std::pair{"speed", &orders.speed}, std::pair{"most_speed", &orders.most_speed}}) {
        if (options.has(name)) {
            *speed = isFalse(name) ? 0 : options.number(name, SLOWEST_ORDER, FASTEST_ORDER);
        }
    }
    if (options.has("minds_others")) {
        orders.minds_others = options.isOn("minds_others");
    }
    if (options.has("minds_riders")) {
        orders.minds_riders = options.isOn("minds_riders") ? MindsRiders::YES : MindsRiders::NO;
    }
    car.orders = orders;
    return 0;
}

// A free one then drives along the road, as right after takeOver().
int vehicleClearOrders(ScriptState& state, std::uint64_t key, const Args& args) {
    args.expectCount(0);
    Vehicle& car = vehicleToChange(state, key, args);
    car.orders = {};
    if (car.is_free) {
        giveTask(*state.world, car, CarTask::DRIVE);
    }
    return 0;
}

int vehicleOrders(ScriptState& state, std::uint64_t key, const Args& args) {
    args.expectCount(0);
    const CarOrders& orders = vehicleOf(raceFor(state, args.call()), key, args).orders;
    sol::state_view lua(args.lua());
    sol::table given = lua.create_table_with("minds_others", orders.minds_others);
    if (orders.minds_riders != MindsRiders::USUAL) {
        given.raw_set("minds_riders", orders.minds_riders == MindsRiders::YES);
    }
    if (orders.has_offset) {
        given.raw_set("offset", orders.offset);
    }
    if (orders.speed > 0) {
        given.raw_set("speed", orders.speed);
    }
    if (orders.most_speed > 0) {
        given.raw_set("most_speed", orders.most_speed);
    }
    if (orders.has_controls) {
        const CarControls& controls = orders.controls;
        given.raw_set("controls", lua.create_table_with("steer", controls.steer, "throttle", controls.throttle, "brake", controls.brake, "reverse", controls.reverses, "handbrake",
                                                        controls.has_handbrake));
    }
    return giveBack(args, given);
}

// --- Tasks and controls: whoever is still in the traffic is taken over ---

int beginTask(ScriptState& state, std::uint64_t key, const Args& args, CarTask task, const Aim& aim = {}, float distance = 0) {
    Vehicle& car = vehicleToChange(state, key, args);
    if (aim.kind == AimKind::VEHICLE && aim.vehicle == idOf<Vehicle>(key)) {
        fail("{}: a vehicle can't be its own target", args.call().text());
    }
    takeOver(*state.world, car);
    // These two stay done, whatever their target does. So the same one again begins anew, as with a rider; giveTask() would let it be.
    if ((task == CarTask::FLEE || task == CarTask::GO_TO) && car.state.way.is_done) {
        giveTask(*state.world, car, CarTask::NONE);
    }
    giveTask(*state.world, car, task, aim, distance);
    return 0;
}
int beginWithoutAim(ScriptState& state, std::uint64_t key, const Args& args, CarTask task) {
    args.expectCount(0);
    return beginTask(state, key, args, task);
}
int beginWithAim(ScriptState& state, std::uint64_t key, const Args& args, CarTask task, bool has_distance) {
    vehicleToChange(state, key, args);
    if (args.count() == 0 || !has_distance) {
        args.expectCount(1);
    }
    args.expectAtMost(2);
    const Aim aim = aimFromLua(state, args.call(), args[0]);
    float distance = 0;
    if (args.count() == 2) {
        const Options options(args, 1, {"distance"});
        options.readPositive("distance", distance);
        if (!(distance <= FARTHEST_ORDER)) {
            fail("{} must be at most {}, got {}", options.placeOf("distance").text(), FARTHEST_ORDER, distance);
        }
    }
    return beginTask(state, key, args, task, aim, distance);
}

int vehicleDrive(ScriptState& state, std::uint64_t key, const Args& args) { return beginWithoutAim(state, key, args, CarTask::DRIVE); }
int vehicleTurnRound(ScriptState& state, std::uint64_t key, const Args& args) { return beginWithoutAim(state, key, args, CarTask::TURN_ROUND); }
int vehicleStop(ScriptState& state, std::uint64_t key, const Args& args) { return beginWithoutAim(state, key, args, CarTask::PULL_OVER); }
int vehicleFollow(ScriptState& state, std::uint64_t key, const Args& args) { return beginWithAim(state, key, args, CarTask::FOLLOW, true); }
int vehicleFlee(ScriptState& state, std::uint64_t key, const Args& args) { return beginWithAim(state, key, args, CarTask::FLEE, true); }
int vehicleChase(ScriptState& state, std::uint64_t key, const Args& args) { return beginWithAim(state, key, args, CarTask::CHASE, false); }
int vehicleGoTo(ScriptState& state, std::uint64_t key, const Args& args) { return beginWithAim(state, key, args, CarTask::GO_TO, false); }

// One of the traffic has none to end, so nothing happens to it.
int vehicleEndTask(ScriptState& state, std::uint64_t key, const Args& args) {
    args.expectCount(0);
    if (Vehicle& car = vehicleToChange(state, key, args); car.is_free) {
        giveTask(*state.world, car, CarTask::NONE);
    }
    return 0;
}

int vehicleTask(ScriptState& state, std::uint64_t key, const Args& args) {
    args.expectCount(0);
    const Vehicle& car = vehicleOf(raceFor(state, args.call()), key, args);
    giveBack(args, enumToText(car.is_free ? car.orders.task : CarTask::NONE));
    giveBack(args, aimForLua(state, car.is_free ? car.orders.aim : Aim()));
    giveBack(args, car.is_free && car.state.way.is_done);
    return 3;
}

int vehicleSetControls(ScriptState& state, std::uint64_t key, const Args& args) {
    Vehicle& car = vehicleToChange(state, key, args);
    args.expectCount(1);
    if (args[0].get_type() == sol::type::lua_nil) {
        car.orders.has_controls = false;
        car.orders.controls = {};
        return 0;
    }
    const Options options(args, 0, {"steer", "throttle", "brake", "reverse", "handbrake"});
    const CarControls controls = {options.number("steer", -1, 1, 0), options.number("throttle", 0, 1, 0), options.number("brake", 0, 1, 0), options.isOn("reverse"), options.isOn("handbrake")};
    takeOver(*state.world, car);
    car.orders.has_controls = true;
    car.orders.controls = controls;
    return 0;
}

// --- Horn, siren and engine ---

int vehicleHonk(ScriptState& state, std::uint64_t key, const Args& args) {
    constexpr float USUAL = 0.5f;  // seconds
    Vehicle& car = vehicleToChange(state, key, args);
    args.expectAtMost(1);
    const float seconds = args.count() == 1 ? toFloat(args.call(), "a number of seconds", args[0]) : USUAL;
    if (!(seconds >= 0 && seconds <= LONGEST_HONK)) {
        fail("{} needs from 0 to {} seconds, got {}", args.call().text(), LONGEST_HONK, seconds);
    }
    honk(*state.world, car, seconds);
    return 0;
}
int vehicleIsHonking(ScriptState& state, std::uint64_t key, const Args& args) {
    return readVehicle(state, key, args, [&](const Vehicle& vehicle) { return isHonking(*state.world, vehicle); });
}
int vehicleSetSiren(ScriptState& state, std::uint64_t key, const Args& args) {
    Vehicle& car = vehicleToChange(state, key, args);
    args.expectCount(1);
    if (!canHaveSiren(car)) {
        fail("{} only works for police cars and ambulances", args.call().text());
    }
    const bool is_usual = args[0].get_type() == sol::type::lua_nil;
    car.signals.siren = is_usual ? SirenChoice::USUAL : toBool(args.call(), "true, false or nil", args[0]) ? SirenChoice::ON : SirenChoice::OFF;
    return 0;
}
int vehicleHasSiren(ScriptState& state, std::uint64_t key, const Args& args) { return readVehicle(state, key, args, wantsSiren); }

int vehicleLights(ScriptState& state, std::uint64_t key, const Args& args) {
    args.expectCount(0);
    return giveBack(args, lightsForLua(state, lightsOf(*state.world, vehicleToRead(state, key, args))));
}
int vehicleSetLights(ScriptState& state, std::uint64_t key, const Args& args) { return setLights(args, vehicleToChange(state, key, args).lights); }
int vehicleHasLights(ScriptState& state, std::uint64_t key, const Args& args) {
    const World& world = raceFor(state, args.call());
    return giveLights(args, vehicleToRead(state, key, args).lights.lit(switchedOn(world.road_lights.vehicles, world.signals.on)));
}

int vehicleSetEngineSound(ScriptState& state, std::uint64_t key, const Args& args) {
    Vehicle& car = vehicleToChange(state, key, args);
    args.expectCount(1);
    car.signals.is_engine_silent = !toBool(args.call(), "true or false", args[0]);
    return 0;
}

constexpr ThingFunction VEHICLE_FUNCTIONS[] = {
    {"position", readMotion<vehicleToRead, givePosition<Vehicle>>},
    {"setPosition", vehicleSetPosition},
    {"velocity", readMotion<vehicleToRead, giveVelocity<Vehicle>>},
    {"setVelocity", changeMotion<vehicleToChange, changeVelocity<Vehicle>>},
    {"heading", readMotion<vehicleToRead, giveHeading<Vehicle>>},
    {"rotation", readMotion<vehicleToRead, giveRotation<Vehicle>>},
    {"setRotation", changeMotion<vehicleToChange, changeRotation<Vehicle>>},
    {"setHeading", changeMotion<vehicleToChange, changeHeading<Vehicle>>},
    {"spin", readMotion<vehicleToRead, giveSpin<Vehicle>>},
    {"setSpin", changeMotion<vehicleToChange, changeSpin<Vehicle>>},
    {"speed", vehicleSpeed},
    {"distance", vehicleDistance},
    {"model", vehicleModel},
    {"kind", vehicleKind},
    {"isPolice", vehicleIsPolice},
    {"isOncoming", vehicleIsOncoming},
    {"isInRace", vehicleIsInRace},
    {"startChase", vehicleStartChase},
    {"endChase", vehicleEndChase},
    {"isChasing", vehicleIsChasing},
    {"chaseTarget", vehicleChaseTarget},
    {"takeOver", vehicleTakeOver},
    {"giveBack", vehicleGiveBack},
    {"isFree", vehicleIsFree},
    {"setValues", vehicleSetValues},
    {"values", vehicleValues},
    {"setOrders", vehicleSetOrders},
    {"orders", vehicleOrders},
    {"clearOrders", vehicleClearOrders},
    {"drive", vehicleDrive},
    {"follow", vehicleFollow},
    {"chase", vehicleChase},
    {"flee", vehicleFlee},
    {"goTo", vehicleGoTo},
    {"turnRound", vehicleTurnRound},
    {"stop", vehicleStop},
    {"endTask", vehicleEndTask},
    {"task", vehicleTask},
    {"setControls", vehicleSetControls},
    {"honk", vehicleHonk},
    {"isHonking", vehicleIsHonking},
    {"setSiren", vehicleSetSiren},
    {"hasSiren", vehicleHasSiren},
    {"setEngineSound", vehicleSetEngineSound},
    {"setLights", vehicleSetLights},
    {"hasLights", vehicleHasLights},
    {"lights", vehicleLights},
};

// --- race ---

// Each once, in their order in the content, and then those of mods by their own IDs.
std::vector<TextId> modelsOf(const World& world) {
    std::vector<TextId> models;
    for (const VehicleModel& vehicle : world.content.vehicles) {
        if (const TextId* const model = modelOf(world, vehicle.object_kind); model != nullptr && std::ranges::find(models, *model) == models.end()) {
            models.push_back(*model);
        }
    }
    std::ranges::transform(world.content.added_vehicles, std::back_inserter(models), [](const auto& kind) { return kind.id; });
    return models;
}
int raceVehicleModels(ScriptState& state, const Args& args) {
    args.expectCount(0);
    sol::table list = state.sandbox.lua().create_table();
    for (const TextId& model : modelsOf(raceFor(state, args.call()))) {
        list.add(model.text());
    }
    return giveBack(args, list);
}

// Its number for addVehicle(), or -1.
int findVehicleModel(const World& world, const TextId& wanted) {
    const std::vector<VehicleModel>& vehicles = world.content.vehicles;
    const auto found = std::ranges::find_if(vehicles, [&](const VehicleModel& vehicle) {
        const TextId* const model = modelOf(world, vehicle.object_kind);
        return model != nullptr && *model == wanted;
    });
    const std::optional<std::uint32_t> added = world.content.added_vehicles.numberOf(wanted);
    return found != vehicles.end() ? static_cast<int>(found - vehicles.begin()) : added ? static_cast<int>(vehicles.size() + *added) : -1;
}
int toVehicleModel(const World& world, const CallName& call, const TextId& wanted) {
    const int number = findVehicleModel(world, wanted);
    if (number < 0) {
        fail("{}: there is no vehicle '{}', see race.vehicleModels() and content.addVehicle", call.text(), wanted.text());
    }
    return number;
}

// --- content ---

// The same to the last bit on every PC, whatever read the file: in whole centimetres.
float wholeCentimetres(float metres) { return std::round(metres * 100) / 100; }

float volumeOf(const VehicleModel& size) { return size.length * size.width * size.height; }

// Those of the game know their sizes, which are not always those of their models.
void takeSizes(const Options& options, const std::optional<ModelBox>& box, const VehicleModel* own, AddedVehicle& kind) {
    VehicleModel& size = kind.like;
    if (own != nullptr) {
        size.length = own->length;
        size.width = own->width;
        size.height = own->height;
    } else if (box) {
        const float turn = toRadians(kind.front);
        const float along = std::fabs(consoleCos(turn)), across = std::fabs(consoleSin(turn));
        const Vec3f whole = RR_vec3Sub(box->highest, box->lowest);
        size.length = along * whole.x + across * whole.y;
        size.width = across * whole.x + along * whole.y;
        size.height = whole.z;
    }
    for (const auto& [name, metres] : {std::pair{"length", &size.length}, std::pair{"width", &size.width}, std::pair{"height", &size.height}}) {
        if (!box && own == nullptr && !options.has(name)) {
            fail("{} is needed, as nobody knows how large the model is", options.placeOf(name).text());
        }
        *metres = options.number(name, LEAST_VEHICLE_SIZE, MOST_VEHICLE_SIZE, RR_clampF(wholeCentimetres(*metres), LEAST_VEHICLE_SIZE, MOST_VEHICLE_SIZE));
    }
    if (box) {
        kind.foot = {wholeCentimetres((box->lowest.x + box->highest.x) * 0.5f), wholeCentimetres((box->lowest.y + box->highest.y) * 0.5f), wholeCentimetres(box->lowest.z)};
    }
}

// Where the front of a model is that doesn't say so: a vehicle is longer than wide. The hot dog truck and the train engine look backwards.
float usualFront(const TextId& model, const std::optional<ModelBox>& box) {
    if (model == baseId(MODEL_TRUCK_HOT_DOG) || model == baseId(MODEL_TRAIN_ENGINE)) {
        return 180;
    }
    return model.mod() == "base" && box && box->highest.y - box->lowest.y > box->highest.x - box->lowest.x ? 90.0f : 0.0f;
}

int contentAddVehicle(ScriptState& state, const Args& args) {
    Content& content = contentToChange(state, args.call());
    args.expectCount(2);
    const TextId id = readNewId(state, args);
    const Options options(args, 1, {"model", "like", "length", "width", "height", "mass", "front"});
    const auto kindOf = [&](int number) {
        const int own = static_cast<int>(content.vehicles.size());
        return number < own ? AddedVehicle{.model = {}, .like = content.vehicles[static_cast<std::size_t>(number)]} : content.added_vehicles[static_cast<std::uint32_t>(number - own)].value;
    };
    AddedVehicle kind;
    if (options.has("like")) {
        kind = kindOf(toVehicleModel(*state.world, options.placeOf("like"), toId(options.placeOf("like"), "a vehicle's ID", options.get("like"))));
    } else if (!content.vehicles.empty()) {
        kind = kindOf(0);
    }
    Vehicle like;
    like.kind = kind.like.kind;
    like.mass = kind.mass;
    const float mass = tuningOf(like).mass / RR_maxF(volumeOf(kind.like), 1);  // of each cubic metre
    kind.model = toId(options.placeOf("model"), "a model's ID", options.get("model"));
    const std::optional<ModelBox> box = expectModel(state, options.placeOf("model"), kind.model);
    const int own = findVehicleModel(*state.world, kind.model);
    kind.front = options.number("front", -360, 360, usualFront(kind.model, box));
    kind.foot = {};
    takeSizes(options, box, own >= 0 && own < static_cast<int>(content.vehicles.size()) ? &content.vehicles[static_cast<std::size_t>(own)] : nullptr, kind);
    kind.mass = options.number("mass", LEAST_VEHICLE_MASS, MOST_VEHICLE_MASS, RR_clampF(std::round(mass * volumeOf(kind.like)), LEAST_VEHICLE_MASS, MOST_VEHICLE_MASS));
    state.sandbox.useSteps(STEPS_PER_VEHICLE);
    if (!content.added_vehicles.add(id, std::move(kind))) {
        fail("{}: '{}' is there already", args.call().text(), id.text());
    }
    return 0;
}

int raceAddVehicle(ScriptState& state, const Args& args) {
    World& world = raceToChange(state, args.call());
    args.expectCount(1);
    const Options options(args, 0, {"model", "x", "y", "z", "heading", "distance", "oncoming"});
    const int model = toVehicleModel(world, options.placeOf("model"), toId(options.placeOf("model"), "a model's ID", options.get("model")));
    VehicleId id;
    if (options.has("distance")) {
        for (const char* const name : {"x", "y", "z", "heading"}) {
            if (options.has(name)) {
                fail("{}: either `distance` or `{}`, not both", args.call().text(), name);
            }
        }
        const TrackPath* const path = roadPathOf(world);
        if (path == nullptr) {
            fail("{}: this track has no road to drive along", options.placeOf("distance").text());
        }
        const float distance = distInLap(*path, options.number("distance", 0, FARTHEST_ORDER));
        const float way = options.isOn("oncoming") ? -1.0f : 1.0f;
        if (distance > path->path_length) {  // no road is there
            return giveBack(args, sol::lua_nil);
        }
        id = addVehicle(world, *path, model, distance, way);
    } else {
        if (options.has("oncoming")) {
            fail("{} goes with `distance`", options.placeOf("oncoming").text());
        }
        const Vec3f place = {readCoordinate(options, "x"), readCoordinate(options, "y"), options.number("z", -FARTHEST_ORDER, FARTHEST_ORDER, 0)};
        id = addFreeCar(world, model, place, toRadians(options.number("heading", -MOST_DEGREES, MOST_DEGREES, 0)));
    }
    state.sandbox.useSteps(STEPS_PER_VEHICLE);
    return giveBack(args, vehicleForLua(state, id));
}

int raceSetTrafficMindsRiders(ScriptState& state, const Args& args) {
    World& world = raceToChange(state, args.call());
    args.expectCount(1);
    world.rules.traffic_minds_riders = toBool(args.call(), "true or false", args[0]);
    return 0;
}
int raceRemoveVehicle(ScriptState& state, const Args& args) {
    World& world = raceToChange(state, args.call());
    const Aim aim = aimFromLua(state, args.call(), args.only());
    if (aim.kind != AimKind::VEHICLE) {
        fail("{} needs a vehicle, got {}", args.call().text(), describe(args[0]));
    }
    removeVehicle(world, aim.vehicle);
    return 0;
}

// The nearest first.
int raceVehiclesNear(ScriptState& state, const Args& args) {
    const World& world = raceFor(state, args.call());
    args.expectCount(2);
    const Aim aim = aimFromLua(state, args.call(), args[0]);
    const Vec3f middle = placeOf(world, aim);
    const float metres = toMetres(args.call(), args[1]);
    countSearch(state, world);
    std::vector<std::pair<float, VehicleId>> found;
    for (const auto [id, vehicle] : world.vehicles) {
        const float dist_sq = RR_vec3DistanceSq(vehicle.body.pos, middle);
        if (dist_sq <= metres * metres && !(aim.kind == AimKind::VEHICLE && aim.vehicle == id)) {
            found.emplace_back(dist_sq, id);
        }
    }
    std::ranges::stable_sort(found, {}, &std::pair<float, VehicleId>::first);
    sol::table list = state.sandbox.lua().create_table(static_cast<int>(found.size()));
    for (std::size_t i = 0; i < found.size(); i++) {
        list.raw_set(static_cast<int>(i) + 1, vehicleForLua(state, found[i].second));
    }
    return giveBack(args, list);
}

// As rider.nearestPerson.
int riderNearestVehicle(ScriptState& state, const Rider& rider, const Args& args) {
    constexpr float USUAL_AHEAD = 100;
    const World& world = *state.world;
    args.expectAtMost(1);
    float ahead = USUAL_AHEAD;
    if (args.count() == 1) {
        const Options options(args, 0, {"ahead"});
        ahead = options.has("ahead") ? toMetres(options.placeOf("ahead"), options.get("ahead")) : ahead;
    }
    countSearch(state, world);
    SearchAhead search(world, rider, ahead);
    VehicleId nearest;
    for (const auto [id, vehicle] : world.vehicles) {
        if (search.isNearer(RR_vec3ToVec2(vehicle.body.pos))) {
            nearest = id;
        }
    }
    state.sandbox.useSteps(search.lookedUp());
    if (!nearest) {
        return giveBack(args, sol::lua_nil);
    }
    giveBack(args, vehicleForLua(state, nearest));
    giveBack(args, search.ahead());
    giveBack(args, search.toRight());
    return 3;
}

int eventsOnVehicleHit(ScriptState& state, const Args& args) { return addHandler(state, args, RaceEvent::VEHICLE_HIT); }

constexpr RiderFunction VEHICLE_RIDER_FUNCTIONS[] = {
    {"nearestVehicle", nullptr, nullptr, riderNearestVehicle, true},
};

constexpr GameFunction GAME_FUNCTIONS[] = {
    {"race", "vehicles", raceVehicles},
    {"race", "vehiclesNear", raceVehiclesNear},
    {"race", "vehicleModels", raceVehicleModels},
    {"race", "addVehicle", raceAddVehicle},
    {"race", "removeVehicle", raceRemoveVehicle},
    {"race", "setTrafficMindsRiders", raceSetTrafficMindsRiders},
    {"content", "addVehicle", contentAddVehicle},
    {"events", "onVehicleHit", eventsOnVehicleHit},
};

}  // namespace

std::span<const GameFunction> vehicleFunctions() { return GAME_FUNCTIONS; }
std::span<const RiderFunction> vehicleRiderFunctions() { return VEHICLE_RIDER_FUNCTIONS; }

sol::table vehicleHitForLua(ScriptState& state, const VehicleHit& hit) {
    return state.sandbox.lua().create_table_with("kind", enumToText(hit.kind), "vehicle", vehicleForLua(state, hit.vehicle), "rider", riderForLua(state, hit.rider), "other_vehicle",
                                                 vehicleForLua(state, hit.other_vehicle), "strength", hit.strength, "x", hit.place.x, "y", hit.place.y, "z", hit.place.z);
}

sol::object vehicleForLua(ScriptState& state, VehicleId id) {
    return id ? thingForLua(state, state.vehicles, "vehicle", keyOf(id), VEHICLE_FUNCTIONS) : sol::make_object(state.sandbox.lua(), sol::lua_nil);
}
