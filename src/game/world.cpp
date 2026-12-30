#include "game/world.hpp"

#include <algorithm>

#include "game/race/rules.hpp"
#include "game/race/track_path.hpp"

namespace {

// The start, the finish and the signs at side roads, which stand on the track and can be hit. The numbers are the
// original's ROAD_OBJECT_ ones, which are those of WorldMap::object_kinds.
void placeSigns(World& world, const TrackPath& path) {
    const auto kind_of = [](SignKind sign) { return sign == SignKind::START ? 0xC3 : sign == SignKind::FINISH ? 0xC2 : 0xBB; };
    for (const TrackSign& sign : path.signs) {
        if (modeRules(world).roams && sign.kind != SignKind::START) {
            continue;  // no road is closed, and there is no finish
        }
        world.placed_objects.push_back({kind_of(sign.kind), sign.position, sign.rotation});
    }
}

}  // namespace

bool startRace(World& world, const TextId& track) {
    const TrackKind* const kind = world.content.tracks.find(track);
    if (kind == nullptr) {
        return false;
    }
    world.riders.clear();
    world.vehicles.clear();
    world.people.clear();
    world.race = {};
    world.request.reset();
    world.track = track;
    world.sky = {.weather = world.rules.weather, .sun_height = world.rules.sun_height, .day_minutes = world.rules.day_minutes,
                 .weather_minutes = world.rules.weather_minutes, .weather_seed = world.rules.weather_seed};
    world.step = 0;
    world.phase_seconds = 0;
    world.phase_steps = 0;
    world.time_speed = 1;
    world.is_running = true;
    world.placed_objects.clear();
    world.objects.clear();
    world.taken_things.clear();
    world.script_zones = {};
    world.signals = {};
    world.cues = {};
    if (kind->path) {
        placeSigns(world, *kind->path);
    }
    return true;
}

RiderId addRider(World& world, const std::string& name, const TextId& bike, RiderControl control) {
    if (world.content.bikes.find(bike) == nullptr) {
        return {};
    }
    Rider rider;
    rider.name = name;
    rider.bike = bike;
    rider.control = control;
    attachUsual(world, rider);
    const RiderId id = world.riders.add(std::move(rider));
    Rider& added = *world.riders.find(id);
    added.machine.racer = id;
    added.body.racer = id;
    return id;
}

float healthOf(const Rider& rider) {
    const Bike& bike = rider.machine;
    return bike.max_health > 0 ? std::clamp(bike.health * 100 / bike.max_health, 0.0f, 100.0f) : 100;
}

void setHealth(Rider& rider, float health) {
    rider.machine.health = std::clamp(health, 0.0f, 100.0f) * rider.machine.max_health / 100;
}

void addDamage(Rider& rider, float amount) { setHealth(rider, healthOf(rider) - amount); }

bool applyRaceRequest(World& world) {
    if (!world.request) {
        return false;
    }
    const RaceRequest request = *world.request;
    world.request.reset();
    if (request.change_to) {
        return startRace(world, *request.change_to);
    }
    world.riders.clear();
    world.is_running = false;
    return true;
}
