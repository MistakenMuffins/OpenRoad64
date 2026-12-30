#include "object_files.hpp"

#include <SDL3/SDL.h>

#include <algorithm>
#include <charconv>
#include <cmath>
#include <cstdlib>
#include <format>
#include <optional>
#include <set>
#include <vector>

#include "core/json.hpp"
#include "debug/log.hpp"
#include "game/race/race_content.hpp"
#include "assets/glb.hpp"
#include "assets/model_places.hpp"
#include "race_view/object_lights.hpp"
#include "race_view/figures.hpp"

namespace {

struct ParamName {
    const char* group;
    const char* name;
    float BikeParams::*value;
    bool is_above_0 = false;
};
constexpr ParamName PARAM_NAMES[] = {
    {"speed", "max_rpm", &BikeParams::max_rpm, true},
    {"speed", "peak_rpm", &BikeParams::peak_rpm, true},
    {"speed", "max_torque", &BikeParams::max_torque, true},
    {"speed", "idle_torque", &BikeParams::idle_torque},
    {"speed", "redline_torque", &BikeParams::redline_torque},
    {"speed", "reduction", &BikeParams::reduction, true},
    {"brakes", "max_torque", &BikeParams::max_braking_torque},
    {"brakes", "seconds_to_full", &BikeParams::max_braking_time, true},
    {"shape", "wheelbase", &BikeParams::wheelbase, true},
    {"shape", "middle_height", &BikeParams::cg_height},
    {"shape", "nose_height", &BikeParams::nose_height},
    {"shape", "nose_radius", &BikeParams::nose_radius},
    {"shape", "tail_height", &BikeParams::tail_height},
    {"shape", "tail_radius", &BikeParams::tail_radius},
    {"rider", "ahead", &BikeParams::rider_x},
    {"rider", "height", &BikeParams::rider_height},
    {"handling", "wheelie_spring", &BikeParams::wheelie_spring},
    {"handling", "wheelie_angle", &BikeParams::wheelie_angle},
    {"handling", "stoppie_spring", &BikeParams::stoppie_spring},
    {"handling", "stoppie_angle", &BikeParams::stoppie_angle},
    {"handling", "air_roll_spring", &BikeParams::air_roll_spring},
    {"handling", "air_pitch_spring", &BikeParams::air_pitch_spring},
    {"handling", "air_yaw_spring", &BikeParams::air_yaw_spring},
    {"handling", "max_slide_seconds", &BikeParams::max_slide_time},
};
constexpr const char* GROUPS[] = {"speed", "brakes", "handling", "shape", "rider"};
constexpr std::pair<const char*, LightKind> LIGHT_NAMES[] = {
    {"head", LightKind::HEAD}, {"tail", LightKind::TAIL}, {"street", LightKind::STREET}, {"lantern", LightKind::LANTERN}, {"glow", LightKind::GLOW},
    {"signal_red", LightKind::RED}, {"signal_amber", LightKind::AMBER}, {"signal_green", LightKind::GREEN}, {"crossing_left", LightKind::CROSSING_LEFT}, {"crossing_right", LightKind::CROSSING_RIGHT},
    {"warning", LightKind::WARNING}, {"arrow", LightKind::ARROW}, {"blinker", LightKind::BLINKER}};

// --- Writing ---

// The shortest number that gives the same float again.
Json toJson(float value) { return Json{std::strtod(std::format("{}", value).c_str(), nullptr)}; }
Json toJson(const Vec3f& vector) { return Json{Json::List{toJson(vector.x), toJson(vector.y), toJson(vector.z)}}; }

// "#ff2020", as in web pages.
std::string colorText(const LightColor& color) { return std::format("#{:02x}{:02x}{:02x}", color.red, color.green, color.blue); }
std::optional<LightColor> readColor(const std::string& text) {
    std::uint32_t bits = 0;
    const char* const end = text.data() + text.size();
    if (text.size() != 7 || text[0] != '#' || std::from_chars(text.data() + 1, end, bits, 16).ptr != end) {
        return std::nullopt;
    }
    return LightColor{static_cast<std::uint8_t>(bits >> 16), static_cast<std::uint8_t>(bits >> 8), static_cast<std::uint8_t>(bits)};
}

Json lampsToJson(std::span<const ObjectLight> lamps, bool is_on_bike) {
    const auto rounded = [](float value) { return std::round(value * 1000) / 1000; };  // to millimetres
    Json::Object lights;
    for (const auto& [name, kind] : LIGHT_NAMES) {
        Json::List list;
        for (const ObjectLight& lamp : lamps) {
            if (lamp.kind == kind) {
                Json::List numbers = {toJson(rounded(lamp.position.x)), toJson(rounded(lamp.position.y)), toJson(rounded(lamp.position.z))};
                const bool has_own_halo = lamp.halo != usualHalo(kind, lamp.glow, is_on_bike);
                if (lamp.glow != 1 || lamp.turn != 0 || has_own_halo) {
                    numbers.push_back(toJson(lamp.glow));
                }
                if (lamp.turn != 0 || has_own_halo) {
                    numbers.push_back(toJson(lamp.turn));
                }
                if (has_own_halo) {
                    numbers.push_back(toJson(lamp.halo));
                }
                if (!lamp.color.isUsual()) {
                    numbers.push_back(Json{colorText(lamp.color)});
                }
                list.push_back(Json{std::move(numbers)});
            }
        }
        lights.emplace_back(name, Json{std::move(list)});
    }
    return Json{std::move(lights)};
}

Json windowsToJson(const TextureWindows& windows) {
    Json::List list;
    for (const TextureWindow& window : windows.windows) {
        Json::List numbers;
        for (const int number : {window.left, window.top, window.right, window.bottom}) {
            numbers.push_back(Json{static_cast<double>(number)});
        }
        list.push_back(Json{std::move(numbers)});
    }
    return Json{Json::Object{{"glow", toJson(windows.glow)}, {"windows", Json{std::move(list)}}}};
}

Json bonesToJson(const Model* model) {
    Json::List bones;
    if (model != nullptr && !model->levels.empty()) {
        for (const Bone& bone : model->levels.front().bones) {
            bones.push_back(Json{Json::Object{{"parent", Json{static_cast<double>(bone.parent)}},
                                              {"is_wheel", Json{bone.is_wheel}},
                                              {"position", toJson(bone.position)},
                                              {"rotation", Json{Json::List{toJson(bone.rotation.x), toJson(bone.rotation.y), toJson(bone.rotation.z), toJson(bone.rotation.w)}}}}});
        }
    }
    return Json{std::move(bones)};
}

Json bikeToJson(const BikeTuning& tuning, const Model* model, std::span<const ObjectLight> lamps) {
    Json::Object bike;
    for (const char* const group : GROUPS) {
        Json::Object members;
        const bool is_speed = std::string_view(group) == "speed";
        if (is_speed) {
            members.emplace_back("scale", Json{1.0});
        }
        for (const ParamName& param : PARAM_NAMES) {
            if (std::string_view(param.group) == group) {
                members.emplace_back(param.name, toJson(tuning.bike.*param.value));
            }
        }
        if (is_speed) {
            Json::List gears;
            for (int gear = 1; gear < BikeParams::GEAR_COUNT; gear++) {
                gears.push_back(toJson(tuning.bike.gear_ratio[static_cast<std::size_t>(gear)]));
            }
            members.emplace_back("gears", Json{std::move(gears)});
            members.emplace_back("first_gear", Json{static_cast<double>(tuning.bike.min_gear)});
            members.emplace_back("last_gear", Json{static_cast<double>(tuning.bike.max_gear)});
        }
        bike.emplace_back(group, Json{std::move(members)});
    }
    Json::List spheres;
    for (int i = 0; i < tuning.body.sphere_count; i++) {
        const Sphere& sphere = tuning.body.spheres[static_cast<std::size_t>(i)];
        spheres.push_back(Json{Json::Object{{"middle", toJson(sphere.middle)}, {"radius", toJson(sphere.radius)}}});
    }
    bike.emplace_back("body", Json{Json::Object{{"mass", toJson(tuning.body.mass)},
                                                {"drag", toJson(tuning.body.drag_scale)},
                                                {"extra_health", toJson(tuning.extra_health)},
                                                {"air_gravity", toJson(tuning.air_gravity_scale)},
                                                {"inertia", toJson(tuning.body.inertia)},
                                                {"radius", toJson(tuning.body.radius)},
                                                {"max_radius", toJson(tuning.body.max_radius)},
                                                {"spheres", Json{std::move(spheres)}}}});
    bike.emplace_back("ignore_lighting", Json{false});
    bike.emplace_back("lights", lampsToJson(lamps, true));
    bike.emplace_back("bones", bonesToJson(model));
    return Json{std::move(bike)};
}

// `vehicle`: null for what doesn't drive.
Json objectToJson(const ObjectKind* vehicle, const Model& model, std::span<const ObjectLight> lights) {
    constexpr float CM = 0.01f;
    Json::Object object;
    if (vehicle != nullptr) {
        object.emplace_back("speed", Json{Json::Object{{"scale", toJson(vehicle->speed_scale)}}});
        object.emplace_back("size", Json{Json::Object{{"length", toJson(static_cast<float>(vehicle->width_cm) * CM)},
                                                      {"width", toJson(static_cast<float>(vehicle->depth_cm) * CM)},
                                                      {"height", toJson(static_cast<float>(vehicle->height_cm) * CM)}}});
    }
    object.emplace_back("ignore_lighting", Json{false});
    object.emplace_back("lights", lampsToJson(lights, false));
    object.emplace_back("bones", bonesToJson(&model));
    return Json{std::move(object)};
}

bool writeFile(const std::string& path, const Json& json) {
    const std::string text = writeJson(json);
    // The old file stays until the new one is whole.
    const std::string unfinished = path + ".new";
    if (SDL_SaveFile(unfinished.c_str(), text.data(), text.size()) && SDL_RenamePath(unfinished.c_str(), path.c_str())) {
        return true;
    }
    SDL_RemovePath(unfinished.c_str());
    return false;
}

// --- Reading ---

// One file, or a part of it. What isn't there or is wrong leaves the value as it was.
class Fields {
public:
    Fields(const Json* json, std::string where) : m_json(json), m_where(std::move(where)) {}

    Fields part(const char* name) const { return {find(name), m_where + ", " + name}; }
    const Json::List* list(const char* name) const {
        const Json* const found = find(name);
        const Json::List* const list = found != nullptr ? found->as<Json::List>() : nullptr;
        if (found != nullptr && list == nullptr) {
            tell(name, "should be a list");
        }
        return list;
    }
    void read(const char* name, float& value, bool is_above_0 = false) const {
        if (const Json* const found = find(name)) {
            if (const std::optional<float> number = numberOf(*found); number && (!is_above_0 || *number > 0)) {
                value = *number;
            } else {
                tell(name, is_above_0 ? "should be a number above 0" : "should be a number");
            }
        }
    }
    void read(const char* name, Vec3f& vector) const {
        std::array<float, 3> numbers = {vector.x, vector.y, vector.z};
        readAll(name, numbers);
        vector = {numbers[0], numbers[1], numbers[2]};
    }
    // All of the list's numbers, or none.
    bool readAll(const char* name, std::span<float> numbers) const {
        const Json::List* const all = list(name);
        if (all == nullptr) {
            return false;
        }
        std::vector<float> read;
        for (const Json& json : *all) {
            if (const std::optional<float> number = numberOf(json)) {
                read.push_back(*number);
            }
        }
        if (read.size() != numbers.size() || all->size() != numbers.size()) {
            tell(name, std::format("should be {} numbers", numbers.size()));
            return false;
        }
        std::ranges::copy(read, numbers.begin());
        return true;
    }
    void tell(const char* name, const std::string& what) const { LOG_WARNING("objects", "{}: {} {}, so it stays as it was", m_where, name, what); }

    static std::optional<float> numberOf(const Json& json) {
        constexpr double MOST = 1e6;
        const double* const number = json.as<double>();
        return number != nullptr && std::abs(*number) <= MOST ? std::optional(static_cast<float>(*number)) : std::nullopt;
    }

private:
    const Json* find(const char* name) const { return m_json != nullptr ? m_json->find(name) : nullptr; }

    const Json* m_json;
    std::string m_where;
};

void readSpeed(const Fields& speed, BikeParams& params) {
    std::span<float> gears = std::span(params.gear_ratio).subspan(1);
    speed.readAll("gears", gears);
    float first = static_cast<float>(params.min_gear), last = static_cast<float>(params.max_gear);
    speed.read("first_gear", first, true);
    speed.read("last_gear", last, true);
    if (first >= 1 && first <= last && last < BikeParams::GEAR_COUNT) {
        params.min_gear = static_cast<int>(first);
        params.max_gear = static_cast<int>(last);
    } else {
        speed.tell("last_gear", "doesn't fit first_gear");
    }
    float scale = 1;
    speed.read("scale", scale, true);
    if (scale != 1) {
        // Each gear goes so much faster, and there is as much more push at the wheel.
        params.reduction /= scale;
        for (float BikeParams::*const torque : {&BikeParams::max_torque, &BikeParams::idle_torque, &BikeParams::redline_torque}) {
            params.*torque *= scale * scale;
        }
    }
}

void readBody(const Fields& body, BikeTuning& tuning) {
    body.read("mass", tuning.body.mass, true);
    body.read("drag", tuning.body.drag_scale);
    body.read("extra_health", tuning.extra_health);
    body.read("air_gravity", tuning.air_gravity_scale);
    body.read("radius", tuning.body.radius);
    body.read("max_radius", tuning.body.max_radius);
    Vec3f inertia = tuning.body.inertia;
    body.read("inertia", inertia);
    if (!(inertia.x > 0 && inertia.y > 0 && inertia.z > 0)) {
        body.tell("inertia", "should be above 0");
    } else if (inertia.x != tuning.body.inertia.x || inertia.y != tuning.body.inertia.y || inertia.z != tuning.body.inertia.z) {
        tuning.body.inertia = inertia;
        tuning.body.inv_inertia = {1 / inertia.x, 1 / inertia.y, 1 / inertia.z};
    }
    if (const Json::List* const spheres = body.list("spheres")) {
        if (spheres->size() > BodyParams::MAX_SPHERES) {
            body.tell("spheres", std::format("should be {} at most", BodyParams::MAX_SPHERES));
            return;
        }
        for (std::size_t i = 0; i < spheres->size(); i++) {
            const Fields sphere(&(*spheres)[i], "spheres");
            sphere.read("middle", tuning.body.spheres[i].middle);
            sphere.read("radius", tuning.body.spheres[i].radius);
        }
        tuning.body.sphere_count = static_cast<int>(spheres->size());
    }
}

// `usual`: of these the ones stay whose kind the file doesn't have at all, as it is from an older version.
std::vector<ObjectLight> readLamps(const Fields& lights, std::span<const ObjectLight> usual, bool is_on_bike) {
    constexpr float FARTHEST = 500, MOST_TURN = 360;  // metres, as a blimp is 115 long; degrees
    std::vector<ObjectLight> lamps;
    for (const auto& [name, kind] : LIGHT_NAMES) {
        const Json::List* const list = lights.list(name);
        if (list == nullptr) {
            std::ranges::copy_if(usual, std::back_inserter(lamps), [kind](const ObjectLight& light) { return light.kind == kind; });
        }
        for (std::size_t i = 0; list != nullptr && i < list->size() && lamps.size() < MOST_OBJECT_LIGHTS; i++) {
            const Json::List* const numbers = (*list)[i].as<Json::List>();
            const std::string* const color_text = numbers != nullptr && !numbers->empty() ? numbers->back().as<std::string>() : nullptr;
            const std::optional<LightColor> color = color_text != nullptr ? readColor(*color_text) : LightColor();
            const std::size_t count = numbers != nullptr ? numbers->size() - (color_text != nullptr ? 1 : 0) : 0;
            std::vector<float> place;
            for (std::size_t n = 0; n < count; n++) {
                if (const std::optional<float> number = Fields::numberOf((*numbers)[n]); number && std::abs(*number) <= (n < 4 ? FARTHEST : MOST_TURN)) {
                    place.push_back(*number);
                }
            }
            const float glow = place.size() > 3 ? place[3] : 1, turn = place.size() > 4 ? place[4] : 0, halo = place.size() > 5 ? place[5] : usualHalo(kind, glow, is_on_bike);
            const bool is_right = place.size() >= 3 && place.size() <= 6 && glow >= 0 && glow <= LARGEST_GLOW && halo >= 0 && halo <= LARGEST_HALO;
            if (is_right && count == place.size() && color) {
                lamps.push_back({kind, {place[0], place[1], place[2]}, glow, turn, *color, halo});
            } else {
                lights.tell(name, "has a light that isn't three numbers of metres, and maybe the size of its glow, its turn in degrees, the size of its halo, and a colour such as \"#ff2020\"");
            }
        }
    }
    return lamps;
}

void readWindows(const Fields& file, const Texture& texture, TextureWindows& windows) {
    float glow = windows.glow;
    file.read("glow", glow);
    if (glow >= 0 && glow <= LARGEST_GLOW) {
        windows.glow = glow;
    } else {
        file.tell("glow", std::format("should be from 0 to {}", LARGEST_GLOW));
    }
    const Json::List* const list = file.list("windows");
    if (list == nullptr) {
        return;
    }
    windows.windows.clear();
    for (std::size_t i = 0; i < list->size() && windows.windows.size() < MOST_WINDOWS; i++) {
        const Json::List* const numbers = (*list)[i].as<Json::List>();
        std::array<int, 4> sides = {};
        bool is_right = numbers != nullptr && numbers->size() == sides.size();
        for (std::size_t n = 0; is_right && n < sides.size(); n++) {
            const std::optional<float> number = Fields::numberOf((*numbers)[n]);
            is_right = number.has_value();
            sides[n] = static_cast<int>(number.value_or(0));
        }
        const auto [left, top, right, bottom] = sides;
        if (is_right && left >= 0 && top >= 0 && left < right && top < bottom && right <= texture.width && bottom <= texture.height) {
            windows.windows.push_back({left, top, right, bottom});
        } else {
            file.tell("windows", std::format("has one that isn't left, top, right and bottom in a picture of {} by {}", texture.width, texture.height));
        }
    }
}

// The simpler levels of detail follow where they have the same bone.
void readBones(const Fields& bike, Model& model) {
    const Json::List* const list = bike.list("bones");
    if (list == nullptr || model.levels.empty()) {
        return;
    }
    const std::vector<Bone> before = model.levels.front().bones;
    if (list->size() != before.size()) {
        bike.tell("bones", std::format("should be {}", before.size()));
        return;
    }
    bool is_changed = false;
    for (std::size_t i = 0; i < before.size(); i++) {
        const Fields fields(&(*list)[i], std::format("bone {}", i));
        Bone bone = before[i];
        fields.read("position", bone.position);
        std::array<float, 4> turn = {bone.rotation.x, bone.rotation.y, bone.rotation.z, bone.rotation.w};
        fields.readAll("rotation", turn);
        const auto same = [](const Bone& a, const Bone& b) {
            return a.position.x == b.position.x && a.position.y == b.position.y && a.position.z == b.position.z && a.rotation.x == b.rotation.x &&
                   a.rotation.y == b.rotation.y && a.rotation.z == b.rotation.z && a.rotation.w == b.rotation.w;
        };
        bone.rotation = {turn[0], turn[1], turn[2], turn[3]};
        if (same(bone, before[i])) {
            continue;
        }
        const float length_sq = turn[0] * turn[0] + turn[1] * turn[1] + turn[2] * turn[2] + turn[3] * turn[3];
        if (!(length_sq > 0.01f)) {
            fields.tell("rotation", "can't be all 0");
            continue;
        }
        bone.rotation = RR_quatNormalize(bone.rotation);
        for (DetailLevel& level : model.levels) {
            if (i < level.bones.size() && same(level.bones[i], before[i])) {
                level.bones[i].position = bone.position;
                level.bones[i].rotation = bone.rotation;
            }
        }
        is_changed = true;
    }
    if (is_changed) {
        measureModel(model);
    }
}

void readBike(const Json& json, const std::string& name, BikeTuning& tuning, Model* model, std::vector<ObjectLight>& lamps) {
    const Fields bike(&json, name);
    for (const ParamName& param : PARAM_NAMES) {
        bike.part(param.group).read(param.name, tuning.bike.*param.value, param.is_above_0);
    }
    readSpeed(bike.part("speed"), tuning.bike);
    readBody(bike.part("body"), tuning);
    if (json.find("lights") != nullptr) {
        lamps = readLamps(bike.part("lights"), lamps, true);
    }
    if (model != nullptr) {
        readBones(bike, *model);
    }
}

void readIgnoresLight(const Json& json, const TextId& id, std::set<TextId>& ignore_light) {
    const Json* const found = json.find("ignore_lighting");
    const bool* const value = found != nullptr ? found->as<bool>() : nullptr;
    if (found != nullptr && value == nullptr) {
        LOG_WARNING("objects", "{}: ignore_lighting should be true or false", objectFileName(id));
    } else if (value != nullptr && *value) {
        ignore_light.insert(id);
    }
}

void readVehicle(const Fields& file, ObjectKind& vehicle) {
    constexpr float SHORTEST = 0.1f, LONGEST = 100;  // metres
    constexpr float MOST_SPEED = 10;                 // times the original's
    float scale = vehicle.speed_scale;
    file.part("speed").read("scale", scale, true);
    if (scale <= MOST_SPEED) {
        vehicle.speed_scale = scale;
    } else {
        file.tell("speed", "is too much");
    }
    const Fields size = file.part("size");
    for (const auto& [name, cm] : {std::pair("length", &vehicle.width_cm), std::pair("width", &vehicle.depth_cm), std::pair("height", &vehicle.height_cm)}) {
        float metres = static_cast<float>(*cm) / 100;
        size.read(name, metres, true);
        if (metres <= LONGEST && metres >= SHORTEST) {
            *cm = static_cast<int>(std::lround(metres * 100));
        } else {
            size.tell(name, std::format("should be from {} to {} metres", SHORTEST, LONGEST));
        }
    }
}

std::optional<Json> readFile(const std::string& path) {
    std::size_t size = 0;
    char* const text = static_cast<char*>(SDL_LoadFile(path.c_str(), &size));
    if (text == nullptr) {
        return std::nullopt;
    }
    std::string error;
    std::optional<Json> json = parseJson({text, size}, error);
    SDL_free(text);
    if (!json || json->as<Json::Object>() == nullptr) {
        LOG_WARNING("objects", "{} can't be read, so this is as in the ROM: {}", path.substr(path.find_last_of('/') + 1), error);
        return std::nullopt;
    }
    return json;
}

}  // namespace

std::string objectFolder() {
    const char* const program = SDL_GetBasePath();
    return std::string(program != nullptr ? program : "") + "objects";
}

std::vector<ObjectLight> lightsIn(const Json& entry, const std::string& where, bool is_on_bike) { return readLamps(Fields(&entry, where).part("lights"), {}, is_on_bike); }

bool ignoresLight(const Json& entry) {
    const Json* const found = entry.find("ignore_lighting");
    const bool* const value = found != nullptr ? found->as<bool>() : nullptr;
    return value != nullptr && *value;
}

std::string objectFileName(const TextId& id) {
    std::string name = id.text().substr(id.text().find(':') + 1);
    if (constexpr std::string_view MODEL = "model_"; name.starts_with(MODEL)) {
        name.erase(0, MODEL.size());
    }
    return name + ".json";
}

std::vector<WorldObject> worldObjects(const Assets& assets) {
    const std::vector<ObjectKind>& kinds = assets.world.object_kinds;
    std::vector<WorldObject> objects;
    const auto add = [&](const TextId& id, ObjectSort sort) {
        const Model* const model = assets.models.find(id);
        if (model != nullptr && !model->levels.empty() && std::ranges::find(objects, id, &WorldObject::id) == objects.end()) {
            objects.push_back({id, sort});
        }
    };
    for (const VehicleModel& vehicle : vehicleModels(assets.world)) {
        add(kinds[static_cast<std::size_t>(vehicle.object_kind)].model, ObjectSort::VEHICLE);
    }
    for (const ObjectKind& kind : kinds) {
        if (kind.group == ObjectGroup::SIGNS || kind.group == ObjectGroup::ROADSIDE || kind.group == ObjectGroup::LARGE) {
            add(kind.model, kind.model.text().find("street_lamp") != std::string::npos ? ObjectSort::STREET_LAMP : ObjectSort::OTHER);
        }
    }
    return objects;
}

namespace {

// Null if there is no file yet, which this writes, or if it can't be read.
std::optional<Json> readOrWrite(const std::string& path, const Json& usual) {
    if (SDL_GetPathInfo(path.c_str(), nullptr)) {
        return readFile(path);
    }
    if (!writeFile(path, usual)) {
        LOG_WARNING("objects", "{} can't be written: {}", path, SDL_GetError());
    }
    return std::nullopt;
}

void useBikeFiles(Assets& assets, const std::string& folder) {
    for (const auto& entry : assets.bike_tunings) {
        const TextId& id = entry.id;
        BikeTuning& tuning = *assets.bike_tunings.find(id);
        const TextId model_id = bikeModel(id);
        Model* const model = assets.models.find(model_id);
        std::vector<ObjectLight>& lights = assets.object_lights[id];
        lights = model != nullptr ? usualLights(model_id, *model, assets.textures) : std::vector<ObjectLight>();
        if (const std::optional<Json> json = readOrWrite(folder + "/" + objectFileName(id), bikeToJson(tuning, model, lights))) {
            readBike(*json, objectFileName(id), tuning, model, lights);
            readIgnoresLight(*json, id, assets.ignore_light);
        }
    }
}

void useWorldObjectFiles(Assets& assets, const std::string& folder) {
    for (const auto& [id, sort] : worldObjects(assets)) {
        Model& model = *assets.models.find(id);
        const auto is_this = [&id](const ObjectKind& kind) { return kind.model == id; };
        const auto kind = std::ranges::find_if(assets.world.object_kinds, is_this);
        const bool is_vehicle = sort == ObjectSort::VEHICLE;
        std::vector<ObjectLight>& lights = assets.object_lights[id];
        lights = usualLights(id, model, assets.textures);
        if (is_vehicle) {
            assets.vehicle_fronts[id] = frontOf(id, model);
        }
        if (const std::optional<Json> json = readOrWrite(folder + "/" + objectFileName(id), objectToJson(is_vehicle ? &*kind : nullptr, model, lights))) {
            const Fields file(&*json, objectFileName(id));
            if (is_vehicle) {
                readVehicle(file, *kind);
            }
            if (json->find("lights") != nullptr) {
                lights = readLamps(file.part("lights"), lights, false);
            }
            readBones(file, model);
            readIgnoresLight(*json, id, assets.ignore_light);
        }
    }
}

// Only walls have a file from the start, but every texture may have one.
void useWindowFiles(Assets& assets, const std::string& folder) {
    assets.windows.clear();
    std::set<TextId> walls;
    for (const WallTexture& wall : wallTextures(assets.world)) {
        walls.insert(wall.id);
    }
    for (const auto& [id, texture] : assets.textures) {
        const std::string path = folder + "/" + objectFileName(id);
        TextureWindows windows = {usualWindows(texture)};
        const bool is_wall = walls.contains(id);
        if (const std::optional<Json> json = is_wall ? readOrWrite(path, windowsToJson(windows)) : SDL_GetPathInfo(path.c_str(), nullptr) ? readFile(path) : std::nullopt) {
            readWindows(Fields(&*json, objectFileName(id)), texture, windows);
        }
        if (!windows.windows.empty()) {
            assets.windows[id] = std::move(windows);
        }
    }
}

}  // namespace

ObjectLights lightsOfWorlds(std::span<const ModWorld> worlds) {
    ObjectLights all;
    for (const ModWorld& world : worlds) {
        for (const OwnModel& model : world.models) {
            std::string problem;  // is told where the models are drawn
            if (model.object && model.object->look.find("lights") != nullptr) {
                all[model.id] = lightsIn(model.object->look, model.mod + "/" + WORLD_FILE + ", " + model.id.text());
            } else if (const std::optional<GlbModel> read = checkGlb(*model.glb, problem); read && !read->model.lights.empty()) {
                all[model.id] = read->model.lights;
            }
        }
    }
    return all;
}

void useObjectFiles(Assets& assets, const std::string& folder) {
    SDL_CreateDirectory(folder.c_str());
    assets.ignore_light.clear();
    useBikeFiles(assets, folder);
    useWorldObjectFiles(assets, folder);
    useWindowFiles(assets, folder);
}

bool saveWindows(const std::string& folder, const TextId& texture, const TextureWindows& windows) {
    if (!writeFile(folder + "/" + objectFileName(texture), windowsToJson(windows))) {
        LOG_WARNING("objects", "the windows can't be saved: {}", SDL_GetError());
        return false;
    }
    return true;
}

bool saveObjectLook(const std::string& folder, const TextId& id, std::span<const ObjectLight> lights, bool ignores_light) {
    const std::string path = folder + "/" + objectFileName(id);
    std::optional<Json> json = readFile(path);
    if (!json) {
        return false;  // somebody may have a mistake in it, which isn't a reason to lose the rest
    }
    Json::Object& members = std::get<Json::Object>(json->value);
    const auto set = [&members](const char* name, Json value) {
        const auto found = std::ranges::find(members, name, &std::pair<std::string, Json>::first);
        if (found != members.end()) {
            found->second = std::move(value);
        } else {
            members.emplace_back(name, std::move(value));
        }
    };
    set("ignore_lighting", Json{ignores_light});
    set("lights", lampsToJson(lights, isBikeModel(bikeModel(id))));
    if (!writeFile(path, *json)) {
        LOG_WARNING("objects", "the lights can't be saved: {}", SDL_GetError());
        return false;
    }
    return true;
}
