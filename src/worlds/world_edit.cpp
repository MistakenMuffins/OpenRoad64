#include "world_edit.hpp"

#include <algorithm>
#include <cmath>
#include <fstream>
#include <iterator>
#include <system_error>

#include "core/json.hpp"
#include "debug/log.hpp"
#include "game/core/angles.hpp"
#include "mods/mod.hpp"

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

// `to` is only used across the ground. A prop or a zone.
template <typename Thing>
void putAt(Thing& prop, const Vec3f& to, const GroundHeight& ground) {
    const std::optional<float> before = ground(prop.position.x, prop.position.y, prop.position.z);
    const std::optional<float> now = ground(to.x, to.y, prop.position.z);
    prop.position = {to.x, to.y, prop.position.z + (before && now ? *now - *before : 0)};
}
void putPoint(RoadPoint& point, const Vec3f& to, const GroundHeight& ground) {
    point.position = {to.x, to.y, ground(to.x, to.y, point.position.z).value_or(point.position.z)};
}

template <typename Change>
void changePlaces(WorldFile& world, const EditSelection& selection, const GroundHeight& ground, const Change& change) {
    for (const std::size_t number : selection.props) {
        putAt(world.props[number], within(change(world.props[number].position)), ground);
    }
    for (const std::size_t number : selection.zones) {
        putAt(world.zones[number], within(change(world.zones[number].position)), ground);
    }
    for (const std::size_t number : pointsOf(world, selection)) {
        RoadPoint& point = world.roads[*selection.road].points[number];
        putPoint(point, within(change(point.position)), ground);
    }
}

std::size_t countOf(const WorldFile& world, const EditSelection& selection) { return selection.props.size() + selection.zones.size() + pointsOf(world, selection).size(); }

std::string readText(const fs::path& path) {
    std::ifstream file(path, std::ios::binary);
    return {std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>()};
}

// First beside it, so that a full disk doesn't cost what was there.
bool writeText(const fs::path& path, const std::string& text) {
    fs::path unfinished = path;
    unfinished += ".new";
    std::ofstream file(unfinished, std::ios::binary);
    file << text;
    file.close();
    std::error_code error;
    if (file) {
        fs::rename(unfinished, path, error);
    }
    return file && !error;
}

}  // namespace

void tidy(EditSelection& selection, const WorldFile& world) {
    std::erase_if(selection.props, [&](std::size_t number) { return number >= world.props.size(); });
    std::erase_if(selection.zones, [&](std::size_t number) { return number >= world.zones.size(); });
    if (selection.road && *selection.road >= world.roads.size()) {
        selection.road.reset();
    }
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
    const std::size_t count = countOf(world, selection);
    return count > 0 ? std::optional(RR_vec3Scale(sum, 1 / static_cast<float>(count))) : std::nullopt;
}

void moveSelected(WorldFile& world, const EditSelection& selection, const Vec3f& way, const GroundHeight& ground) {
    if (way.x != 0 || way.y != 0) {
        changePlaces(world, selection, ground, [&](const Vec3f& place) { return RR_vec3Add(place, way); });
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
        std::vector<RoadPoint>& points = world.roads[*selection.road].points;
        for (auto number = selection.points.rbegin(); number != selection.points.rend(); ++number) {
            points.erase(points.begin() + static_cast<std::ptrdiff_t>(*number));
        }
        if (selection.points.empty() || points.empty()) {
            world.roads.erase(world.roads.begin() + static_cast<std::ptrdiff_t>(*selection.road));
        }
    }
    selection = {};
}

bool copySelected(WorldFile& world, EditSelection& selection) {
    const bool copies_road = selection.road && selection.points.empty();
    if (world.props.size() + selection.props.size() > WorldFile::MOST_PROPS || world.zones.size() + selection.zones.size() > WorldFile::MOST_ZONES || (copies_road && world.roads.size() >= WorldFile::MOST_ROADS)) {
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
        const WorldRoad copy = world.roads[*selection.road];
        world.roads.push_back(copy);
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
    std::vector<fs::path> folders;
    std::error_code error;
    for (fs::directory_iterator entry(m_folder, error); !error && entry != fs::directory_iterator(); entry.increment(error)) {
        if (entry->symlink_status(error).type() == fs::file_type::directory) {
            folders.push_back(entry->path());
        }
    }
    std::ranges::sort(folders);
    std::set<std::string> taken;
    for (const fs::path& folder : folders) {
        std::string problem;
        const std::optional<Json> json = parseJson(readText(folder / "mod.json"), problem);
        const Json* const id = json ? json->find("id") : nullptr;
        const Json* const kind = json ? json->find("kind") : nullptr;
        if (id == nullptr || id->as<std::string>() == nullptr) {
            continue;
        }
        taken.insert(*id->as<std::string>());
        const bool is_gameplay = kind == nullptr || kind->as<std::string>() == nullptr || *kind->as<std::string>() == "gameplay";
        if (is_gameplay && *id->as<std::string>() != "base") {
            m_mods.push_back({*id->as<std::string>(), folder, false, fs::exists(folder / WORLD_FILE, error)});
        }
    }
    if (std::ranges::any_of(fs::directory_iterator(m_folder, error), [](const fs::directory_entry& entry) { return entry.path().extension() == PACKED_MOD_ENDING; })) {
        std::vector<std::string> problems;
        for (Mod& mod : readMods(m_folder, problems)) {
            taken.insert(mod.info.id);
            if (const auto world = mod.files.find(WORLD_FILE); mod.is_packed && mod.info.kind == ModKind::GAMEPLAY && world != mod.files.end()) {
                m_mods.push_back({mod.info.id, m_folder / mod.place, false, true, std::move(world->second)});
            }
        }
    }
    // The next free name.
    std::string name = FIRST_MOD;
    for (int number = 2; taken.contains(name) || fs::exists(m_folder / name, error); number++) {
        name = std::string(FIRST_MOD) + "_" + std::to_string(number);
    }
    m_mods.push_back({name, m_folder / name, true});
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
        std::optional<WorldFile> world = readWorld(isLocked() ? *m_mods[m_mod].packed_world : readText(m_mods[m_mod].folder / WORLD_FILE), problems);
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
    std::error_code error;
    if (place.is_new) {
        fs::create_directories(place.folder, error);
        const Json description = {Json::Object{{"id", Json{place.id}}, {"version", Json{1.0}}, {"name", Json{place.id}}, {"kind", Json{std::string("gameplay")}}}};
        if (error || !writeText(place.folder / "mod.json", writeJson(description))) {
            LOG_ERROR("worlds", "can't write the mod {}: {}", place.id, error.message());
            return false;
        }
    }
    const std::string text = writeWorld(m_world);
    std::vector<std::string> problems;
    if (const std::optional<WorldFile> again = readWorld(text, problems); !again || writeWorld(*again) != text || again->props.size() != m_world.props.size() || again->zones.size() != m_world.zones.size()) {
        LOG_ERROR("worlds", "{}/{} isn't written, as it couldn't be read again: {}", place.id, WORLD_FILE, problems.empty() ? "" : problems.front());
        return false;
    }
    if (!writeText(place.folder / WORLD_FILE, text)) {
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
