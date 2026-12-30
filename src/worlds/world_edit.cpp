#include "world_edit.hpp"

#include <algorithm>
#include <cmath>
#include <system_error>

#include "debug/log.hpp"
#include "game/core/angles.hpp"
#include "mods/mod.hpp"
#include "mods/mod_folders.hpp"

namespace fs = std::filesystem;

namespace {

// The file has no room for things farther away.
Vec3f within(const Vec3f& place) {
    constexpr float MOST = WorldFile::FARTHEST;
    return {std::clamp(place.x, -MOST, MOST), std::clamp(place.y, -MOST, MOST), std::clamp(place.z, -MOST, MOST)};
}

std::set<std::size_t> pointsOf(const WorldFile& world, const EditSelection& selection) {
    if (!selection.road || !selection.points.empty()) {
        return selection.points;
    }
    std::set<std::size_t> all;
    for (std::size_t i = 0; i < world.roads[*selection.road].points.size(); i++) {
        all.insert(i);
    }
    return all;
}

std::set<std::size_t> racePointsOf(const WorldFile& world, const EditSelection& selection) {
    if (!selection.race || !selection.race_points.empty()) {
        return selection.race_points;
    }
    std::set<std::size_t> all;
    for (std::size_t i = 0; i < world.races[*selection.race].points.size(); i++) {
        all.insert(i);
    }
    return all;
}

// `to` is only used across the ground. A prop or a zone.
template <typename Thing>
void putAt(Thing& prop, const Vec3f& to, const GroundHeight& ground, float rise) {
    const std::optional<float> before = ground(prop.position.x, prop.position.y, prop.position.z);
    const std::optional<float> now = ground(to.x, to.y, prop.position.z + rise);
    prop.position = {to.x, to.y, prop.position.z + (before && now ? *now - *before : 0)};
}
void putPoint(RoadPoint& point, const Vec3f& to, const GroundHeight& ground, float rise) {
    point.position = {to.x, to.y, ground(to.x, to.y, point.position.z + rise).value_or(point.position.z)};
}

// An end that is moved or deleted isn't at the other road's edge any more.
void letGo(WorldRoad& road, const std::set<std::size_t>& points) {
    if (points.contains(0)) {
        road.start_hook.reset();
    }
    if (!road.points.empty() && points.contains(road.points.size() - 1)) {
        road.end_hook.reset();
    }
}

// The ends of other roads that are hooked onto this one go with it.
template <typename Move>
void moveHookedOnto(WorldFile& world, const std::string& name, const Move& move) {
    for (WorldRoad& road : world.roads) {
        if (road.start_hook && road.start_hook->road == name && !road.points.empty()) {
            move(road.points.front());
        }
        if (road.end_hook && road.end_hook->road == name && !road.points.empty()) {
            move(road.points.back());
        }
    }
}

template <typename Change>
void changePlaces(WorldFile& world, const EditSelection& selection, const GroundHeight& ground, const Change& change, float rise = 0) {
    for (const std::size_t number : selection.props) {
        putAt(world.props[number], within(change(world.props[number].position)), ground, rise);
    }
    for (const std::size_t number : selection.zones) {
        putAt(world.zones[number], within(change(world.zones[number].position)), ground, rise);
    }
    for (const std::size_t number : racePointsOf(world, selection)) {
        Vec3f& point = world.races[*selection.race].points[number];
        const Vec3f to = within(change(point));
        point = {to.x, to.y, ground(to.x, to.y, point.z + rise).value_or(point.z)};
    }
    const std::set<std::size_t> points = pointsOf(world, selection);
    for (const std::size_t number : points) {
        RoadPoint& point = world.roads[*selection.road].points[number];
        putPoint(point, within(change(point.position)), ground, rise);
    }
    if (selection.road) {
        letGo(world.roads[*selection.road], points);
        if (selection.points.empty()) {
            moveHookedOnto(world, world.roads[*selection.road].name, [&](RoadPoint& point) { putPoint(point, within(change(point.position)), ground, rise); });
        }
    }
}

// Of roads, which hooks find by their names, or of races.
template <typename Thing>
std::string freeName(const std::vector<Thing>& things, const std::string& name) {
    std::string free = name;
    for (int number = 2; std::ranges::find(things, free, &Thing::name) != things.end(); number++) {
        const std::string behind = " " + std::to_string(number);
        free = name.substr(0, WorldRoad::LONGEST_NAME - behind.size()) + behind;
    }
    return free;
}

std::size_t countOf(const WorldFile& world, const EditSelection& selection) { return selection.props.size() + selection.zones.size() + pointsOf(world, selection).size() + racePointsOf(world, selection).size(); }

}  // namespace

void tidy(EditSelection& selection, const WorldFile& world) {
    std::erase_if(selection.props, [&](std::size_t number) { return number >= world.props.size(); });
    std::erase_if(selection.zones, [&](std::size_t number) { return number >= world.zones.size(); });
    if (selection.road && *selection.road >= world.roads.size()) {
        selection.road.reset();
    }
    if (selection.race && *selection.race >= world.races.size()) {
        selection.race.reset();
    }
    std::erase_if(selection.race_points, [&](std::size_t number) { return !selection.race || number >= world.races[*selection.race].points.size(); });
    std::erase_if(selection.points, [&](std::size_t number) { return !selection.road || number >= world.roads[*selection.road].points.size(); });
}

std::optional<Vec3f> middleOf(const WorldFile& world, const EditSelection& selection) {
    Vec3f sum;
    for (const std::size_t number : selection.props) {
        sum = RR_vec3Add(sum, world.props[number].position);
    }
    for (const std::size_t number : selection.zones) {
        sum = RR_vec3Add(sum, world.zones[number].position);
    }
    for (const std::size_t number : pointsOf(world, selection)) {
        const RoadPoint& point = world.roads[*selection.road].points[number];
        sum = RR_vec3Add(sum, {point.position.x, point.position.y, point.position.z + point.lift});
    }
    for (const std::size_t number : racePointsOf(world, selection)) {
        sum = RR_vec3Add(sum, world.races[*selection.race].points[number]);
    }
    const std::size_t count = countOf(world, selection);
    return count > 0 ? std::optional(RR_vec3Scale(sum, 1 / static_cast<float>(count))) : std::nullopt;
}

void moveSelected(WorldFile& world, const EditSelection& selection, const Vec3f& way, const GroundHeight& ground, float rise) {
    if (way.x != 0 || way.y != 0) {
        changePlaces(world, selection, ground, [&](const Vec3f& place) { return RR_vec3Add(place, way); }, rise);
    }
    for (const std::size_t number : selection.props) {
        Vec3f& place = world.props[number].position;
        place = within(RR_vec3Add(place, {0, 0, way.z}));
    }
    for (const std::size_t number : selection.zones) {
        Vec3f& place = world.zones[number].position;
        place = within(RR_vec3Add(place, {0, 0, way.z}));
    }
    for (const std::size_t number : pointsOf(world, selection)) {
        float& lift = world.roads[*selection.road].points[number].lift;
        lift = std::clamp(lift + way.z, 0.0f, WorldFile::HIGHEST_LIFT);
    }
}

void turnSelected(WorldFile& world, const EditSelection& selection, const Vec3f& middle, const Vec3f& axis, float degrees, const GroundHeight& ground) {
    const float angle = degrees * PI / 180;
    if (axis.z != 0 && countOf(world, selection) > 1) {
        changePlaces(world, selection, ground, [&](const Vec3f& place) {
            const Vec2f way = RR_vec2Rotate({place.x - middle.x, place.y - middle.y}, angle * axis.z);
            return Vec3f{middle.x + way.x, middle.y + way.y, place.z};
        });
    }
    for (const std::size_t number : selection.props) {
        WorldProp& prop = world.props[number];
        if (axis.z != 0 && prop.turn.x == 0 && prop.turn.y == 0) {
            prop.turn.z = std::remainder(prop.turn.z + degrees * axis.z, 360.0f);  // stays a round number
        } else {
            prop.setRotation(RR_quatNormalize(RR_quatMul(RR_quatFromAxisAngle(axis, angle), prop.rotation())));
        }
    }
}

void scaleSelected(WorldFile& world, const EditSelection& selection, const Vec3f& middle, const Vec3f& factors, const GroundHeight& ground) {
    const bool is_even = factors.x == factors.y && factors.y == factors.z;
    if (is_even && countOf(world, selection) > 1) {
        changePlaces(world, selection, ground,
                     [&](const Vec3f& place) { return Vec3f{middle.x + (place.x - middle.x) * factors.x, middle.y + (place.y - middle.y) * factors.x, place.z}; });
    }
    const auto scaled = [](float scale, float factor) { return std::clamp(scale * std::fabs(factor), WorldFile::SMALLEST, WorldFile::LARGEST); };
    for (const std::size_t number : selection.props) {
        Vec3f& scale = world.props[number].scale;
        scale = {scaled(scale.x, factors.x), scaled(scale.y, factors.y), scaled(scale.z, factors.z)};
    }
    const float across = std::fabs(factors.x == 1 ? factors.y : factors.x);
    for (const std::size_t number : selection.zones) {
        WorldZone& zone = world.zones[number];
        zone.radius = std::clamp(zone.radius * across, WorldZone::SMALLEST, WorldZone::LARGEST);
        zone.height = std::clamp(zone.height * std::fabs(factors.z), WorldZone::SMALLEST, WorldZone::LARGEST);
    }
}

void deleteSelected(WorldFile& world, EditSelection& selection) {
    for (auto number = selection.props.rbegin(); number != selection.props.rend(); ++number) {
        world.props.erase(world.props.begin() + static_cast<std::ptrdiff_t>(*number));
    }
    for (auto number = selection.zones.rbegin(); number != selection.zones.rend(); ++number) {
        world.zones.erase(world.zones.begin() + static_cast<std::ptrdiff_t>(*number));
    }
    if (selection.road) {
        letGo(world.roads[*selection.road], selection.points);
        std::vector<RoadPoint>& points = world.roads[*selection.road].points;
        for (auto number = selection.points.rbegin(); number != selection.points.rend(); ++number) {
            points.erase(points.begin() + static_cast<std::ptrdiff_t>(*number));
        }
        if (selection.points.empty() || points.empty()) {
            const std::string name = world.roads[*selection.road].name;
            world.roads.erase(world.roads.begin() + static_cast<std::ptrdiff_t>(*selection.road));
            for (WorldRoad& road : world.roads) {
                for (std::optional<RoadHook>* const hook : {&road.start_hook, &road.end_hook}) {
                    if (*hook && (*hook)->road == name) {
                        hook->reset();
                    }
                }
            }
        }
    }
    if (selection.race) {
        std::vector<Vec3f>& points = world.races[*selection.race].points;
        for (auto number = selection.race_points.rbegin(); number != selection.race_points.rend(); ++number) {
            points.erase(points.begin() + static_cast<std::ptrdiff_t>(*number));
        }
        if (selection.race_points.empty()) {
            world.races.erase(world.races.begin() + static_cast<std::ptrdiff_t>(*selection.race));
        }
    }
    selection = {};
}

bool copySelected(WorldFile& world, EditSelection& selection) {
    const bool copies_road = selection.road && selection.points.empty(), copies_race = selection.race && selection.race_points.empty();
    if (world.props.size() + selection.props.size() > WorldFile::MOST_PROPS || world.zones.size() + selection.zones.size() > WorldFile::MOST_ZONES || (copies_road && world.roads.size() >= WorldFile::MOST_ROADS) ||
        (copies_race && world.races.size() >= WorldFile::MOST_RACES)) {
        return false;
    }
    EditSelection copies;
    for (const std::size_t number : selection.props) {
        copies.props.insert(world.props.size());
        const WorldProp copy = world.props[number];
        world.props.push_back(copy);
    }
    for (const std::size_t number : selection.zones) {
        copies.zones.insert(world.zones.size());
        const WorldZone copy = world.zones[number];
        world.zones.push_back(copy);
    }
    if (copies_road) {
        copies.road = world.roads.size();
        WorldRoad copy = world.roads[*selection.road];
        copy.name = freeName(world.roads, copy.name);
        world.roads.push_back(copy);
    }
    if (copies_race) {
        copies.race = world.races.size();
        WorldRace copy = world.races[*selection.race];
        copy.name = freeName(world.races, copy.name);
        world.races.push_back(copy);
    }
    if (copies.isEmpty()) {
        return false;
    }
    selection = std::move(copies);
    return true;
}

// --- The document ---

WorldDocument::WorldDocument(fs::path mods) : m_folder(std::move(mods)) {
    findMods();
    const auto first = std::ranges::find_if(m_mods, [](const Place& place) { return place.has_world && !place.packed_world; });
    m_mod = first != m_mods.end() ? static_cast<std::size_t>(first - m_mods.begin()) : m_mods.size() - 1;
    open();
}

void WorldDocument::findMods() {
    std::error_code error;
    for (const ModFolder& mod : writableMods(m_folder, FIRST_MOD)) {
        m_mods.push_back({mod.id, mod.folder, mod.is_new, fs::exists(mod.folder / WORLD_FILE, error)});
    }
    std::vector<std::string> problems;
    for (Mod& mod : hasPackedMods(m_folder) ? readMods(m_folder, problems) : std::vector<Mod>()) {
        if (const auto world = mod.files.find(WORLD_FILE); mod.is_packed && mod.info.kind == ModKind::GAMEPLAY && world != mod.files.end()) {
            m_mods.insert(m_mods.end() - 1, {mod.info.id, m_folder / mod.place, false, true, std::move(world->second)});  // before the new one
        }
    }
}

void WorldDocument::open() {
    m_world = {};
    m_problem.clear();
    m_is_unreadable = false;
    m_undo.clear();
    m_redo.clear();
    m_revision++;
    if (m_mods[m_mod].has_world) {
        std::vector<std::string> problems;
        std::optional<WorldFile> world = readWorld(isLocked() ? *m_mods[m_mod].packed_world : readModFile(m_mods[m_mod].folder / WORLD_FILE), problems);
        m_is_unreadable = !world;
        m_world = std::move(world).value_or(WorldFile());
        for (const std::string& problem : problems) {
            LOG_ERROR("worlds", "{}/{}: {}", mod(), WORLD_FILE, problem);
        }
        m_problem = problems.empty() ? "" : problems.front();
    }
    m_saved = writeWorld(m_world);
}

void WorldDocument::openNext(int direction) {
    m_mod = (m_mod + (direction < 0 ? m_mods.size() - 1 : 1)) % m_mods.size();
    open();
}

bool WorldDocument::save() {
    if (m_is_unreadable || isLocked()) {
        return false;
    }
    Place& place = m_mods[m_mod];
    if (place.is_new && !makeMod({place.id, place.folder, true})) {
        return false;
    }
    const std::string text = writeWorld(m_world);
    std::vector<std::string> problems;
    if (const std::optional<WorldFile> again = readWorld(text, problems); !again || writeWorld(*again) != text || again->props.size() != m_world.props.size() || again->zones.size() != m_world.zones.size() || again->races.size() != m_world.races.size()) {
        LOG_ERROR("worlds", "{}/{} isn't written, as it couldn't be read again: {}", place.id, WORLD_FILE, problems.empty() ? "" : problems.front());
        return false;
    }
    if (!writeModFile(place.folder / WORLD_FILE, text)) {
        LOG_ERROR("worlds", "can't write {}/{}", place.id, WORLD_FILE);
        return false;
    }
    m_saved = text;
    place.has_world = true;
    if (place.is_new) {
        const std::string id = place.id;
        m_mods.clear();
        findMods();
        m_mod = static_cast<std::size_t>(std::ranges::find(m_mods, id, &Place::id) - m_mods.begin()) % m_mods.size();
    }
    return true;
}

void WorldDocument::change(WorldFile world) {
    if (isLocked()) {
        return;
    }
    constexpr std::size_t MOST_STEPS = 200;
    m_undo.push_back(std::move(m_world));
    if (m_undo.size() > MOST_STEPS) {
        m_undo.erase(m_undo.begin());
    }
    m_redo.clear();
    show(std::move(world));
}

void WorldDocument::show(WorldFile world) {
    if (isLocked()) {
        return;
    }
    m_world = std::move(world);
    m_revision++;
}

bool WorldDocument::undo() {
    if (m_undo.empty()) {
        return false;
    }
    m_redo.push_back(std::move(m_world));
    show(std::move(m_undo.back()));
    m_undo.pop_back();
    return true;
}

bool WorldDocument::redo() {
    if (m_redo.empty()) {
        return false;
    }
    m_undo.push_back(std::move(m_world));
    show(std::move(m_redo.back()));
    m_redo.pop_back();
    return true;
}
