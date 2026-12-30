#include "object_lights.hpp"

#include <algorithm>
#include <cmath>
#include <iterator>
#include <optional>

#include "assets/asset_names.hpp"
#include "assets/model_places.hpp"
#include "blinkers.hpp"
#include "game/core/angles.hpp"
#include "game/core/quat.hpp"

namespace {

constexpr Rgba HEAD_COLOR = {1, 0xF0 / 255.0f, 0xC8 / 255.0f, 1};
constexpr Rgba TAIL_COLOR = {1, 0x1C / 255.0f, 0x14 / 255.0f, 1};
constexpr Rgba STREET_COLOR = {1, 0xB4 / 255.0f, 0x5A / 255.0f, 1};
constexpr Rgba LANTERN_COLOR = {1, 0xE6 / 255.0f, 0xB4 / 255.0f, 1};
constexpr Rgba SIGNAL_RED = {1, 0x24 / 255.0f, 0x14 / 255.0f, 1};
constexpr Rgba SIGNAL_AMBER = {1, 0x94 / 255.0f, 0x20 / 255.0f, 1};
constexpr Rgba SIGNAL_GREEN = {0x34 / 255.0f, 1, 0x78 / 255.0f, 1};

using enum LightKind;

// Marked by hand on pictures of each model, for our Atmos mod. In a unit of its own, of which the model is `length` long.
struct VehicleLights {
    int models[4];  // the same car in other colours; -1: no more
    float length;
    ObjectLight lights[6];  // at 0 0 0: no more
};
constexpr VehicleLights VEHICLE_LIGHTS[] = {
    {{MODEL_CAR_WAGON, MODEL_CAR_WAGON_2, MODEL_CAR_WAGON_GREEN, MODEL_CAR_WAGON_TURQUOISE},
     57,
     {{HEAD, {26.6f, 8.03f, 8.47f}}, {HEAD, {26.61f, -8.44f, 8.24f}}, {TAIL, {-28.14f, 9.76f, 9.82f}}, {TAIL, {-28.11f, -9.81f, 9.77f}}}},
    {{MODEL_CAR_GOLF, MODEL_CAR_GOLF_TEAL, MODEL_CAR_GOLF_BLUE, -1},
     44,
     {{HEAD, {22.35f, 7.42f, 8.79f}}, {HEAD, {22.4f, -7.16f, 8.64f}}, {TAIL, {-19.57f, -8.53f, 9.66f}}, {TAIL, {-19.62f, 8.39f, 9.51f}}}},
    {{MODEL_CAR_BEETLE, -1, -1, -1},
     45,
     {{HEAD, {21.16f, -7.06f, 7.5f}}, {HEAD, {21.2f, 6.83f, 7.39f}}, {TAIL, {-19.3f, -7.81f, 9.3f}}, {TAIL, {-19.34f, 8.01f, 8.99f}}}},
    {{MODEL_CAR_TAXI, -1, -1, -1},
     60,
     {{HEAD, {28.05f, -5.78f, 9.3f}}, {HEAD, {28.21f, 4.32f, 9.24f}}, {TAIL, {-28.67f, -6.56f, 10.2f}}, {TAIL, {-28.74f, 6.3f, 9.97f}}}},
    {{MODEL_CAR_RANGER, MODEL_CAR_RANGER_BLUE, MODEL_CAR_RANGER_RED, -1},
     61,
     {{HEAD, {29.77f, -8.23f, 10.69f}}, {HEAD, {29.78f, 8.36f, 10.47f}}, {TAIL, {-30.05f, -12.39f, 12.78f}}, {TAIL, {-30.1f, 11.81f, 12.66f}}}},
    {{MODEL_CAR_MUSTANG, MODEL_CAR_MUSTANG_PURPLE, MODEL_CAR_MUSTANG_BLUE, -1},
     56,
     {{HEAD, {27.99f, 7.87f, 8.77f}}, {HEAD, {27.95f, -8.72f, 8.6f}}, {TAIL, {-24.22f, -9.19f, 9.83f}}, {TAIL, {-24, 10.29f, 9.78f}}}},
    {{MODEL_CAR_ECLIPSE, MODEL_CAR_ECLIPSE_GREEN, MODEL_CAR_ECLIPSE_PURPLE, -1},
     51,
     {{HEAD, {24.79f, 8.96f, 8.05f}}, {HEAD, {24.93f, -8.55f, 7.73f}}, {TAIL, {-22.08f, 7.78f, 10.49f}}, {TAIL, {-22.05f, -7.85f, 10.5f}}}},
    {{MODEL_CAR_RAM, MODEL_CAR_RAM_RED, MODEL_CAR_RAM_DARK_RED, -1},
     62,
     {{HEAD, {30.19f, -10.08f, 11.51f}}, {HEAD, {30.21f, 9.75f, 11.33f}}, {TAIL, {-31, 11.39f, 12.76f}}, {TAIL, {-31, -11.03f, 12.56f}}}},
    {{MODEL_CAR_CRX, MODEL_CAR_CRX_RED, MODEL_CAR_CRX_GREEN, -1},
     47,
     {{HEAD, {23.17f, 7.05f, 7.58f}}, {HEAD, {23.19f, -7.1f, 7.52f}}, {TAIL, {-23, -6.42f, 9.54f}}, {TAIL, {-23, 6.34f, 9.43f}}}},
    {{MODEL_CAR_CORVETTE, -1, -1, -1},
     57,
     {{HEAD, {24.4f, 8.47f, 8.44f}}, {HEAD, {24.6f, -8.74f, 8.35f}}, {TAIL, {-25.75f, -6.69f, 9.48f}}, {TAIL, {-25.56f, -8.9f, 9.36f}}, {TAIL, {-25.76f, 7.85f, 9.29f}}}},
    {{MODEL_CAR_POLICE, -1, -1, -1},
     60,
     {{HEAD, {28.74f, 7.92f, 7.7f}}, {HEAD, {28.78f, -8.43f, 7.54f}}, {TAIL, {-29.13f, 4.16f, 8.94f}}, {TAIL, {-29.13f, -4.31f, 8.69f}}, {TAIL, {-28.72f, -8.63f, 8.56f}}, {TAIL, {-28.75f, 8.48f, 8.52f}}}},
    {{MODEL_CAR_BLAZER, MODEL_CAR_BLAZER_BROWN, MODEL_CAR_BLAZER_RED, -1},
     58,
     {{HEAD, {28.74f, 7.92f, 10.16f}}, {HEAD, {28.77f, -7.86f, 9.98f}}, {TAIL, {-27.1f, 12.69f, 12.94f}}, {TAIL, {-27.1f, -12.7f, 12.57f}}}},
    {{MODEL_CAR_BMW, MODEL_CAR_BMW_BLUE, MODEL_CAR_BMW_RED, MODEL_CAR_BMW_DARK_BLUE},
     53,
     {{HEAD, {25.69f, -5.83f, 6.49f}}, {HEAD, {25.64f, 5.93f, 6.49f}}, {TAIL, {-24.89f, -8.76f, 7.64f}}, {TAIL, {-24.95f, 8.57f, 7.61f}}}},
    {{MODEL_TRUCK_CONTAINER_DARK, MODEL_TRUCK_CONTAINER_LIGHT, -1, -1},
     159,
     {{HEAD, {78.46f, 9.48f, 10.55f}}, {HEAD, {78.46f, -9.63f, 10.46f}}, {TAIL, {-78, 4.58f, 9.36f}}, {TAIL, {-78, -4.11f, 9.27f}}}},
    {{MODEL_TRUCK_LOGS, -1, -1, -1},
     161,
     {{HEAD, {78.33f, -10.3f, 10.74f}}, {HEAD, {78.42f, 9.56f, 10.75f}}, {TAIL, {-78, 4.2f, 9.23f}}, {TAIL, {-78, -4.04f, 9.27f}}}},
    {{MODEL_CAR_ACCENT, MODEL_CAR_ACCENT_GOLD, MODEL_CAR_ACCENT_PURPLE, MODEL_CAR_ACCENT_RED},
     58,
     {{HEAD, {28.24f, 7.34f, 10.09f}}, {HEAD, {28.24f, -7.6f, 9.96f}}, {TAIL, {-27.17f, 10.49f, 11.48f}}, {TAIL, {-27.19f, -10.24f, 11.45f}}}},
    {{MODEL_AMBULANCE, -1, -1, -1},
     70,
     {{HEAD, {35.79f, -10.95f, 11.59f}}, {HEAD, {35.74f, 11.05f, 11.35f}}, {TAIL, {-34, -11.05f, 14.74f}}, {TAIL, {-34, 10.55f, 14.64f}}}},
    {{MODEL_DUMP_TRUCK_2, MODEL_DUMP_TRUCK, -1, -1},
     123,
     {{HEAD, {59.28f, 18.21f, 23.1f}}, {HEAD, {59.28f, -18.96f, 22.97f}}, {TAIL, {-63, 13.99f, 21.52f}}, {TAIL, {-63, 18.87f, 21.34f}}, {TAIL, {-63, -13.35f, 21.3f}}, {TAIL, {-63, -18.52f, 21.25f}}}},
    {{MODEL_TRUCK_HOT_DOG, -1, -1, -1},
     58,
     {{HEAD, {29, 9.5f, 13.7f}}, {HEAD, {29, -9.5f, 13.7f}}, {TAIL, {-29, 12.5f, 8}}, {TAIL, {-29, -12.5f, 8}}}},
    {{MODEL_CAR_EAGLE, -1, -1, -1},
     45,
     {{HEAD, {21.76f, -6.4f, 7.93f}}, {HEAD, {21.76f, 6.34f, 7.93f}}, {TAIL, {-21.32f, 7.98f, 8.69f}}, {TAIL, {-21.32f, -7.81f, 8.7f}}}},
    {{MODEL_CAR_AEROSTAR, -1, -1, -1},
     52,
     {{HEAD, {25.19f, 9.9f, 7.8f}}, {HEAD, {25.2f, -9.85f, 7.71f}}, {TAIL, {-23.62f, -0.09f, 20.45f}}, {TAIL, {-25.13f, -10.53f, 10.99f}}, {TAIL, {-25.14f, 10.53f, 10.83f}}}},
};

// In the middle of their lamps, in metres.
constexpr std::pair<ModelNumber, ObjectLight> STREET_LAMPS[] = {
    {MODEL_STREET_LAMP, {LANTERN, {0, 0.017f, 4.711f}}},
    {MODEL_STREET_LAMP_BANNER_1, {LANTERN, {0, 0.017f, 4.611f}}},
    {MODEL_STREET_LAMP_DOUBLE, {LANTERN, {0, 0.017f, 4.906f}}},
    {MODEL_STREET_LAMP_GLOBE, {LANTERN, {-0.012f, -0.027f, 3.8f}}},
    {MODEL_STREET_LAMP_BANNER_2, {LANTERN, {0, 0.017f, 4.611f}}},
    {MODEL_STREET_LAMP_SHADE, {LANTERN, {0, 0, 4.514f}}},
    {MODEL_STREET_LAMP_CHINATOWN, {LANTERN, {0, 0, 4.7f}}},
    {MODEL_STREET_LAMP_ARM_1, {STREET, {4.013f, 0.024f, 8.922f}}},
    {MODEL_STREET_LAMP_ARM_2, {STREET, {6.770f, 0.013f, 9.174f}}},
    {MODEL_STREET_LAMP_ARM_3, {STREET, {6.267f, -0.017f, 8.900f}}},
};

// Lamps that shine to both sides, along the model's y axis or its x axis. Off until a mod switches them on.
struct SignalLamp {
    ModelNumber model;
    LightKind kind;
    Vec3f middle;      // between its two sides
    float half_depth;  // from there to each lamp
    float glow = 1;
    bool is_along_x = false;
};
constexpr float BOARD = 5.3f;  // the height of its middle
constexpr SignalLamp SIGNAL_LAMPS[] = {
    {MODEL_TRAFFIC_LIGHT_ARM, RED, {6.05f, 0.05f, 8.267f}, 0.38f},
    {MODEL_TRAFFIC_LIGHT_ARM, AMBER, {6.05f, 0.05f, 7.6f}, 0.38f},
    {MODEL_TRAFFIC_LIGHT_ARM, GREEN, {6.05f, 0.05f, 6.933f}, 0.38f},
    {MODEL_TRAFFIC_LIGHT_ARM_DOUBLE, RED, {9.65f, 0.15f, 8.267f}, 0.38f},
    {MODEL_TRAFFIC_LIGHT_ARM_DOUBLE, AMBER, {9.65f, 0.15f, 7.6f}, 0.38f},
    {MODEL_TRAFFIC_LIGHT_ARM_DOUBLE, GREEN, {9.65f, 0.15f, 6.933f}, 0.38f},
    {MODEL_TRAFFIC_LIGHT_ARM_DOUBLE, RED, {6, 0.15f, 8.667f}, 0.38f},
    {MODEL_TRAFFIC_LIGHT_ARM_DOUBLE, AMBER, {6, 0.15f, 8}, 0.38f},
    {MODEL_TRAFFIC_LIGHT_ARM_DOUBLE, GREEN, {6, 0.15f, 7.333f}, 0.38f},
    {MODEL_TRAFFIC_LIGHT_POLE, RED, {0.05f, 0, 5.717f}, 0.33f},
    {MODEL_TRAFFIC_LIGHT_POLE, AMBER, {0.05f, 0, 5.15f}, 0.33f},
    {MODEL_TRAFFIC_LIGHT_POLE, GREEN, {0.05f, 0, 4.583f}, 0.33f},
    {MODEL_RAILROAD_CROSSING, CROSSING_LEFT, {-0.433f, 0.054f, 2.6f}, 0.03f},
    {MODEL_RAILROAD_CROSSING, CROSSING_RIGHT, {0.433f, -0.054f, 2.6f}, 0.03f},
    {MODEL_BARRICADE_ORANGE_LAMP, WARNING, {-0.23f, 0, 1.42f}, 0.03f},
    // The corners of the arrow on the board.
    {MODEL_TRAFFIC_SIGN_TRAILER, ARROW, {-0.05f, 0.9f, BOARD}, 0.28f, 1.5f, true},
    {MODEL_TRAFFIC_SIGN_TRAILER, ARROW, {-0.05f, 1.5f, BOARD + 0.8f}, 0.28f, 1.5f, true},
    {MODEL_TRAFFIC_SIGN_TRAILER, ARROW, {-0.05f, 1.5f, BOARD - 0.8f}, 0.28f, 1.5f, true},
    {MODEL_TRAFFIC_SIGN_TRAILER, ARROW, {-0.05f, 2.05f, BOARD + 1.4f}, 0.28f, 1.5f, true},
    {MODEL_TRAFFIC_SIGN_TRAILER, ARROW, {-0.05f, 2.05f, BOARD - 1.4f}, 0.28f, 1.5f, true},
};

Vec3f turnLeft(const Vec3f& vector, float degrees) {
    const float angle = degrees * PI / 180;
    return {vector.x * std::cos(angle) - vector.y * std::sin(angle), vector.x * std::sin(angle) + vector.y * std::cos(angle), vector.z};
}

const VehicleLights* findVehicle(const TextId& id) {
    const auto is_it = [&id](const VehicleLights& vehicle) {
        return std::ranges::any_of(vehicle.models, [&](int number) { return number >= 0 && baseId(static_cast<ModelNumber>(number)) == id; });
    };
    const auto* const found = std::ranges::find_if(VEHICLE_LIGHTS, is_it);
    return found != std::end(VEHICLE_LIGHTS) ? found : nullptr;
}

// How far a lamp is above the ground at the place that it shines at. Nothing: it shines past the ground's end.
std::optional<float> heightOverLitGround(const Ground& ground, const Vec3d& lamp, const Vec3f& direction) {
    constexpr int TIMES = 3;  // on a slope each one comes closer
    float along = 0, height = 0;
    for (int i = 0; i < TIMES; i++) {
        GroundPoint point;
        point.x = (static_cast<float>(lamp.x) + direction.x * along) * GROUND_UNITS_PER_METRE;
        point.y = (static_cast<float>(lamp.y) + direction.y * along) * GROUND_UNITS_PER_METRE;
        point.z = static_cast<float>(lamp.z) * GROUND_UNITS_PER_METRE;
        RR_objInit(point);
        if (!RR_objUpdateGround(ground, point)) {
            return std::nullopt;
        }
        height = static_cast<float>(lamp.z) - point.z / GROUND_UNITS_PER_METRE;
        along = height / -direction.z;
    }
    return height;
}

}  // namespace

// A vehicle is longer than wide. Most models have their length along x, but the dump truck that is parked has it along y, and
// the hot dog truck looks backwards: the original never lets it drive.
float frontOf(const TextId& id, const Model& model) {
    if (model.front) {
        return *model.front;
    }
    if (id == baseId(MODEL_TRUCK_HOT_DOG)) {
        return 180;
    }
    const bool is_sideways = model.highest.y - model.lowest.y > model.highest.x - model.lowest.x;
    return findVehicle(id) != nullptr && is_sideways ? 90.0f : 0.0f;
}

namespace {

std::vector<ObjectLight> usualLamps(const TextId& id, const Model& model) {
    std::vector<ObjectLight> lights;
    if (const VehicleLights* const vehicle = findVehicle(id)) {
        const float front = frontOf(id, model);
        const float scale = std::max(model.highest.x - model.lowest.x, model.highest.y - model.lowest.y) / vehicle->length;
        for (const ObjectLight& light : vehicle->lights) {
            if (light.position.x != 0) {
                lights.push_back({light.kind, turnLeft(RR_vec3Scale(light.position, scale), front), 1, front});
            }
        }
        return lights;
    }
    for (const SignalLamp& lamp : SIGNAL_LAMPS) {
        if (baseId(lamp.model) == id) {
            const float turn = lamp.is_along_x ? 0.0f : 90.0f;
            const Vec3f to_side = turnLeft({lamp.half_depth, 0, 0}, turn);
            lights.push_back({lamp.kind, RR_vec3Add(lamp.middle, to_side), lamp.glow, turn});
            lights.push_back({lamp.kind, RR_vec3Sub(lamp.middle, to_side), lamp.glow, turn - 180});
        }
    }
    if (!lights.empty()) {
        return lights;
    }
    for (const auto& [number, light] : STREET_LAMPS) {
        if (baseId(number) == id) {
            return {light};
        }
    }
    const std::vector<ModelPlace> places = placesOf(id, model);
    for (const auto& [name, kind] : {std::pair("front", HEAD), std::pair("plate", TAIL)}) {
        if (const ModelPlace* const place = findPlace(places, name)) {
            lights.push_back({.kind = kind, .position = placeAtRest(model.levels.front(), place->bone, place->position), .halo = usualHalo(kind, 1, isBikeModel(id))});
        }
    }
    return lights;
}

}  // namespace

std::vector<ObjectLight> usualLights(const TextId& id, const Model& model, const ContentList<Texture>& textures) {
    if (model.levels.empty() || !model.lights.empty()) {
        return model.lights;  // those of a mod's file
    }
    std::vector<ObjectLight> lights = usualLamps(id, model);
    std::ranges::transform(findBlinkers(model, textures), std::back_inserter(lights), &Blinker::light);
    lights.resize(std::min(lights.size(), MOST_OBJECT_LIGHTS));
    return lights;
}

const std::vector<ObjectLight>* findLights(const TextId& id, const ObjectLights& from_mods, const ObjectLights& from_files) {
    for (const ObjectLights* const lights : {&from_mods, &from_files}) {
        if (const auto found = lights->find(id); found != lights->end()) {
            return &found->second;
        }
    }
    return nullptr;
}

// How large the usual halo of each kind is. Those of vehicles are small, or a column of them would hide a police car's blinkers.
constexpr float SMALL_HALO = 0.45f, STREET_HALO = 1.7f, SIGNAL_HALO = 1.6f, BLINKER_HALO = 0.75f;

Light lightOf(const ObjectLight& light, const LitThing& thing, float strength, bool brakes) {
    const auto toWorld = [&](const Vec3f& way) { return RR_quatRotate(thing.rotation, turnLeft(way, light.turn)); };
    const Vec3f& scale = thing.scale;
    const Vec3f from_thing = RR_quatRotate(thing.rotation, {light.position.x * scale.x, light.position.y * scale.y, light.position.z * scale.z});
    Light shown;
    shown.position = {thing.place.x + from_thing.x, thing.place.y + from_thing.y, thing.place.z + from_thing.z};
    const Vec3f ahead = toWorld({light.kind == TAIL ? -1.0f : 1.0f, 0, 0});
    shown.pool_along = ahead;
    float above_floor = (light.position.z - thing.floor) * scale.z;
    shown.halo = light.halo;
    shown.halo_strength = strength * (2 - strength);  // at dusk one sees it sooner than what the lamp lights
    switch (light.kind) {
        case HEAD:
            shown.direction = toWorld({0.9703f, 0, -0.2419f});  // 14 degrees down, so that the beam ends on the road
            shown.color = HEAD_COLOR;
            shown.brightness = 1.2f * strength;
            shown.reach = 45;
            shown.angle = 24;
            shown.beam_length = 3;
            shown.beam = 0.18f * strength;
            shown.glow = 0.3f;
            shown.halo *= SMALL_HALO;
            shown.pool = {.ahead = 3.5f, .half_width = 2.4f, .half_length = 3.5f, .strength = 0x68 / 255.0f * strength};
            break;
        case TAIL:
            shown.direction = toWorld({-0.8660f, 0, -0.5f});  // 30 degrees down
            shown.color = TAIL_COLOR;
            shown.brightness = (brakes ? 1.3f : 0.7f) * strength;
            shown.reach = brakes ? 8.0f : 5.5f;
            shown.angle = 55;
            shown.glow = brakes ? 0.3f : 0.2f;
            shown.halo *= SMALL_HALO;
            shown.halo_strength *= brakes ? 0.8f : 0.5f;
            shown.pool = brakes ? LightPool{.ahead = 2.2f, .half_width = 1.7f, .half_length = 2.2f, .strength = 0xB0 / 255.0f * strength}
                                : LightPool{.ahead = 1.6f, .half_width = 1.2f, .half_length = 1.6f, .strength = 0x5C / 255.0f * strength};
            break;
        case STREET:
        case LANTERN: {
            const bool is_street = light.kind == STREET;
            const float height = std::clamp(above_floor, 1.0f, 12.0f);  // the beam ends at the ground
            shown.direction = toWorld({0, 0, -1});
            shown.color = is_street ? STREET_COLOR : LANTERN_COLOR;
            shown.brightness = (is_street ? 1.8f : 1.5f) * strength;
            shown.reach = height * 2.2f;
            shown.angle = is_street ? 58.0f : 66.0f;
            shown.beam_length = height;
            shown.beam = 0.16f * strength;
            shown.glow = is_street ? 0.6f : 0.5f;
            shown.halo *= STREET_HALO;
            shown.halo_around = true;
            shown.pool.half_width = shown.pool.half_length = is_street ? 12.0f : 9.0f;
            shown.pool.strength = 0x50 / 255.0f * strength;
            break;
        }
        case BLINKER:
            shown.direction = toWorld({0, 0, -1});
            shown.color = SIGNAL_RED;
            shown.brightness = 0.7f * strength;
            shown.reach = 9;
            shown.angle = 80;
            shown.glow = 0.35f;
            shown.glow_around = strength;
            shown.halo *= BLINKER_HALO;
            shown.halo_around = true;
            shown.pool.half_width = shown.pool.half_length = 4.5f;
            shown.pool.strength = 0x58 / 255.0f * strength;
            break;
        case SPOT: {
            constexpr float USUAL_REACH = 25, USUAL_ANGLE = 25, LEVEL = 0.05f;
            shown.direction = RR_quatRotate(thing.rotation, light.way);
            shown.color = LANTERN_COLOR;
            shown.brightness = 1.6f * strength;
            shown.reach = (light.reach > 0 ? light.reach : USUAL_REACH) * scale.z;
            shown.angle = light.angle > 0 ? light.angle : USUAL_ANGLE;
            shown.beam_length = std::min(shown.reach * 0.4f, 12.0f);
            shown.beam = 0.2f * strength;
            shown.glow = 0.4f;
            // Where it meets the ground, if it does.
            const float down = -shown.direction.z;
            if (thing.ground != nullptr && down > LEVEL) {
                above_floor = heightOverLitGround(*thing.ground, shown.position, shown.direction).value_or(above_floor);
            }
            const float along = std::max(above_floor, 0.0f) / std::max(down, LEVEL);
            if (down > LEVEL && along < shown.reach) {
                const float level = std::sqrt(std::max(1 - down * down, 0.0f));
                shown.pool_along = level > LEVEL ? Vec3f{shown.direction.x / level, shown.direction.y / level, 0} : RR_quatRotate(thing.rotation, {1, 0, 0});
                shown.pool.ahead = along * level;
                shown.pool.half_width = std::max(along * std::tan(shown.angle * PI / 180), 0.5f);
                shown.pool.half_length = std::min(shown.pool.half_width / down, shown.reach);
                shown.pool.strength = 0x50 / 255.0f * strength * (1 - along / shown.reach);
            }
            break;
        }
        case GLOW:
            shown.direction = toWorld({0, 0, -1});
            shown.color = LANTERN_COLOR;
            shown.brightness = 0;
            shown.glow = 0.5f;
            shown.glow_around = strength;
            shown.halo_around = true;
            break;
        case RED:
        case AMBER:
        case GREEN:
        case CROSSING_LEFT:
        case CROSSING_RIGHT:
        case WARNING:
        case ARROW:
            shown.direction = toWorld({0.9397f, 0, -0.3420f});  // 20 degrees down
            shown.color = light.kind == GREEN ? SIGNAL_GREEN : light.kind == AMBER || light.kind == WARNING || light.kind == ARROW ? SIGNAL_AMBER : SIGNAL_RED;
            shown.brightness = 0.6f * strength;
            shown.halo *= SIGNAL_HALO;
            shown.halo_strength = strength;
            shown.reach = 9;
            shown.angle = 60;
            shown.glow = 0.36f;
            shown.pool = {.ahead = 1.5f, .half_width = 3, .half_length = 3, .strength = 0x38 / 255.0f * strength};
            break;
    }
    shown.pool.height = std::max(above_floor, 0.3f);
    shown.glow *= light.glow;
    shown.brightness *= light.intensity;
    shown.beam = std::min(shown.beam * light.intensity, 1.0f);
    shown.pool.strength *= light.intensity;
    if (!light.color.isUsual()) {
        shown.color = {static_cast<float>(light.color.red) / 255, static_cast<float>(light.color.green) / 255, static_cast<float>(light.color.blue) / 255, 1};
    }
    return shown;
}

void addLights(std::vector<Light>& to, std::span<const ObjectLight> lights, const LitThing& thing, float strength, bool brakes, LightKinds on) {
    for (const ObjectLight& light : lights) {
        if (isSignal(light.kind) || light.kind == BLINKER || (on & lightBit(light.kind)) == 0) {
            continue;
        }
        to.push_back(lightOf(light, thing, strength, brakes));
        // Two lamps beside each other make one puddle that is as bright as that of a single one.
        to.back().pool.strength /= light.kind == SPOT ? 1.0f : static_cast<float>(std::ranges::count(lights, light.kind, &ObjectLight::kind));
    }
}

void addSignals(std::vector<Light>& to, std::span<const ObjectLight> lights, const LitThing& thing, float darkness, LightKinds on) {
    constexpr float BY_DAY = 0.35f;
    for (const ObjectLight& light : lights) {
        if (isSignal(light.kind) && (on & lightBit(light.kind)) != 0) {
            to.push_back(lightOf(light, thing, std::max(darkness, BY_DAY), false));
            to.back().pool.strength *= darkness;
        }
    }
}

void addBlinkers(std::vector<Light>& to, std::span<const ObjectLight> lights, const LitThing& thing, float darkness, LightKinds on) {
    constexpr float BY_DAY = 0.8f;
    // Those of one thing are close together: from far away they make one halo that is about as bright as that of a single one.
    const auto count = static_cast<float>(std::ranges::count(lights, BLINKER, &ObjectLight::kind));
    float lights_up = darkness;  // only the first one lights what is around, as more would cost time and hardly be seen
    for (const ObjectLight& light : lights) {
        if (light.kind == BLINKER && (on & lightBit(BLINKER)) != 0) {
            to.push_back(lightOf(light, thing, std::lerp(BY_DAY, 1.0f, darkness), false));
            to.back().brightness *= lights_up;
            to.back().pool.strength *= lights_up;
            to.back().halo_strength /= std::sqrt(count);
            lights_up = 0;
        }
    }
}

float darknessOf(const Sunlight& sunlight) {
    constexpr float NIGHT = 0.4f, DAY = 0.8f;  // how bright the ground is
    const auto sum = [](const Rgba& color) { return color.red + color.green + color.blue; };
    const float light = (sum(sunlight.around) - sum(sunlight.flash) + sum(sunlight.direct)) / 3;
    return std::clamp((DAY - light) / (DAY - NIGHT), 0.0f, 1.0f);
}
