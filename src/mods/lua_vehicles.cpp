#include "mods/lua_vehicles.hpp"

#include "game/cars/free_cars.hpp"
#include "game/traffic/traffic.hpp"
#include "mods/lua_things.hpp"

namespace {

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

int vehiclePosition(ScriptState& state, std::uint64_t key, const Args& args) {
    args.expectCount(0);
    const Vec3f& place = vehicleOf(raceFor(state, args.call()), key, args).body.pos;
    giveBack(args, place.x);
    giveBack(args, place.y);
    giveBack(args, place.z);
    return 3;
}
int vehicleSpeed(ScriptState& state, std::uint64_t key, const Args& args) {
    return readVehicle(state, key, args, [](const Vehicle& vehicle) { return vehicle.body.speed; });
}
int vehicleDistance(ScriptState& state, std::uint64_t key, const Args& args) {
    return readVehicle(state, key, args, [](const Vehicle& vehicle) { return vehicle.dist; });
}
int vehicleModel(ScriptState& state, std::uint64_t key, const Args& args) {
    args.expectCount(0);
    const World& world = raceFor(state, args.call());
    const auto kind = static_cast<std::size_t>(vehicleOf(world, key, args).object_kind);
    const bool has_name = world.content.things && kind < world.content.things->placed_models.size() && !world.content.things->placed_models[kind].empty();
    return has_name ? giveBack(args, world.content.things->placed_models[kind].text()) : giveBack(args, sol::lua_nil);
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
int vehicleTakeOver(ScriptState& state, std::uint64_t key, const Args& args) {
    args.expectCount(0);
    takeOver(*state.world, vehicleToChange(state, key, args));
    return 0;
}
int vehicleGiveBack(ScriptState& state, std::uint64_t key, const Args& args) {
    args.expectCount(0);
    giveBack(*state.world, vehicleToChange(state, key, args));
    return 0;
}
int vehicleIsFree(ScriptState& state, std::uint64_t key, const Args& args) {
    return readVehicle(state, key, args, [](const Vehicle& vehicle) { return vehicle.is_free; });
}

constexpr ThingFunction VEHICLE_FUNCTIONS[] = {
    {"position", vehiclePosition},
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
};

constexpr GameFunction GAME_FUNCTIONS[] = {
    {"race", "vehicles", raceVehicles},
};

}  // namespace

std::span<const GameFunction> vehicleFunctions() { return GAME_FUNCTIONS; }

sol::object vehicleForLua(ScriptState& state, VehicleId id) {
    return id ? thingForLua(state, state.vehicles, "vehicle", keyOf(id), VEHICLE_FUNCTIONS) : sol::make_object(state.sandbox.lua(), sol::lua_nil);
}
