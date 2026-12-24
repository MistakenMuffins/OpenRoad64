#include "game/world.hpp"

#include <algorithm>

namespace {

constexpr int RIDERS_PER_ROW = 4;
constexpr float ROW_LENGTH = 6;
constexpr float SPACE_ACROSS = 2.5f;

}  // namespace

bool startRace(World& world, const TextId& track) {
    if (world.content.tracks.find(track) == nullptr) {
        return false;
    }
    world.riders.clear();
    world.request.reset();
    world.track = track;
    world.step = 0;
    world.is_running = true;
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
    return world.riders.add(std::move(rider));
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
