#include "shown_vehicles.hpp"

#include <algorithm>
#include <utility>

namespace {

VehiclePlace pathBetween(const ShownVehicle& vehicle, float part) {
    return {RR_vec3Lerp(vehicle.before.place, vehicle.now.place, part), RR_quatSlerp(part, vehicle.before.rotation, vehicle.now.rotation)};
}

const ShownVehicle* findVehicle(std::span<const ShownVehicle> vehicles, VehicleId id) {
    const auto found = std::ranges::find(vehicles, id, &ShownVehicle::id);
    return found != vehicles.end() ? &*found : nullptr;
}

}  // namespace

void updateShownVehicles(std::vector<ShownVehicle>& vehicles, const World& world) {
    const std::vector<ShownVehicle> last = std::exchange(vehicles, {});
    for (const auto [id, vehicle] : world.vehicles) {
        ShownVehicle& shown = vehicles.emplace_back();
        shown.id = id;
        shown.object_kind = vehicle.object_kind;
        shown.now = {vehicle.body.pos, vehicle.body.quat};
        shown.before = shown.now;
        shown.color = vehicle.obj[0].color;
        const ShownVehicle* const known = findVehicle(last, id);
        if (known != nullptr && RR_vec3Distance(known->now.place, shown.now.place) <= FASTEST_SHOWN * world.rules.stepSeconds()) {
            shown.before = known->now;
            shown.catch_up = known->catch_up;
            shown.gap = known->gap;
            shown.catch_up.nextStep();
        }
    }
}

void redoShownVehicles(std::vector<ShownVehicle>& vehicles, std::span<const ShownVehicle> vehicles_before, const World& world, float part) {
    const std::vector<ShownVehicle> replaced = std::exchange(vehicles, {vehicles_before.begin(), vehicles_before.end()});
    updateShownVehicles(vehicles, world);
    for (ShownVehicle& vehicle : vehicles) {
        if (const ShownVehicle* const last = findVehicle(replaced, vehicle.id)) {
            const VehiclePlace shown = placeBetween(*last, part);
            const VehiclePlace path = pathBetween(vehicle, part);
            vehicle.gap.place = RR_vec3Sub(shown.place, path.place);
            vehicle.gap.rotation = RR_quatMul(shown.rotation, {-path.rotation.x, -path.rotation.y, -path.rotation.z, path.rotation.w});
            vehicle.catch_up.begin = part;
        }
    }
}

VehiclePlace placeBetween(const ShownVehicle& vehicle, float part) {
    VehiclePlace shown = pathBetween(vehicle, part);
    if (const float left = vehicle.catch_up.left(part); left > 0) {
        shown.place = RR_vec3Add(shown.place, RR_vec3Scale(vehicle.gap.place, left));
        shown.rotation = RR_quatMul(RR_quatSlerp(left, Quat{}, vehicle.gap.rotation), shown.rotation);
    }
    return shown;
}
