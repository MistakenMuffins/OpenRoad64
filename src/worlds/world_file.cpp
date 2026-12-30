#include "world_file.hpp"

#include <algorithm>
#include <array>
#include <charconv>
#include <cmath>
#include <format>
#include <limits>
#include <iterator>
#include <stdexcept>

#include "core/json.hpp"
#include "game/core/angles.hpp"

namespace {

constexpr float RADIANS = PI / 180;
constexpr std::size_t LONGEST_NAME = WorldRoad::LONGEST_NAME;
constexpr const char* CYLINDER = "cylinder";
constexpr std::array<const char*, MODEL_SHAPE_COUNT> SHAPE_NAMES = {"box", "post", "none"};
constexpr std::array<const char*, MIDDLE_LINE_COUNT> MIDDLE_NAMES = {"none", "dashed", "solid", "double"};

// In the order of RoadLook. The first one isn't written.
constexpr std::array<const char*, ROAD_LOOK_COUNT> LOOK_NAMES = {"automatic", "painted", "two_lanes", "two_lanes_dashed", "three_lanes", "turn_lane", "four_lanes", "street", "street_dashed",
                                                                 "four_lane_street", "five_lane_street", "six_lane_street", "dirt", "plain", "plain_edge_lines"};

constexpr std::array<const char*, LAMP_SIDES_COUNT> LAMP_SIDES_NAMES = {"both", "in_turns", "left", "right"};

struct WrongWorld : std::runtime_error {
    using std::runtime_error::runtime_error;
};

double rounded(float value) { return std::round(static_cast<double>(value) * 1000) / 1000; }
Json toJson(const Vec3f& vector) { return Json{Json::List{Json{rounded(vector.x)}, Json{rounded(vector.y)}, Json{rounded(vector.z)}}}; }
std::string colorText(const LightColor& color) { return std::format("#{:02x}{:02x}{:02x}", color.red, color.green, color.blue); }

// The members of one object in the file. `where` names it for the player.
class Members {
public:
    Members(const Json& json, std::string where) : m_json(json), m_where(std::move(where)) {
        if (json.as<Json::Object>() == nullptr) {
            fail("has to be an object");
        }
    }

    const Json& json() const { return m_json; }

    [[noreturn]] void fail(const std::string& what) const { throw WrongWorld(m_where + ": " + what); }

    void onlyThese(std::initializer_list<std::string_view> names) const {
        for (const auto& [name, value] : *m_json.as<Json::Object>()) {
            if (std::ranges::find(names, name) == names.end()) {
                fail("unknown entry '" + name.substr(0, LONGEST_NAME) + "'");
            }
        }
    }

    template <typename T>
    const T* get(std::string_view name) const {
        const Json* const found = m_json.find(name);
        if (found != nullptr && found->as<T>() == nullptr) {
            fail("'" + std::string(name) + "' is of the wrong kind");
        }
        return found != nullptr ? found->as<T>() : nullptr;
    }

    float number(std::string_view name, float usual, float least, float most) const {
        const double* const found = get<double>(name);
        return found != nullptr ? within(name, *found, least, most) : usual;
    }

    Vec3f vector(std::string_view name, const Vec3f& usual, float least, float most) const {
        const Json::List* const list = get<Json::List>(name);
        if (list == nullptr) {
            return usual;
        }
        if (list->size() != 3) {
            fail("'" + std::string(name) + "' needs three numbers");
        }
        return {part(name, *list, 0, least, most), part(name, *list, 1, least, most), part(name, *list, 2, least, most)};
    }

    float part(std::string_view name, const Json::List& list, std::size_t i, float least, float most) const {
        const double* const value = list[i].as<double>();
        if (value == nullptr) {
            fail("'" + std::string(name) + "' needs numbers");
        }
        return within(name, *value, least, most);
    }

    bool flag(std::string_view name, bool usual) const {
        const bool* const found = get<bool>(name);
        return found != nullptr ? *found : usual;
    }

    LightColor color(std::string_view name, const LightColor& usual) const {
        const std::string* const text = get<std::string>(name);
        if (text == nullptr) {
            return usual;
        }
        std::uint32_t bits = 0;
        const char* const end = text->data() + text->size();
        if (text->size() != 7 || text->front() != '#' || std::from_chars(text->data() + 1, end, bits, 16).ptr != end) {
            fail("'" + std::string(name) + "' has to be a color such as \"#4a4a50\"");
        }
        return {static_cast<std::uint8_t>(bits >> 16), static_cast<std::uint8_t>(bits >> 8), static_cast<std::uint8_t>(bits)};
    }

private:
    float within(std::string_view name, double value, float least, float most) const {
        // As floats: the file has 0.1, which is a little less than 0.1f.
        const float number = std::fabs(value) < 1e9 ? static_cast<float>(value) : std::numeric_limits<float>::infinity();
        if (!(number >= least && number <= most)) {
            fail(std::format("'{}' has to be from {} to {}", name, least, most));
        }
        return number;
    }

    const Json& m_json;
    std::string m_where;
};

WorldProp readProp(const Json& json, std::size_t number) {
    const Members members(json, std::format("prop {}", number));
    members.onlyThese({"model", "place", "turn", "scale"});
    const std::string* const model = members.get<std::string>("model");
    const std::optional<TextId> id = model != nullptr ? TextId::parse(*model) : std::nullopt;
    if (!id || members.get<Json::List>("place") == nullptr) {
        members.fail("needs a model and a place");
    }
    WorldProp prop;
    prop.model = *id;
    prop.position = members.vector("place", {}, -WorldFile::FARTHEST, WorldFile::FARTHEST);
    prop.turn = members.vector("turn", {}, -360, 360);
    prop.scale = members.vector("scale", {1, 1, 1}, WorldFile::SMALLEST, WorldFile::LARGEST);
    return prop;
}

// Its lights are only looks, and are looked at later.
ModelTurn readTurn(const Json& json, std::size_t number) {
    const Members members(json, std::format("object {}, turns", number));
    members.onlyThese({"part", "axis", "speed", "wind"});
    const std::string* const part = members.get<std::string>("part");
    if (part == nullptr || part->empty()) {
        members.fail("needs the name of a part");
    }
    ModelTurn turn;
    turn.part = *part;
    turn.axis = members.vector("axis", turn.axis, -1000, 1000);
    if (RR_vec3Dot(turn.axis, turn.axis) < 1e-6f) {
        members.fail("'axis' can't be all 0");
    }
    turn.speed = members.number("speed", turn.speed, -ModelTurn::FASTEST, ModelTurn::FASTEST);
    turn.with_wind = members.flag("wind", turn.with_wind);
    return turn;
}

WorldModel readObject(const Json& json, std::size_t number) {
    const Members members(json, std::format("object {}", number));
    members.onlyThese({"model", "shape", "size", "turns", "lights", "ignore_lighting"});
    const std::string* const model = members.get<std::string>("model");
    const std::optional<TextId> id = model != nullptr ? TextId::parse(*model) : std::nullopt;
    if (!id || id->mod() == "base") {
        members.fail("needs a model of the mod's own");
    }
    WorldModel object;
    object.model = *id;
    object.look = json;
    if (const std::string* const shape = members.get<std::string>("shape")) {
        const auto found = std::ranges::find(SHAPE_NAMES, *shape);
        if (found == SHAPE_NAMES.end()) {
            members.fail("'shape' has to be box, post or none");
        }
        object.shape = static_cast<ModelShape>(found - SHAPE_NAMES.begin());
    }
    if (members.get<Json::List>("size") != nullptr) {
        object.size = members.vector("size", {}, 0.01f, WorldModel::LARGEST);
    }
    if (const Json::List* const turns = members.get<Json::List>("turns")) {
        if (turns->size() > WorldModel::MOST_TURNS) {
            members.fail(std::format("has more than {} turns", WorldModel::MOST_TURNS));
        }
        std::ranges::transform(*turns, std::back_inserter(object.turns), [&](const Json& turn) { return readTurn(turn, number); });
    }
    return object;
}

// There may be other shapes and more entries one day. Those of a newer version aren't lost when this one saves the file.
WorldZone readZone(const Json& json, std::size_t number) {
    const Members members(json, std::format("zone {}", number));
    const std::string* const name = members.get<std::string>("name");
    const std::optional<TextId> id = name != nullptr ? TextId::parse(*name) : std::nullopt;
    if (!id || members.get<Json::List>("place") == nullptr) {
        members.fail("needs a place and a name such as \"my_mod:cow_crossing\"");
    }
    if (const std::string* const shape = members.get<std::string>("shape"); shape != nullptr && *shape != CYLINDER) {
        members.fail("this version only knows the shape cylinder");
    }
    WorldZone zone;
    zone.id = *id;
    zone.position = members.vector("place", {}, -WorldFile::FARTHEST, WorldFile::FARTHEST);
    zone.radius = members.number("radius", zone.radius, WorldZone::SMALLEST, WorldZone::LARGEST);
    zone.height = members.number("height", zone.height, WorldZone::SMALLEST, WorldZone::LARGEST);
    for (const auto& [entry, value] : *json.as<Json::Object>()) {
        if (entry != "name" && entry != "shape" && entry != "place" && entry != "radius" && entry != "height") {
            zone.more.emplace_back(entry, value);
        }
    }
    return zone;
}

std::optional<RoadHook> readHook(const Members& road, const char* name, std::size_t number) {
    if (road.get<Json::Object>(name) == nullptr) {
        return std::nullopt;
    }
    const Members members(*road.json().find(name), std::format("road {}, {}", number, name));
    members.onlyThese({"road", "straight"});
    RoadHook hook;
    if (const std::string* const onto = members.get<std::string>("road")) {
        hook.road = *onto;
    }
    hook.straight = members.number("straight", hook.straight, RoadHook::SHORTEST, RoadHook::LONGEST);
    return hook;
}

std::string readName(const Members& members) {
    const std::string* const name = members.get<std::string>("name");
    if (name == nullptr || name->empty() || name->size() > LONGEST_NAME || std::ranges::any_of(*name, [](char c) { return static_cast<unsigned char>(c) < ' '; })) {
        members.fail(std::format("needs a name of at most {} letters", LONGEST_NAME));
    }
    return *name;
}

std::optional<RoadLamps> readLamps(const Members& road, std::size_t number) {
    if (road.get<Json::Object>("lamps") == nullptr) {
        return std::nullopt;
    }
    const Members members(*road.json().find("lamps"), std::format("road {}, lamps", number));
    members.onlyThese({"every", "sides", "model"});
    RoadLamps lamps;
    lamps.every = members.number("every", lamps.every, RoadLamps::CLOSEST, RoadLamps::FARTHEST);
    if (const std::string* const sides = members.get<std::string>("sides")) {
        const auto found = std::ranges::find(LAMP_SIDES_NAMES, *sides);
        if (found == LAMP_SIDES_NAMES.end()) {
            members.fail("'sides' has to be both, in_turns, left or right");
        }
        lamps.sides = static_cast<LampSides>(found - LAMP_SIDES_NAMES.begin());
    }
    if (const std::string* const model = members.get<std::string>("model")) {
        const std::optional<TextId> id = TextId::parse(*model);
        if (!id) {
            members.fail("'model' has to be a model such as \"base:model_street_lamp\"");
        }
        lamps.model = *id;
    }
    return lamps;
}

WorldRoad readRoad(const Json& json, std::size_t number) {
    const Members members(json, std::format("road {}", number));
    members.onlyThese({"name", "points", "loop", "race", "width", "look", "start_hook", "end_hook", "lamps", "color", "line_color", "middle", "edge_lines"});
    WorldRoad road;
    road.name = readName(members);
    const Json::List* const points = members.get<Json::List>("points");
    if (points == nullptr || points->size() > WorldFile::MOST_POINTS) {
        members.fail(std::format("needs 'points', at most {}", WorldFile::MOST_POINTS));
    }
    for (const Json& point : *points) {
        const Json::List* const list = point.as<Json::List>();
        if (list == nullptr || (list->size() != 3 && list->size() != 4)) {
            members.fail("each point needs three or four numbers");
        }
        RoadPoint& added = road.points.emplace_back();
        added.position = {members.part("points", *list, 0, -WorldFile::FARTHEST, WorldFile::FARTHEST), members.part("points", *list, 1, -WorldFile::FARTHEST, WorldFile::FARTHEST),
                          members.part("points", *list, 2, -WorldFile::FARTHEST, WorldFile::FARTHEST)};
        added.lift = list->size() == 4 ? members.part("points", *list, 3, 0, WorldFile::HIGHEST_LIFT) : 0;
    }
    const WorldRoad usual;
    road.is_loop = members.flag("loop", usual.is_loop);
    road.is_race = members.flag("race", usual.is_race);
    road.width = members.number("width", usual.width, WorldRoad::NARROWEST, WorldRoad::WIDEST);
    if (const std::string* const look = members.get<std::string>("look")) {
        const auto found = std::ranges::find(LOOK_NAMES, *look);
        if (found == LOOK_NAMES.end()) {
            members.fail("there is no 'look' with the name '" + look->substr(0, LONGEST_NAME) + "'");
        }
        road.look = static_cast<RoadLook>(found - LOOK_NAMES.begin());
    }
    road.start_hook = readHook(members, "start_hook", number);
    road.end_hook = readHook(members, "end_hook", number);
    road.lamps = readLamps(members, number);
    road.color = members.color("color", usual.color);
    road.line_color = members.color("line_color", usual.line_color);
    road.has_edge_lines = members.flag("edge_lines", usual.has_edge_lines);
    if (const std::string* const middle = members.get<std::string>("middle")) {
        const auto found = std::ranges::find(MIDDLE_NAMES, *middle);
        if (found == MIDDLE_NAMES.end()) {
            members.fail("'middle' has to be none, dashed, solid or double");
        }
        road.middle = static_cast<MiddleLine>(found - MIDDLE_NAMES.begin());
    }
    return road;
}

WorldRace readRace(const Json& json, std::size_t number) {
    const Members members(json, std::format("race {}", number));
    members.onlyThese({"name", "points", "circuit", "big_game", "level", "bike_level", "riders", "skill", "aggression", "police", "people_per_km", "vehicles_per_km", "weather", "sun_height"});
    WorldRace race;
    race.name = readName(members);
    const Json::List* const points = members.get<Json::List>("points");
    if (points == nullptr || points->size() > WorldRace::MOST_POINTS) {
        members.fail(std::format("needs 'points', at most {}", WorldRace::MOST_POINTS));
    }
    for (const Json& point : *points) {
        const Json::List* const list = point.as<Json::List>();
        if (list == nullptr || list->size() != 3) {
            members.fail("each point needs three numbers");
        }
        const auto part = [&](std::size_t i) { return members.part("points", *list, i, -WorldFile::FARTHEST, WorldFile::FARTHEST); };
        race.points.push_back({part(0), part(1), part(2)});
    }
    const auto number_in = [&](const char* name, float least, float most) {
        return members.get<double>(name) != nullptr ? std::optional(members.number(name, 0, least, most)) : std::nullopt;
    };
    const auto whole_in = [&](const char* name, int least, int most) -> std::optional<int> {
        const std::optional<float> value = number_in(name, static_cast<float>(least), static_cast<float>(most));
        if (value && *value != std::floor(*value)) {
            members.fail("'" + std::string(name) + "' has to be a whole number");
        }
        return value ? std::optional(static_cast<int>(*value)) : std::nullopt;
    };
    constexpr int HIGHEST_LEVEL = 99;
    race.is_circuit = members.flag("circuit", race.is_circuit);
    race.in_big_game = members.flag("big_game", race.in_big_game);
    race.level = std::min(whole_in("level", 1, HIGHEST_LEVEL).value_or(race.level), WorldRace::CUSTOM_LEVEL);
    race.bike_level = whole_in("bike_level", 1, WorldRace::LEVELS);
    race.riders = whole_in("riders", 0, MOST_COMPUTER_RIDERS);
    race.skill = number_in("skill", 0, 1);
    race.aggression = number_in("aggression", 0, WorldRace::FIERCEST);
    race.police = whole_in("police", 0, WorldRace::MOST_POLICE);
    race.people_per_km = number_in("people_per_km", 0, WorldRace::MOST_PER_KM);
    race.vehicles_per_km = number_in("vehicles_per_km", 0, WorldRace::MOST_PER_KM);
    race.sun_height = number_in("sun_height", -90, 90);
    if (members.get<Json::Object>("weather") != nullptr) {
        const Members parts(*json.find("weather"), std::format("race {}, weather", number));
        race.weather.emplace();
        for (const auto& [name, value] : *parts.json().as<Json::Object>()) {
            const auto known = std::ranges::find(WEATHER_PARTS, name, [](const auto& part) { return std::string_view(part.first); });
            if (known == std::end(WEATHER_PARTS)) {
                parts.fail("unknown entry '" + name.substr(0, LONGEST_NAME) + "'");
            }
            (*race.weather).*(known->second) = parts.number(name, 0, 0, 1);
        }
    }
    return race;
}

Json toJson(const WorldRace& race) {
    Json::List points;
    std::ranges::transform(race.points, std::back_inserter(points), [](const Vec3f& point) { return toJson(point); });
    Json::Object object = {{"name", Json{race.name}}, {"points", Json{std::move(points)}}, {"circuit", Json{race.is_circuit}}, {"big_game", Json{race.in_big_game}}, {"level", Json{static_cast<double>(race.level)}}};
    const auto add = [&](const char* name, const auto& value) {
        if (value) {
            object.emplace_back(name, Json{rounded(static_cast<float>(*value))});
        }
    };
    add("bike_level", race.bike_level);
    add("riders", race.riders);
    add("skill", race.skill);
    add("aggression", race.aggression);
    add("police", race.police);
    add("people_per_km", race.people_per_km);
    add("vehicles_per_km", race.vehicles_per_km);
    if (race.weather) {
        Json::Object parts;
        for (const auto& [name, part] : WEATHER_PARTS) {
            if ((*race.weather).*part != 0) {
                parts.emplace_back(name, Json{rounded((*race.weather).*part)});
            }
        }
        object.emplace_back("weather", Json{std::move(parts)});
    }
    add("sun_height", race.sun_height);
    return Json{std::move(object)};
}

Json toJson(const WorldProp& prop) {
    Json::Object object = {{"model", Json{prop.model.text()}}, {"place", toJson(prop.position)}};
    if (prop.turn.x != 0 || prop.turn.y != 0 || prop.turn.z != 0) {
        object.emplace_back("turn", toJson(prop.turn));
    }
    if (prop.scale.x != 1 || prop.scale.y != 1 || prop.scale.z != 1) {
        object.emplace_back("scale", toJson(prop.scale));
    }
    return Json{std::move(object)};
}

Json toJson(const WorldZone& zone) {
    Json::Object object = {{"name", Json{zone.id.text()}},
                           {"shape", Json{std::string(CYLINDER)}},
                           {"place", toJson(zone.position)},
                           {"radius", Json{rounded(zone.radius)}},
                           {"height", Json{rounded(zone.height)}}};
    object.insert(object.end(), zone.more.begin(), zone.more.end());
    return Json{std::move(object)};
}

Json toJson(const WorldRoad& road) {
    Json::List points;
    for (const RoadPoint& point : road.points) {
        Json json = toJson(point.position);
        if (point.lift != 0) {
            std::get<Json::List>(json.value).push_back(Json{rounded(point.lift)});
        }
        points.push_back(std::move(json));
    }
    Json::Object object = {{"name", Json{road.name}}, {"points", Json{std::move(points)}}};
    for (const auto& [name, hook] : {std::pair("start_hook", &road.start_hook), std::pair("end_hook", &road.end_hook)}) {
        if (*hook) {
            Json::Object json;
            if (!(*hook)->road.empty()) {
                json.emplace_back("road", Json{(*hook)->road});
            }
            json.emplace_back("straight", Json{rounded((*hook)->straight)});
            object.emplace_back(name, Json{std::move(json)});
        }
    }
    if (road.lamps) {
        object.emplace_back("lamps", Json{Json::Object{{"every", Json{rounded(road.lamps->every)}},
                                                       {"sides", Json{std::string(LAMP_SIDES_NAMES[static_cast<std::size_t>(road.lamps->sides)])}},
                                                       {"model", Json{road.lamps->model.text()}}}});
    }
    object.emplace_back("loop", Json{road.is_loop});
    object.emplace_back("race", Json{road.is_race});
    object.emplace_back("width", Json{rounded(road.width)});
    if (road.look != RoadLook::AUTOMATIC) {
        object.emplace_back("look", Json{std::string(LOOK_NAMES[static_cast<std::size_t>(road.look)])});
    }
    object.emplace_back("color", Json{colorText(road.color)});
    object.emplace_back("line_color", Json{colorText(road.line_color)});
    object.emplace_back("middle", Json{std::string(MIDDLE_NAMES[static_cast<std::size_t>(road.middle)])});
    object.emplace_back("edge_lines", Json{road.has_edge_lines});
    return Json{std::move(object)};
}

}  // namespace

TextId RoadLamps::usualModel() { return *TextId::parse("base:model_street_lamp_arm_1"); }

Quat WorldProp::rotation() const { return RR_eulerToQuat({turn.x * RADIANS, turn.y * RADIANS, turn.z * RADIANS}); }

void WorldProp::setRotation(const Quat& rotation) {
    const Vec3f euler = RR_axesToEuler(RR_quatToAxes(rotation));
    turn = {euler.x / RADIANS, euler.y / RADIANS, euler.z / RADIANS};
    for (float Vec3f::*const axis : {&Vec3f::x, &Vec3f::y, &Vec3f::z}) {
        turn.*axis = std::round(turn.*axis * 100) / 100 + 0.0f;  // no -0
    }
}

std::optional<WorldFile> readWorld(std::string_view text, std::vector<std::string>& problems) {
    std::string error;
    const std::optional<Json> json = parseJson(text, error);
    if (!json) {
        problems.push_back(error);
        return std::nullopt;
    }
    try {
        const Members members(*json, "the file");
        WorldFile world;
        const auto readAll = [&](const char* name, std::size_t most, auto& good, Json::List& broken, const auto& readOne) {
            const Json::List* const list = members.get<Json::List>(name);
            if (list == nullptr) {
                return;
            }
            if (list->size() > most) {
                members.fail(std::format("more than {} {}", most, name));
            }
            for (std::size_t i = 0; i < list->size(); i++) {
                try {
                    good.push_back(readOne((*list)[i], i + 1));
                } catch (const WrongWorld& wrong) {
                    problems.emplace_back(wrong.what());
                    broken.push_back((*list)[i]);
                }
            }
        };
        readAll("objects", WorldFile::MOST_OBJECTS, world.objects, world.broken_objects, readObject);
        readAll("props", WorldFile::MOST_PROPS, world.props, world.broken_props, readProp);
        readAll("roads", WorldFile::MOST_ROADS, world.roads, world.broken_roads, readRoad);
        readAll("zones", WorldFile::MOST_ZONES, world.zones, world.broken_zones, readZone);
        readAll("races", WorldFile::MOST_RACES, world.races, world.broken_races, readRace);
        for (const auto& [name, value] : *json->as<Json::Object>()) {
            if (name != "races" && name != "props" && name != "roads" && name != "objects" && name != "zones") {
                problems.push_back("the file: unknown entry '" + name.substr(0, LONGEST_NAME) + "'");
                world.unknown.emplace_back(name, value);
            }
        }
        return world;
    } catch (const WrongWorld& wrong) {
        problems.emplace_back(wrong.what());
        return std::nullopt;
    }
}

std::string writeWorld(const WorldFile& world) {
    const auto listOf = [](const auto& good, const Json::List& broken, const auto& write) {
        Json::List list;
        std::ranges::transform(good, std::back_inserter(list), write);
        list.insert(list.end(), broken.begin(), broken.end());
        return Json{std::move(list)};
    };
    Json::Object file;
    if (!world.objects.empty() || !world.broken_objects.empty()) {
        file.emplace_back("objects", listOf(world.objects, world.broken_objects, [](const WorldModel& object) { return object.look; }));
    }
    file.emplace_back("props", listOf(world.props, world.broken_props, [](const WorldProp& prop) { return toJson(prop); }));
    file.emplace_back("roads", listOf(world.roads, world.broken_roads, [](const WorldRoad& road) { return toJson(road); }));
    if (!world.zones.empty() || !world.broken_zones.empty()) {
        file.emplace_back("zones", listOf(world.zones, world.broken_zones, [](const WorldZone& zone) { return toJson(zone); }));
    }
    if (!world.races.empty() || !world.broken_races.empty()) {
        file.emplace_back("races", listOf(world.races, world.broken_races, [](const WorldRace& race) { return toJson(race); }));
    }
    file.insert(file.end(), world.unknown.begin(), world.unknown.end());
    return writeJson(Json{std::move(file)});
}
