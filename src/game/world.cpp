#include "game/world.hpp"

#include <algorithm>

#include "game/race/track_path.hpp"

namespace {

constexpr int RIDERS_PER_ROW = 4;
constexpr float ROW_LENGTH = 6;
constexpr float SPACE_ACROSS = 2.5f;

// The start, the finish and the signs at side roads, which stand on the track and can be hit. The numbers are the
// original's ROAD_OBJECT_ ones, which are those of WorldMap::object_kinds.
void placeSigns(World& world, const TrackPath& path) {
    const auto kind_of = [](SignKind sign) { return sign == SignKind::START ? 0xC3 : sign == SignKind::FINISH ? 0xC2 : 0xBB; };
    for (const TrackSign& sign : path.signs) {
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
    world.race = {};
    world.request.reset();
    world.track = track;
    world.step = 0;
    world.phase_seconds = 0;
    world.phase_steps = 0;
    world.is_running = true;
    world.placed_objects.clear();
    if (kind->path) {
        placeSigns(world, *kind->path);
    }
    return true;
}

RiderId addRider(World& world, const std::string& name, const TextId& bike, RiderControl control) {
    if (world.content.bikes.find(bike) == nullptr) {
        return {};
    }
    const auto place_on_grid = static_cast<int>(world.riders.size());
    Rider rider;
    rider.name = name;
    rider.bike = bike;
    rider.control = control;
    rider.motion.position.x = (static_cast<float>(place_on_grid % RIDERS_PER_ROW) - (RIDERS_PER_ROW - 1) / 2.0f) * SPACE_ACROSS;
    rider.motion.position.y = static_cast<float>(place_on_grid / RIDERS_PER_ROW) * -ROW_LENGTH;
    const RiderId id = world.riders.add(std::move(rider));
    Rider& added = *world.riders.find(id);
    added.machine.racer = id;
    added.body.racer = id;
    return id;
}

void addDamage(Rider& rider, float amount) {
    setHealth(rider, rider.health - amount);
}

void setHealth(Rider& rider, float health) {
    rider.health = std::clamp(health, 0.0f, 100.0f);
}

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
