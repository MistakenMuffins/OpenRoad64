#include "game/things/placed_lights.hpp"

#include <algorithm>
#include <numbers>

#include "game/things/seats.hpp"

namespace {

std::vector<PlacedLight> placed(const std::vector<ObjectLight>& lights, const Vec3f& place, const Quat& rotation, const Vec3f& scale, LightKinds on) {
    std::vector<PlacedLight> all;
    all.reserve(lights.size());
    for (const ObjectLight& light : lights) {
        const Vec3f in_model = {light.position.x * scale.x, light.position.y * scale.y, light.position.z * scale.z};
        const bool has_way = light.kind != LightKind::GLOW && light.kind != LightKind::BLINKER;
        all.push_back({light, RR_vec3Add(place, RR_quatRotate(rotation, in_model)), has_way ? RR_quatRotate(rotation, directionOf(light)) : Vec3f{}, (on & lightBit(light.kind)) != 0});
    }
    return all;
}

}  // namespace

const std::vector<ObjectLight>& lightsOfModel(const Content& content, const TextId& id) {
    static const std::vector<ObjectLight> s_none;
    for (const ObjectLights* const lights : {&content.object_lights, content.model_lights.get(), &content.file_lights}) {
        if (lights == nullptr) {
            continue;
        }
        if (const auto found = lights->find(id); found != lights->end()) {
            return found->second;
        }
    }
    return s_none;
}

std::vector<PlacedLight> lightsOf(const World& world, const Rider& rider) {
    if (!isOutside(rider)) {
        return {};
    }
    const Content& content = world.content;
    const BikeKind* const kind = content.bikes.find(rider.bike);
    const bool looks_like_another = kind != nullptr && !kind->looks_like.empty() && !content.object_lights.contains(rider.bike);
    const Bike& bike = rider.machine;
    return placed(lightsOfModel(content, looks_like_another ? kind->looks_like : rider.bike), bike.draw_rear_pos, bike.body.quat, {1, 1, 1}, rider.lights.lit(switchedOn(rider.has_lights, world.signals.on)));
}

// The place of a vehicle is on the ground in its middle, and it drives to where its own x axis shows.
std::vector<PlacedLight> lightsOf(const World& world, const Vehicle& vehicle) {
    const Content& content = world.content;
    const bool is_added = vehicle.added >= 0 && vehicle.added < static_cast<int>(content.added_vehicles.size());
    const AddedVehicle* const added = is_added ? &content.added_vehicles[static_cast<std::uint32_t>(vehicle.added)].value : nullptr;
    if (added == nullptr && !content.things) {
        return {};
    }
    const TextId& model = added != nullptr ? added->model : content.things->placed_models[static_cast<std::size_t>(vehicle.object_kind)];
    float front = 0;
    if (added != nullptr) {
        front = added->front;
    } else if (content.vehicle_fronts) {
        const auto found = content.vehicle_fronts->find(model);
        front = found != content.vehicle_fronts->end() ? found->second : 0;
    }
    const Quat rotation = RR_quatMul(vehicle.body.quat, RR_quatFromAxisAngle({0, 0, 1}, -front * std::numbers::pi_v<float> / 180));
    const Vec3f place = added != nullptr ? RR_vec3Sub(vehicle.body.pos, RR_quatRotate(rotation, added->foot)) : vehicle.body.pos;
    return placed(lightsOfModel(content, model), place, rotation, {1, 1, 1}, vehicle.lights.lit(switchedOn(world.road_lights.vehicles, world.signals.on)));
}

std::vector<PlacedLight> lightsOf(const World& world, const MovingObject& object) {
    if (!world.content.things || object.isInPieces()) {
        return {};
    }
    const TextId& model = world.content.things->placed_models[static_cast<std::size_t>(object.kind)];
    return placed(lightsOfModel(world.content, model), object.pos, object.turn, {object.scale, object.scale, object.scale}, object.lights.lit(switchedOn(world.road_lights.street_lamps, world.signals.on)));
}

RoadThing roadThing(const World& world, std::uint32_t number) {
    const RoadThings& things = *world.content.things;
    if (number < things.standing.size()) {
        const StandingThing& thing = things.standing[number];
        return {&thing.model, thing.position, thing.rotation, thing.scale};
    }
    const PlacedObject& object = world.placed_objects[number - things.standing.size()];
    return {&things.placed_models[static_cast<std::size_t>(object.kind)], object.position, object.rotation};
}

std::vector<PlacedLight> lightsOf(const World& world, std::uint32_t number, const RoadThing& thing) {
    return placed(lightsOfModel(world.content, *thing.model), thing.position, thing.rotation, thing.scale, world.signals.rulesOf(number).lit(switchedOn(world.road_lights.street_lamps, world.signals.on)));
}

float farthestLight(const Content& content) {
    float farthest = 0;
    for (const ObjectLights* const all : {&content.object_lights, content.model_lights.get(), &content.file_lights}) {
        if (all != nullptr) {
            for (const auto& [id, lights] : *all) {
                std::ranges::for_each(lights, [&](const ObjectLight& light) { farthest = std::max(farthest, RR_vec3Length(light.position)); });
            }
        }
    }
    return farthest;
}
