#include "world_editor.hpp"

#include <algorithm>
#include <cmath>
#include <format>
#include <utility>

#include "assets/model_places.hpp"
#include "core/lang.hpp"
#include "debug/log.hpp"
#include "debug/watchdog.hpp"
#include "game/core/angles.hpp"
#include "menu/menu_style.hpp"
#include "program/object_files.hpp"
#include "race_view/race_view.hpp"
#include "race_view/daylight.hpp"
#include "race_view/figures.hpp"
#include "worlds/added_props.hpp"
#include "worlds/road_ground.hpp"
#include "worlds/world_rays.hpp"

namespace {

constexpr float PANEL_WIDTH = 440;
constexpr float SPEEDS[] = {5, 10, 20, 40, 80, 160, 320, 640};
constexpr Rgba SELECTED = {1, 0.62f, 0.1f, 1}, POINTED = {1, 0.95f, 0.75f, 1}, NOT_OURS = {0.35f, 0.75f, 1, 1};
constexpr float ZONES_SEEN = 3000;  // metres

Vec3d precise(const Vec3f& place) { return {place.x, place.y, place.z}; }
Rgba times(const Rgba& color, float part) { return {color.red * part, color.green * part, color.blue * part, color.alpha}; }
DrawColor drawColor(const Rgba& color, float alpha = 1) { return {color.red, color.green, color.blue, alpha}; }

// "base:model_car_taxi": car taxi. These are names for makers of mods, and in no language file.
std::string nameOf(const TextId& id) {
    std::string name = objectFileName(id);
    name.erase(name.find('.'));
    std::ranges::replace(name, '_', ' ');
    return id.mod() == "base" ? name : name + " (" + std::string(id.mod()) + ")";
}

Instance instanceOf(const Drawing& drawing, const SceneryItem& item) {
    Instance thing;
    thing.model = drawing.uploaded.model(item.model);
    thing.position = precise(item.position);
    thing.rotation = item.faces_camera ? Quat{} : item.rotation;
    thing.faces_eye = item.faces_camera;
    thing.scale = item.scale;
    thing.ignores_light = drawing.assets.ignore_light.contains(item.model);
    return thing;
}

// Not the lights of a vehicle, and not a glow alone, which can be on the top of a tower.
bool isLampLight(const ObjectLight& light) { return light.kind == LightKind::STREET || light.kind == LightKind::LANTERN || isSignal(light.kind); }

// How far along the ray the thing is.
std::optional<float> meetItem(const Drawing& drawing, const SceneryItem& item, const ViewRay& ray) {
    const Model* const model = drawing.assets.models.find(item.model);
    if (model == nullptr || model->levels.empty()) {
        return std::nullopt;
    }
    const float scale = std::max({item.scale.x, item.scale.y, item.scale.z});
    const float reach = std::max(RR_vec3Length(model->lowest), RR_vec3Length(model->highest)) * scale;
    const Vec3f way = RR_vec3Sub(item.position, ray.from);
    const float beside = RR_vec3Length(RR_vec3Reject(way, ray.direction));
    if (beside > reach || RR_vec3Dot(way, ray.direction) < -reach) {
        return std::nullopt;
    }
    Quat back = item.rotation;
    if (item.faces_camera) {
        back = RR_quatFromAxisAngle({0, 0, 1}, std::atan2(-way.y, -way.x));
    }
    back = {-back.x, -back.y, -back.z, back.w};
    const auto toModel = [&](const Vec3f& vector) {
        const Vec3f turned = RR_quatRotate(back, vector);
        return Vec3f{turned.x / item.scale.x, turned.y / item.scale.y, turned.z / item.scale.z};
    };
    Vec3f direction = toModel(ray.direction);
    const float stretch = RR_vec3Normalize(direction);  // so many of the model's metres is one of ours
    const std::vector<ModelHit> hits = hitsOf(*model, toModel(RR_vec3Negate(way)), direction);
    return hits.empty() ? std::nullopt : std::optional(hits.front().distance / stretch);
}

std::optional<float> meetRoad(const RoadMesh& road, const ViewRay& ray) {
    const Vec3f from = RR_vec3Sub(ray.from, road.origin);
    std::optional<float> nearest;
    for (std::size_t i = 0; i + 2 < road.indices.size(); i += 3) {
        const Vec3f& a = road.vertices[road.indices[i]].position;
        const Vec3f ab = RR_vec3Sub(road.vertices[road.indices[i + 1]].position, a), ac = RR_vec3Sub(road.vertices[road.indices[i + 2]].position, a);
        const Vec3f across = RR_vec3Cross(ray.direction, ac);
        const float facing = RR_vec3Dot(ab, across);
        if (facing < 1e-9f) {
            continue;
        }
        const Vec3f from_a = RR_vec3Sub(from, a), up = RR_vec3Cross(from_a, ab);
        const float u = RR_vec3Dot(from_a, across) / facing, v = RR_vec3Dot(ray.direction, up) / facing, distance = RR_vec3Dot(ac, up) / facing;
        if (u >= 0 && v >= 0 && u + v <= 1 && distance > 0 && (!nearest || distance < *nearest)) {
            nearest = distance;
        }
    }
    return nearest;
}

float apart(SDL_FPoint a, SDL_FPoint b) { return std::hypot(a.x - b.x, a.y - b.y); }

Zone zoneOf(const WorldZone& zone) { return {zone.id, zone.position, zone.radius, zone.height}; }

}  // namespace

WorldEditor::WorldEditor(Drawing& drawing, const Settings& settings, const std::filesystem::path& mods, SDL_Window* window)
    : m_drawing(drawing),
      m_settings(settings),
      m_letters(*drawing.renderer),
      m_pictures(drawing, settings),
      m_window(*drawing.renderer, m_letters, m_pictures, {.title = "Open Road 64", .place = std::nullopt, .vsync = settings.vsync}, window),
      m_outlines(drawing),
      m_mods_folder(mods),
      m_document(mods) {
    openMods();
    // Night is only seen with the sunlight on, whatever the player has.
    RenderSettings shown = renderSettings(settings);
    shown.has_sunlight = true;
    shown.aspect_ratio = FILLS_WINDOW;
    shown.draw_distance = DrawDistance::NO_LIMIT;
    drawing.renderer->setSettings(shown);
    SDL_ShowCursor();
    if (m_drawing.assets.tracks.size() > 0) {
        const TrackPlace start = m_drawing.assets.tracks.begin()->value.start;
        const Vec3f place = {start.x, start.y, groundHeight(start.x, start.y, 0).value_or(0)};
        m_camera.lookFrom(place, 60, start.heading, -0.35f);
    }
}

WorldEditor::~WorldEditor() {
    setFlying(false);
    search(false);
    useWorlds(m_drawing, {});
    m_drawing.renderer->setSettings(renderSettings(m_settings));
}

void WorldEditor::openMods() {
    std::vector<std::string> problems;
    const std::vector<Mod> mods = orderMods(readMods(m_mods_folder, problems), problems);
    m_worlds = worldsWithAllModels(mods);
    m_effects = Effects(nullptr);  // those that fly now have pictures of before
    m_mod_effects = std::make_unique<ModModels>(*m_drawing.renderer, std::span<const ModModels::File>());
    m_mod_effects->addEffects(mods);
    m_emitters = ModelEmitters(&m_mod_effects->effects());
    for (const std::string& problem : problems) {
        LOG_WARNING("mods", "{}", problem);
    }
    if (std::ranges::find(m_worlds, m_document.mod(), &ModWorld::mod) == m_worlds.end()) {
        m_worlds.push_back({m_document.mod(), {}, 0, {}});
    }
    m_roads_drawn.clear();
    m_is_built = false;
    updateWorld();
    loadLists();
    m_message = m_document.problem().empty() ? "" : langText("world.broken", {{"reason", m_document.problem()}});
    isLocked();
}

// Everything that has a model and can stand beside the roads.
void WorldEditor::loadLists() {
    m_kinds.clear();
    m_kind.reset();
    m_scroll = 0;
    for (const ObjectKind& kind : m_drawing.assets.world.object_kinds) {
        const bool is_known = std::ranges::find(m_kinds, kind.model, &PropKind::model) != m_kinds.end();
        const Model* const model = m_drawing.assets.models.find(kind.model);
        if (!is_known && !kind.is_pickup && !kind.only_moves && model != nullptr && !model->levels.empty() && solidKindOf(m_drawing.assets.world, kind.model)) {
            // What is a lamp in the original stays one, whatever somebody does to its lights in the Object Editor.
            const bool is_of_base = kind.model.mod() == "base";
            const auto own = m_drawing.assets.object_lights.find(kind.model);
            const std::vector<ObjectLight> lights = is_of_base ? usualLights(kind.model, *model, m_drawing.assets.textures) : own != m_drawing.assets.object_lights.end() ? own->second : std::vector<ObjectLight>();
            m_kinds.push_back({kind.model, nameOf(kind.model), is_of_base ? static_cast<int>(kind.group) : GROUP_OF_MODS,
                               kind.group != ObjectGroup::VEHICLES && std::ranges::any_of(lights, isLampLight)});
        }
    }
    std::ranges::sort(m_kinds, {}, &PropKind::name);
}

std::string WorldEditor::ownerOf(const SceneryItem& item) const {
    const auto is_it = [&](const PlacedProp& prop) { return prop.model == item.model && RR_vec3Distance(prop.position, item.position) == 0; };
    const auto found = std::ranges::find_if(m_drawing.worlds.props, is_it);
    return found != m_drawing.worlds.props.end() ? found->mod : "";
}

// --- The world ---

// The roads as in a race, which needs a moment. While one is moved, only now and then.
void WorldEditor::updateWorld() {
    if (m_revision == m_document.revision() && m_is_built) {
        return;
    }
    if (m_operation && SDL_GetTicksNS() < m_next_roads_ns) {
        return;
    }
    m_revision = m_document.revision();
    WorldFile only_roads;
    only_roads.roads = m_document.world().roads;
    if (std::string text = writeWorld(only_roads); text != m_roads_drawn) {
        const Uint64 before = SDL_GetTicksNS();
        m_roads_drawn = std::move(text);
        std::vector<ModWorld> worlds = m_worlds;
        const auto ours = std::ranges::find(worlds, m_document.mod(), &ModWorld::mod);
        ours->world = std::move(only_roads);
        ours->checksum = ++m_roads_number;
        useWorlds(m_drawing, worlds);
        const Uint64 now = SDL_GetTicksNS();
        m_next_roads_ns = now + (now - before) * 4;
        m_is_built = false;
        m_lines.reset();
    }
}

// The part of the world that the camera is over: arenas in the air aren't seen from the island, as in a race.
void WorldEditor::updateArea() {
    const Vec3f eye = m_camera.eye(), focus = m_camera.focus();
    int area = m_drawing.assets.world.areaAt(eye.x, eye.y);
    area = area != WorldCell::NO_AREA ? area : m_drawing.assets.world.areaAt(focus.x, focus.y);
    if (area != WorldCell::NO_AREA && area != m_area) {
        m_area = area;
        m_is_built = false;
    }
    if (m_is_built) {
        return;
    }
    m_is_built = true;
    m_base = worldInstances(m_drawing, m_area, &m_moving_parts);
    m_originals.clear();
    m_lights.clear();
    m_lights_of_props.clear();
    for (const WorldCell& cell : m_drawing.assets.world.cells) {
        for (const SceneryItem& item : cell.scenery) {
            if (item.is_here && isShown(cell, m_area)) {
                m_originals.push_back(item);
            }
        }
    }
    std::vector<ModelId> ignoring;
    for (const TextId& id : m_drawing.assets.ignore_light) {
        ignoring.push_back(m_drawing.uploaded.model(id));
    }
    for (Instance& thing : m_base) {
        thing.ignores_light = std::ranges::find(ignoring, thing.model) != ignoring.end();
    }
    for (const SceneryItem& item : m_originals) {
        const auto lights = m_drawing.assets.object_lights.find(item.model);
        const Model* const model = m_drawing.assets.models.find(item.model);
        if (lights != m_drawing.assets.object_lights.end() && !lights->second.empty() && model != nullptr) {
            m_lights.push_back({RunningLights(lights->second, *model, m_drawing.assets.textures), {precise(item.position), item.rotation, model->lowest.z, item.scale, StandingParts::phaseAt(precise(item.position))}});
        }
    }
}

void WorldEditor::updateLines() {
    if (m_tab != Tab::RACES) {
        return;
    }
    if (m_races.empty() || m_races_of != m_roads_number) {
        m_races.clear();
        for (const auto& [id, track] : m_drawing.assets.tracks) {
            m_races.push_back({id, track.title});
        }
        m_races_of = m_roads_number;
    }
    if (m_selection.race) {
        updateRoute();
        return;
    }
    m_race = m_race && *m_race < m_races.size() ? m_race : std::nullopt;
    if (m_race && !m_lines) {
        m_lines = raceLines(m_drawing.assets, *m_drawing.assets.tracks.find(m_races[*m_race].id));
        if (!m_lines->path) {
            m_message = langText("world.no_way");
        }
    }
}

// What is drawn and what the physics knows are the same, but for roofs, which only the first has, and for our roads, which
// only the second has.
std::optional<float> WorldEditor::groundHeight(float x, float y, float z) const {
    constexpr float SAME = 2;  // metres
    const std::optional<WorldHit> drawn = standsOn(m_drawing.assets.world, x, y, z);
    const std::optional<GroundSample> ground = groundNear(m_drawing.assets.world, x, y, z);
    if (!drawn || !ground) {
        return drawn ? std::optional(drawn->position.z) : ground ? std::optional(ground->height) : std::nullopt;
    }
    const float a = std::fabs(drawn->position.z - z), b = std::fabs(ground->height - z);
    return a < SAME && b < SAME ? std::max(drawn->position.z, ground->height) : a < b ? drawn->position.z : ground->height;
}

std::optional<Vec3f> WorldEditor::groundUnder(SDL_FPoint mouse, std::optional<std::size_t> without_road) const {
    const ViewRay ray = m_camera.rayThrough(mouse);
    std::optional<float> nearest;
    if (const std::optional<WorldHit> ground = meetWorld(m_drawing.assets.world, ray.from, ray.direction)) {
        nearest = ground->distance;
    }
    for (const RoadMesh& road : m_drawing.worlds.roads) {
        if (without_road == road.number && road.mod == m_document.mod()) {
            continue;
        }
        if (const std::optional<float> met = meetRoad(road, ray); met && (!nearest || *met < *nearest)) {
            nearest = met;
        }
    }
    return nearest ? std::optional(RR_vec3Add(ray.from, RR_vec3Scale(ray.direction, *nearest))) : std::nullopt;
}

WorldEditor::Pointed WorldEditor::pointedAt(SDL_FPoint mouse) const {
    constexpr float NEAR = 16;  // layout units
    Pointed pointed;
    const WorldFile& world = m_document.world();
    // Zones are only for their own page, or everything inside of one would be out of reach. They are seen through all else.
    if (m_tab == Tab::ZONES) {
        const ViewRay ray = m_camera.rayThrough(mouse);
        const Vec3f end = RR_vec3Add(ray.from, RR_vec3Scale(ray.direction, ZONES_SEEN));
        float first = 1;
        const auto takeZone = [&](const WorldZone& zone, std::optional<std::size_t> number, const std::string& owner) {
            const std::optional<ZonePart> part = partInside(zoneOf(zone), ray.from, end);
            if (part && part->from > 0 && part->from < first) {  // not one that he is inside of
                first = part->from;
                pointed = {.zone = number, .owner = owner, .place = RR_vec3Add(ray.from, RR_vec3Scale(ray.direction, ZONES_SEEN * first))};
            }
        };
        for (std::size_t i = 0; i < world.zones.size(); i++) {
            takeZone(world.zones[i], i, "");
        }
        for (const ModWorld& other : m_worlds) {
            for (const WorldZone& zone : other.world.zones) {
                if (other.mod != m_document.mod()) {
                    takeZone(zone, std::nullopt, other.mod);
                }
            }
        }
        if (pointed.place) {
            return pointed;
        }
    }
    // Of a race only the points count: whatever is beside the road must not get in the way.
    if (isRaceOpen()) {
        float nearest = NEAR;
        const std::vector<Vec3f>& points = world.races[*m_selection.race].points;
        for (std::size_t i = 0; i < points.size(); i++) {
            const std::optional<SDL_FPoint> at = m_camera.onScreen(points[i]);
            if (at && apart(*at, mouse) < nearest) {
                nearest = apart(*at, mouse);
                pointed = {.race_point = i, .place = points[i]};
            }
        }
        if (!pointed.race_point) {
            pointed.place = groundUnder(mouse);
        }
        return pointed;
    }
    // The handles of the chosen road are over everything.
    if (m_selection.road) {
        float nearest = NEAR;
        const std::vector<RoadPoint>& points = world.roads[*m_selection.road].points;
        for (std::size_t i = 0; i < points.size(); i++) {
            const Vec3f place = RR_vec3Add(points[i].position, {0, 0, points[i].lift});
            const std::optional<SDL_FPoint> at = m_camera.onScreen(place);
            if (at && apart(*at, mouse) < nearest) {
                nearest = apart(*at, mouse);
                pointed = {.road = m_selection.road, .point = i, .place = place};
            }
        }
        if (pointed.point) {
            return pointed;
        }
    }
    const ViewRay ray = m_camera.rayThrough(mouse);
    float nearest = 1e9f;
    if (const std::optional<WorldHit> ground = meetWorld(m_drawing.assets.world, ray.from, ray.direction)) {
        nearest = ground->distance;
        pointed.place = ground->position;
    }
    const auto take = [&](const std::optional<float>& distance, const Pointed& what) {
        if (distance && *distance < nearest) {
            nearest = *distance;
            pointed = what;
            pointed.place = RR_vec3Add(ray.from, RR_vec3Scale(ray.direction, nearest));
        }
    };
    for (const RoadMesh& road : m_drawing.worlds.roads) {
        const bool is_ours = road.mod == m_document.mod();
        take(meetRoad(road, ray), {.road = is_ours ? std::optional(road.number) : std::nullopt, .owner = is_ours ? "" : road.mod});
    }
    for (const SceneryItem& item : m_originals) {
        take(meetItem(m_drawing, item, ray), {.original = item});
    }
    if (pointed.original) {
        pointed.owner = ownerOf(*pointed.original);
    }
    for (std::size_t i = 0; i < world.props.size(); i++) {
        if (const std::optional<int> kind = solidKindOf(m_drawing.assets.world, world.props[i].model)) {
            take(meetItem(m_drawing, sceneryOf(m_drawing.assets.world, *kind, world.props[i]), ray), {.prop = i});
        }
    }
    if (pointed.road && *pointed.road >= world.roads.size()) {
        pointed.road.reset();  // the drawing is a moment behind
    }
    return pointed;
}

// --- What one does ---

// A packed mod can't be changed; says so.
bool WorldEditor::isLocked() {
    if (m_document.isLocked()) {
        m_message = langText("world.locked", {{"mod", m_document.mod()}});
    }
    return m_document.isLocked();
}

void WorldEditor::changeSelected(WorldFile world) {
    if (isLocked()) {
        return;
    }
    m_document.change(std::move(world));
    tidy(m_selection, m_document.world());
    m_message.clear();
    m_may_leave = false;
}

void WorldEditor::select(const Pointed& pointed, bool adds) {
    m_message.clear();
    m_original.reset();
    if (isRaceOpen()) {  // its window stays open until it is closed
        std::set<std::size_t>& points = m_selection.race_points;
        if (!adds) {
            points.clear();
        }
        if (pointed.race_point && points.erase(*pointed.race_point) == 0) {
            points.insert(*pointed.race_point);
        }
        return;
    }
    if (!adds) {
        const std::optional<std::size_t> road = pointed.point ? m_selection.road : std::nullopt;
        m_selection = {};
        m_selection.road = road;
    }
    if (pointed.prop) {
        if (adds && m_selection.props.erase(*pointed.prop) > 0) {
            return;
        }
        m_selection.props.insert(*pointed.prop);
        if (!listsProps()) {
            const auto kind = std::ranges::find(m_kinds, m_document.world().props[*pointed.prop].model, &PropKind::model);
            m_tab = kind != m_kinds.end() && kind->is_lamp ? Tab::LIGHTS : Tab::PROPS;
        }
    } else if (pointed.zone) {
        if (adds && m_selection.zones.erase(*pointed.zone) > 0) {
            return;
        }
        m_selection.zones.insert(*pointed.zone);
    } else if (pointed.point) {
        if (adds && m_selection.points.erase(*pointed.point) > 0) {
            return;
        }
        m_selection.points.insert(*pointed.point);
        m_tab = Tab::ROADS;
    } else if (pointed.road) {
        m_selection.road = pointed.road;
        m_selection.points.clear();
        m_tab = Tab::ROADS;
    } else if (pointed.original && (!adds || m_selection.isEmpty())) {
        m_original = pointed.original;
    } else if (!pointed.owner.empty()) {
        m_message = langText(m_tab == Tab::ZONES ? "world.zone_of_mod" : "world.road_of_mod", {{"mod", pointed.owner}});
    }
}

// On the road's page all points of its road, of an open race all of its points, on the page of the zones all of them, else all props.
void WorldEditor::selectAll(bool all) {
    finish(true);  // which was for what is selected now
    const std::optional<std::size_t> road = m_selection.road, race = isRaceOpen() ? m_selection.race : std::nullopt;
    m_selection = {};
    m_selection.race = race;
    m_original.reset();
    if (!all) {
        return;
    }
    if (race) {
        for (std::size_t i = 0; i < m_document.world().races[*race].points.size(); i++) {
            m_selection.race_points.insert(i);
        }
        return;
    }
    if (m_tab == Tab::ROADS && road) {
        m_selection.road = road;
        for (std::size_t i = 0; i < m_document.world().roads[*road].points.size(); i++) {
            m_selection.points.insert(i);
        }
        return;
    }
    if (m_tab == Tab::ZONES) {
        for (std::size_t i = 0; i < m_document.world().zones.size(); i++) {
            m_selection.zones.insert(i);
        }
        return;
    }
    const std::vector<WorldProp>& props = m_document.world().props;
    for (std::size_t i = 0; i < props.size(); i++) {
        if (solidKindOf(m_drawing.assets.world, props[i].model)) {  // else it isn't to be seen, as its model is gone
            m_selection.props.insert(i);
        }
    }
}

bool WorldEditor::isSelected(const Pointed& pointed) const {
    return (pointed.prop && m_selection.props.contains(*pointed.prop)) || (pointed.zone && m_selection.zones.contains(*pointed.zone)) ||
           (pointed.point && m_selection.points.contains(*pointed.point)) || (pointed.race_point && m_selection.race_points.contains(*pointed.race_point));
}

// What selectAll() takes, but only what is seen in the frame.
void WorldEditor::selectInFrame() {
    const Press press = *m_press;
    const EditSelection before = m_selection;
    const auto isInFrame = [&](const Vec3f& place) {
        const std::optional<SDL_FPoint> at = m_camera.onScreen(place);
        return at && (at->x - press.at.x) * (at->x - m_pointer.x) <= 0 && (at->y - press.at.y) * (at->y - m_pointer.y) <= 0;
    };
    const auto isPartInFrame = [&](const Vec3f& foot, const Vec3f& up) {
        return isInFrame(foot) || isInFrame(RR_vec3Add(foot, RR_vec3Scale(up, 0.5f))) || isInFrame(RR_vec3Add(foot, up));
    };
    selectAll(true);
    const WorldFile& world = m_document.world();
    std::erase_if(m_selection.props, [&](std::size_t number) {
        const WorldProp& prop = world.props[number];
        const Model* const model = m_drawing.assets.models.find(prop.model);
        const float height = model != nullptr ? model->highest.z * prop.scale.z : 0;
        return !isPartInFrame(prop.position, RR_quatRotate(prop.rotation(), {0, 0, height}));
    });
    std::erase_if(m_selection.zones, [&](std::size_t number) { return !isPartInFrame(world.zones[number].position, {0, 0, world.zones[number].height}); });
    std::erase_if(m_selection.points, [&](std::size_t number) {
        const RoadPoint& point = world.roads[*m_selection.road].points[number];
        return !isInFrame(RR_vec3Add(point.position, {0, 0, point.lift}));
    });
    std::erase_if(m_selection.race_points, [&](std::size_t number) { return !isInFrame(world.races[*m_selection.race].points[number]); });
    if (press.adds) {
        m_selection.race_points.insert(before.race_points.begin(), before.race_points.end());
        m_selection.props.insert(before.props.begin(), before.props.end());
        m_selection.zones.insert(before.zones.begin(), before.zones.end());
        m_selection.points.insert(before.points.begin(), before.points.end());
    }
    tidy(m_selection, world);
    if (!m_selection.props.empty() && !listsProps()) {
        m_tab = Tab::PROPS;
    }
}

void WorldEditor::frameSelected() {
    const WorldFile& world = m_document.world();
    Vec3f low = {1e9f, 1e9f, 1e9f}, high = {-1e9f, -1e9f, -1e9f};
    const auto include = [&](const Vec3f& place, float around) {
        low = {std::min(low.x, place.x - around), std::min(low.y, place.y - around), std::min(low.z, place.z)};
        high = {std::max(high.x, place.x + around), std::max(high.y, place.y + around), std::max(high.z, place.z + around)};
    };
    const auto sizeOf = [&](const TextId& id, const Vec3f& scale) {
        const Model* const model = m_drawing.assets.models.find(id);
        return model != nullptr ? std::max(RR_vec3Length(model->lowest), RR_vec3Length(model->highest)) * std::max({scale.x, scale.y, scale.z}) : 1.0f;
    };
    for (const std::size_t number : m_selection.props) {
        include(world.props[number].position, sizeOf(world.props[number].model, world.props[number].scale));
    }
    for (const std::size_t number : m_selection.zones) {
        include(world.zones[number].position, std::max(world.zones[number].radius, world.zones[number].height));
    }
    if (m_selection.road) {
        const std::vector<RoadPoint>& points = world.roads[*m_selection.road].points;
        for (std::size_t i = 0; i < points.size(); i++) {
            if (m_selection.points.empty() || m_selection.points.contains(i)) {
                include(points[i].position, 15);
            }
        }
    }
    if (m_selection.race) {
        const std::vector<Vec3f>& points = world.races[*m_selection.race].points;
        for (std::size_t i = 0; i < points.size(); i++) {
            if (m_selection.race_points.empty() || m_selection.race_points.contains(i)) {
                include(points[i], 15);
            }
        }
    }
    if (m_selection.isEmpty() && m_original) {
        include(m_original->position, sizeOf(m_original->model, m_original->scale));
    }
    if (low.x > high.x) {
        m_message = langText("world.nothing_selected");
        return;
    }
    m_camera.frame(RR_vec3Scale(RR_vec3Add(low, high), 0.5f), RR_vec3Length(RR_vec3Sub(high, low)));
}

void WorldEditor::begin(Tool tool) {
    finish(false);
    stopInHand();
    const std::optional<Vec3f> middle = middleOf(m_document.world(), m_selection);
    if (!middle) {
        m_message = langText(m_original ? "world.not_ours" : "world.nothing_selected");
        return;
    }
    if (tool == Tool::SCALE && m_selection.props.empty() && m_selection.zones.empty() && m_selection.points.size() + m_selection.race_points.size() == 1) {
        return;  // one point has no size
    }
    m_operation = Operation{.tool = tool, .before = m_document.world(), .middle = *middle, .from = std::nullopt, .axis = m_axis, .typed = {}};
    if (m_has_pointer) {
        m_operation->from = m_pointer;
    }
    m_message.clear();
}

void WorldEditor::applyOperation() {
    if (!m_operation) {
        return;
    }
    const Operation& now = *m_operation;
    const bool snaps = (SDL_GetModState() & SDL_KMOD_CTRL) != 0;
    const auto snapped = [&](float value, float step) { return snaps ? std::round(value / step) * step : value; };
    std::optional<float> typed;
    if (!now.typed.empty() && now.typed != "-" && now.typed != "." && now.typed != "-.") {
        typed = static_cast<float>(std::atof(now.typed.c_str()));
    }
    const std::optional<SDL_FPoint> middle = m_camera.onScreen(now.middle);
    const SDL_FPoint from = now.from.value_or(m_pointer);
    WorldFile world = now.before;
    const GroundHeight ground = [this](float x, float y, float z) { return groundHeight(x, y, z); };
    if (now.tool == Tool::MOVE) {
        Vec3f way;
        float rise = 0;
        if (typed) {
            way = {now.axis == Axis::Y || now.axis == Axis::Z ? 0 : *typed, now.axis == Axis::Y ? *typed : 0, now.axis == Axis::Z ? *typed : 0};
        } else if (now.axis == Axis::Z) {
            way.z = snapped((from.y - m_pointer.y) * m_camera.metresEachUnit(now.middle), 0.5f);
        } else if (now.grip) {
            const std::optional<std::size_t> road = m_selection.points.empty() ? std::nullopt : m_selection.road;
            const std::optional<Vec3f> place = groundUnder({m_pointer.x + now.grip->to_foot.x, m_pointer.y + now.grip->to_foot.y}, road);
            if (!place) {
                return;  // that is the sky: it waits where it was
            }
            const Vec3f moved = RR_vec3Sub(*place, now.grip->from);
            way = {now.axis == Axis::Y ? 0 : snapped(moved.x, 1), now.axis == Axis::X ? 0 : snapped(moved.y, 1), 0};
            rise = now.axis == Axis::FREE ? moved.z : 0;
        } else {
            // On the plane at its height. Near the horizon that would be endlessly far.
            const auto onPlane = [&](SDL_FPoint point) {
                const ViewRay ray = m_camera.rayThrough(point);
                const float farthest = std::max(RR_vec3Distance(ray.from, now.middle), 5.0f) * 6;
                const float down = now.middle.z - ray.from.z;
                const float distance = ray.direction.z * down > 0 ? std::min(down / ray.direction.z, farthest) : farthest;
                return RR_vec3Add(ray.from, RR_vec3Scale(ray.direction, distance));
            };
            const Vec3f moved = RR_vec3Sub(onPlane(m_pointer), onPlane(from));
            way = {now.axis == Axis::Y ? 0 : snapped(moved.x, 1), now.axis == Axis::X ? 0 : snapped(moved.y, 1), 0};
        }
        moveSelected(world, m_selection, way, ground, rise);
            snapMovedEnd(world);
    } else if (now.tool == Tool::TURN) {
        const Vec3f axis = now.axis == Axis::X ? Vec3f{1, 0, 0} : now.axis == Axis::Y ? Vec3f{0, 1, 0} : Vec3f{0, 0, 1};
        float degrees = typed.value_or(0);
        if (!typed && middle) {
            const auto angleOf = [&](SDL_FPoint point) { return std::atan2(middle->y - point.y, point.x - middle->x); };
            const float seen = std::remainder(angleOf(m_pointer) - angleOf(from), 2 * PI) * 180 / PI;
            degrees = snapped(RR_vec3Dot(axis, m_camera.ahead()) > 0 ? -seen : seen, 15);
        }
        turnSelected(world, m_selection, now.middle, axis, degrees, ground);
    } else {
        float factor = typed.value_or(1);
        if (!typed && middle) {
            factor = snapped(apart(m_pointer, *middle) / std::max(apart(from, *middle), 10.0f), 0.1f);
        }
        const auto along = [&](Axis axis) { return now.axis == Axis::FREE || now.axis == axis ? factor : 1; };
        scaleSelected(world, m_selection, now.middle, {along(Axis::X), along(Axis::Y), along(Axis::Z)}, ground);
        // Round things stay round, as their collision is.
        for (const std::size_t number : m_selection.props) {
            WorldProp& prop = world.props[number];
            if (const std::optional<int> kind = solidKindOf(m_drawing.assets.world, prop.model)) {
                const ObjectKind& of = m_drawing.assets.world.object_kinds[static_cast<std::size_t>(*kind)];
                if (now.axis == Axis::Y && !of.is_box) {
                    prop.scale.x = prop.scale.y;
                }
                prop.scale = possibleScale(of, prop.scale);
            }
        }
    }
    m_document.show(std::move(world));
}

void WorldEditor::finish(bool keeps) {
    if (!m_operation) {
        return;
    }
    WorldFile changed = m_document.world();
    m_document.show(std::move(m_operation->before));
    m_operation.reset();
    m_press.reset();
    if (keeps && isLocked()) {
        return;
    }
    if (keeps && writeWorld(changed) != writeWorld(m_document.world())) {
        changeSelected(std::move(changed));
    }
}

// Also of one of the original's own things.
void WorldEditor::copy() {
    finish(true);
    if (isLocked()) {
        return;
    }
    WorldFile world = m_document.world();
    EditSelection copies = m_selection;
    if (m_selection.isEmpty() && m_original) {
        const std::optional<WorldProp> prop = likeOriginal();
        if (!prop || world.props.size() >= WorldFile::MOST_PROPS) {
            m_message = langText("world.cant_copy");
            return;
        }
        copies.props.insert(world.props.size());
        world.props.push_back(*prop);
    } else if (!copySelected(world, copies)) {
        m_message = langText(m_selection.isEmpty() ? "world.nothing_selected" : "world.cant_copy");
        return;
    }
    m_document.change(std::move(world));
    m_selection = copies;
    m_original.reset();
    if (!copies.race) {  // one wants other settings on the same roads
        begin(Tool::MOVE);
    }
}

void WorldEditor::deleteThem() {
    finish(false);
    if (m_selection.isEmpty()) {
        m_message = langText(m_original ? "world.not_ours" : "world.nothing_selected");
        return;
    }
    WorldFile world = m_document.world();
    const std::optional<std::size_t> race = m_selection.race_points.empty() ? std::nullopt : m_selection.race;  // which goes on without them
    deleteSelected(world, m_selection);
    m_selection.race = race;
    changeSelected(std::move(world));
}

void WorldEditor::undo(bool again) {
    finish(false);
    const std::vector<WorldProp>& props = m_document.world().props;
    const std::optional<TextId> one = m_selection.props.size() == 1 ? std::optional(props[*m_selection.props.begin()].model) : std::nullopt;
    if (again ? m_document.redo() : m_document.undo()) {
        tidy(m_selection, m_document.world());
        if (one && m_selection.isEmpty() && !props.empty() && props.back().model == *one) {
            m_selection.props.insert(props.size() - 1);  // the one before in a row of the same, which can go on from there
        }
        m_draws_road = m_draws_road && m_selection.road;
        m_draws_race = m_draws_race && m_selection.race;
        m_message.clear();
    }
}

void WorldEditor::takeProp(const TextId& model) {
    finish(true);
    m_draws_road = false;
    m_in_hand = WorldProp();
    m_in_hand->model = model;
    m_message.clear();
}

void WorldEditor::placeProp() {
    if (addAtPointer(*m_in_hand) && !isAdding()) {
        stopInHand();
    }
}

// It is selected then. False if it can't be there.
bool WorldEditor::addAtPointer(WorldProp prop) {
    constexpr float SAME_PLACE = 0.05f;  // metres
    const std::optional<Vec3f> place = m_has_pointer ? groundUnder(m_pointer) : std::nullopt;
    const std::vector<WorldProp>& props = m_document.world().props;
    if (!place || props.size() >= WorldFile::MOST_PROPS) {
        m_message = langText(place ? "world.full" : "world.no_ground");
        return false;
    }
    if (isLocked()) {
        return false;
    }
    prop.position = *place;
    // A second click without moving would put one into the other, which nobody sees.
    if (!props.empty() && props.back().model == prop.model && RR_vec3Distance(props.back().position, prop.position) < SAME_PLACE) {
        return false;
    }
    WorldFile world = m_document.world();
    world.props.push_back(prop);
    m_selection = {};
    m_original.reset();
    m_selection.props.insert(world.props.size() - 1);
    changeSelected(std::move(world));
    return true;
}

std::optional<WorldProp> WorldEditor::likeOriginal() const {
    if (!m_original || !solidKindOf(m_drawing.assets.world, m_original->model)) {
        return std::nullopt;
    }
    WorldProp prop;
    prop.model = m_original->model;
    prop.position = m_original->position;
    prop.setRotation(m_original->rotation);
    prop.scale = m_original->scale;
    return prop;
}

std::optional<WorldProp> WorldEditor::oneMore() const {
    if (isBusy() || m_is_flying || !listsProps()) {
        return std::nullopt;
    }
    if (m_selection.isEmpty()) {
        return likeOriginal();
    }
    const bool is_one = m_selection.props.size() == 1 && !m_selection.road && m_selection.zones.empty();
    return is_one ? std::optional(m_document.world().props[*m_selection.props.begin()]) : std::nullopt;
}

void WorldEditor::newZone() {
    finish(true);
    stopInHand();
    const std::vector<WorldZone>& zones = m_document.world().zones;
    std::size_t number = zones.size();
    TextId id;
    do {
        id = *TextId::parse(std::format("{}:zone_{}", m_document.mod(), ++number));
    } while (std::ranges::find(zones, id, &WorldZone::id) != zones.end());
    m_new_zone = WorldZone();
    m_new_zone->id = id;
    m_message.clear();
}

void WorldEditor::placeZone() {
    const std::optional<Vec3f> place = m_has_pointer ? groundUnder(m_pointer) : std::nullopt;
    if (!place || m_document.world().zones.size() >= WorldFile::MOST_ZONES) {
        m_message = langText(place ? "world.full" : "world.no_ground");
        return;
    }
    if (isLocked()) {
        return;
    }
    WorldFile world = m_document.world();
    m_new_zone->position = *place;
    world.zones.push_back(*m_new_zone);
    m_selection = {};
    m_original.reset();
    m_selection.zones.insert(world.zones.size() - 1);
    changeSelected(std::move(world));
    stopInHand();
}

void WorldEditor::changeZone(const std::function<void(WorldZone&)>& change) {
    if (m_selection.zones.size() != 1) {
        m_message = langText("world.choose_zone");
        return;
    }
    WorldFile world = m_document.world();
    change(world.zones[*m_selection.zones.begin()]);
    changeSelected(std::move(world));
}

void WorldEditor::typeName(bool on) {
    if (on == m_typed_name.has_value()) {
        return;
    }
    if (on) {
        if (isRaceOpen()) {
            m_typed_name = m_document.world().races[*m_selection.race].name;
            SDL_StartTextInput(m_window.window());
        } else if (m_selection.zones.size() == 1) {
            const std::string& id = m_document.world().zones[*m_selection.zones.begin()].id.text();
            m_typed_name = id.substr(id.find(':') + 1);
            SDL_StartTextInput(m_window.window());
        }
        return;
    }
    SDL_StopTextInput(m_window.window());
    const std::string name = *std::exchange(m_typed_name, std::nullopt);
    if (isRaceOpen()) {
        if (!name.empty() && name != m_document.world().races[*m_selection.race].name) {
            changeRace([&](WorldRace& race) { race.name = name; });
        }
        return;
    }
    if (m_selection.zones.size() != 1) {
        return;
    }
    const WorldZone& zone = m_document.world().zones[*m_selection.zones.begin()];
    const std::optional<TextId> id = TextId::parse(std::string(zone.id.mod()) + ":" + name);
    if (id && *id != zone.id) {
        changeZone([&](WorldZone& changed) { changed.id = *id; });
    }
}

void WorldEditor::stopInHand() {
    m_new_zone.reset();
    m_in_hand.reset();
    m_is_dragged = false;
    m_draws_road = false;
    m_draws_race = false;
}

void WorldEditor::newRoad() {
    finish(true);
    stopInHand();
    if (m_document.world().roads.size() >= WorldFile::MOST_ROADS) {
        m_message = langText("world.full");
        return;
    }
    if (isLocked()) {
        return;
    }
    WorldFile world = m_document.world();
    WorldRoad road;
    std::size_t number = world.roads.size();
    do {
        road.name = langText("world.road_name", {{"number", std::to_string(++number)}});
    } while (std::ranges::find(world.roads, road.name, &WorldRoad::name) != world.roads.end());
    world.roads.push_back(road);
    m_selection = {};
    m_original.reset();
    m_selection.road = world.roads.size() - 1;
    changeSelected(std::move(world));
    m_draws_road = true;
}

void WorldEditor::addPoint() {
    if (addHookedPoint()) {
        return;
    }
    const std::optional<Vec3f> place = m_has_pointer ? groundUnder(m_pointer) : std::nullopt;
    if (!m_selection.road || !place) {
        m_message = langText("world.no_ground");
        return;
    }
    if (m_document.world().roads[*m_selection.road].points.size() >= WorldFile::MOST_POINTS) {
        m_message = langText("world.full");
        return;
    }
    changeRoad([&](WorldRoad& road) {
        road.points.push_back({*place, 0});
        road.end_hook.reset();
        turnHook(road);
    });
}

// In the middle of the piece behind the selected point.
void WorldEditor::insertPoint() {
    if (!m_selection.road || m_selection.points.size() != 1) {
        m_message = langText("world.choose_point");
        return;
    }
    const std::size_t first = *m_selection.points.begin();
    changeRoad([&](WorldRoad& road) {
        const std::size_t next = first + 1 < road.points.size() ? first + 1 : road.is_loop ? 0 : first;
        if (next == first || road.points.size() >= WorldFile::MOST_POINTS) {
            return;
        }
        RoadPoint middle;
        middle.position = RR_vec3Scale(RR_vec3Add(road.points[first].position, road.points[next].position), 0.5f);
        middle.position.z = groundHeight(middle.position.x, middle.position.y, middle.position.z).value_or(middle.position.z);
        middle.lift = (road.points[first].lift + road.points[next].lift) / 2;
        road.points.insert(road.points.begin() + static_cast<std::ptrdiff_t>(first) + 1, middle);
        m_selection.points = {first + 1};
    });
}

void WorldEditor::changeRoad(const std::function<void(WorldRoad&)>& change) {
    if (!m_selection.road) {
        m_message = langText("world.choose_road");
        return;
    }
    WorldFile world = m_document.world();
    change(world.roads[*m_selection.road]);
    changeSelected(std::move(world));
}

void WorldEditor::save() {
    typeName(false);
    finish(true);
    if (isLocked()) {
        return;
    }
    const bool is_saved = m_document.save();
    m_message = is_saved ? langText("world.saved", {{"file", "mods/" + m_document.mod() + "/" + WORLD_FILE}}) : langText("world.not_saved");
    m_may_leave = false;
}

void WorldEditor::goBack() {
    if (isBusy()) {
        stopInHand();
    } else if (isRaceOpen()) {
        closeRace();
    } else {
        leave(false);
    }
}

void WorldEditor::leave(bool may_lose) {
    typeName(false);
    finish(false);
    if (!m_document.isSaved() && !(m_may_leave && may_lose)) {
        m_may_leave = true;
        m_message = langText("world.leave_unsaved");
        return;
    }
    m_is_done = true;
}

void WorldEditor::setFlying(bool flies) {
    if (m_is_flying == flies) {
        return;
    }
    m_is_flying = flies;
    m_held = {};
    SDL_SetWindowRelativeMouseMode(m_window.window(), flies);
    if (!flies) {  // from here on it goes around what is in the middle
        const ViewRay ray = {m_camera.eye(), m_camera.ahead()};
        const std::optional<WorldHit> met = meetWorld(m_drawing.assets.world, ray.from, ray.direction, 2000);
        m_camera.setFocusDistance(met ? std::max(met->distance, 2.0f) : 100);
    }
}

// --- Moving on ---

void WorldEditor::moveOn(float seconds) {
    constexpr float STICK_LOOK = 420, STICK_POINTER = 700;  // layout units a second
    constexpr float WIND = 0.5f;  // for windmills: there is no weather here
    constexpr float HOLD = 0.25f;  // a shorter press of the gamepad's A is a click, though he flies on
    m_seconds += seconds;
    m_part_clock.advance(seconds, WIND);
    m_emit_seconds += seconds;
    const auto held = [this](std::size_t more, std::size_t less) { return static_cast<float>(m_held[more]) - static_cast<float>(m_held[less]); };
    FlyPush push = {held(0, 1), held(2, 3), held(4, 5), m_held[6]};
    if (m_press) {
        m_press->seconds += seconds;
    }
    if (m_uses_gamepad && (isBusy() || (m_press && m_press->seconds > HOLD))) {
        movePointer({m_pointer.x + m_left_stick.x * STICK_POINTER * seconds, m_pointer.y + m_left_stick.y * STICK_POINTER * seconds});
        dragOn();
    } else {
        push.right += m_left_stick.x;
        push.ahead -= m_left_stick.y;
    }
    push.up += m_right_trigger - m_left_trigger;
    if (push.right != 0 || push.ahead != 0 || push.up != 0) {
        m_camera.fly(push, m_speed, seconds);
    }
    if (m_right_stick.x != 0 || m_right_stick.y != 0) {
        m_camera.look(m_right_stick.x * STICK_LOOK * seconds, m_right_stick.y * STICK_LOOK * seconds);
    }
    if (m_uses_gamepad && !isBusy() && !m_press) {  // it points with the middle of the picture
        const SDL_FRect& area = m_camera.area();
        m_pointer = {area.x + area.w / 2, area.y + area.h / 2};
        m_has_pointer = true;
        m_pointed = pointedAt(m_pointer);
    }
    applyOperation();
    updateHookMark();
}

void WorldEditor::movePointer(SDL_FPoint to) {
    const SDL_FRect& area = m_camera.area();
    m_pointer = {std::clamp(to.x, area.x + 1, area.x + area.w - 1), std::clamp(to.y, 1.0f, area.h - 1)};
    m_has_pointer = true;
}

// --- Input ---

void WorldEditor::handleEvent(const SDL_Event& event) {
    if (event.type == SDL_EVENT_QUIT || event.type == SDL_EVENT_WINDOW_CLOSE_REQUESTED) {
        leave(true);  // which asks once, if something isn't saved
        m_wants_quit = m_is_done;
        return;
    }
    if (event.type == SDL_EVENT_GAMEPAD_ADDED) {
        SDL_OpenGamepad(event.gdevice.which);
    }
    m_input.noticeDevice(event);
    switch (event.type) {
        case SDL_EVENT_WINDOW_FOCUS_LOST:
            setFlying(false);
            m_held = {};
            m_drag = Drag::NONE;
            m_slider.reset();
            if (m_press) {  // he will let go of it somewhere else
                finish(true);
                m_press.reset();
            }
            m_is_dragged = m_holds_shift = m_holds_shoulder = false;
            m_left_stick = m_right_stick = {};
            break;
        case SDL_EVENT_TEXT_INPUT:
            if (m_typed_name && isRaceOpen()) {
                if (m_typed_name->size() + std::string_view(event.text.text).size() <= WorldRoad::LONGEST_NAME) {
                    *m_typed_name += event.text.text;
                }
            } else if (m_typed_name) {
                for (const char* letter = event.text.text; *letter != 0; letter++) {
                    const char safe = *letter == ' ' || *letter == '-' ? '_' : *letter >= 'A' && *letter <= 'Z' ? static_cast<char>(*letter - 'A' + 'a') : *letter;
                    if (isSafeName(std::string_view(&safe, 1)) && m_typed_name->size() < MAX_NAME_LENGTH) {
                        *m_typed_name += safe;
                    }
                }
            } else if (m_is_searching) {
                m_search += event.text.text;
                m_scroll = 0;
            }
            break;
        case SDL_EVENT_KEY_DOWN:
        case SDL_EVENT_KEY_UP: handleKey(event.key); break;
        default:
            if (isMouse(event)) {
                handleMouse(event);
            } else {
                handleGamepad(event);
            }
            break;
    }
}

// Numbers and axes, as in Blender. False: it is for something else.
bool WorldEditor::handleOperationKey(const SDL_KeyboardEvent& key) {
    Operation& now = *m_operation;
    const auto lock = [&](Axis axis) { now.axis = now.axis == axis ? Axis::FREE : axis; };
    const SDL_Keycode code = key.key;
    if ((code >= SDLK_0 && code <= SDLK_9) || code == SDLK_PERIOD || code == SDLK_KP_PERIOD) {
        now.typed += code == SDLK_KP_PERIOD ? '.' : static_cast<char>(code);
    } else if (code >= SDLK_KP_1 && code <= SDLK_KP_9) {
        now.typed += static_cast<char>('1' + (code - SDLK_KP_1));
    } else if (code == SDLK_KP_0) {
        now.typed += '0';
    } else if (code == SDLK_MINUS || code == SDLK_KP_MINUS) {
        now.typed = now.typed.starts_with('-') ? now.typed.substr(1) : "-" + now.typed;
    } else if (code == SDLK_BACKSPACE) {
        if (!now.typed.empty()) {
            now.typed.pop_back();
        }
    } else if (code == SDLK_Z && (key.mod & SDL_KMOD_CTRL) != 0) {  // undoes what isn't done yet
        finish(false);
        return true;
    } else if (key.scancode == SDL_SCANCODE_X || code == SDLK_X) {
        lock(Axis::X);
    } else if (code == SDLK_Y) {
        lock(Axis::Y);
    } else if (code == SDLK_Z) {
        lock(Axis::Z);
    } else if (code == SDLK_RETURN || code == SDLK_KP_ENTER || code == SDLK_SPACE) {
        finish(true);
        return true;
    } else if (code == SDLK_ESCAPE) {
        finish(false);
        return true;
    } else {
        return false;
    }
    applyOperation();
    return true;
}

void WorldEditor::handleKey(const SDL_KeyboardEvent& key) {
    const bool is_down = key.down;
    m_holds_shift = (key.mod & SDL_KMOD_SHIFT) != 0;
    // By their places, so that they are together on every keyboard.
    constexpr SDL_Scancode FLYING[] = {SDL_SCANCODE_D, SDL_SCANCODE_A, SDL_SCANCODE_W, SDL_SCANCODE_S, SDL_SCANCODE_E, SDL_SCANCODE_Q, SDL_SCANCODE_LSHIFT};
    if (m_is_flying) {
        for (std::size_t i = 0; i < m_held.size(); i++) {
            m_held[i] = key.scancode == FLYING[i] ? is_down : m_held[i];
        }
        if (key.scancode == SDL_SCANCODE_SPACE) {
            m_held[4] = is_down;
        }
        if (is_down && (key.key == SDLK_F || key.key == SDLK_ESCAPE || key.key == SDLK_RETURN)) {
            setFlying(false);
        }
        return;
    }
    if (!is_down) {
        return;
    }
    m_uses_gamepad = false;
    if (m_typed_name) {
        if (key.key == SDLK_BACKSPACE) {
            removeLastLetter(*m_typed_name);
        } else if (key.key == SDLK_ESCAPE) {
            m_typed_name.reset();
            SDL_StopTextInput(m_window.window());
        } else if (key.key == SDLK_RETURN || key.key == SDLK_KP_ENTER || key.key == SDLK_TAB) {
            typeName(false);
        }
        return;
    }
    if (m_is_searching) {
        if (key.key == SDLK_BACKSPACE) {
            removeLastLetter(m_search);
            m_scroll = 0;
        } else if (key.key == SDLK_RETURN || key.key == SDLK_KP_ENTER || key.key == SDLK_ESCAPE || key.key == SDLK_TAB || key.key == SDLK_DOWN) {
            search(false);
        }
        return;
    }
    if (m_operation && handleOperationKey(key)) {
        return;
    }
    if (m_press) {  // the button is down: everything else has to wait
        if (key.key == SDLK_ESCAPE) {
            m_press.reset();
        }
        return;
    }
    const bool shift = (key.mod & SDL_KMOD_SHIFT) != 0, ctrl = (key.mod & SDL_KMOD_CTRL) != 0, alt = (key.mod & SDL_KMOD_ALT) != 0;
    if (ctrl) {
        if (key.key == SDLK_Z) {
            undo(shift);
        } else if (key.key == SDLK_Y) {
            undo(true);
        } else if (key.key == SDLK_S && !key.repeat) {
            save();
        }
    }
    switch (key.key) {
        case SDLK_UP: moveFocus(0, -1); return;
        case SDLK_DOWN: moveFocus(0, 1); return;
        case SDLK_LEFT: moveFocus(-1, 0); return;
        case SDLK_RIGHT: moveFocus(1, 0); return;
        case SDLK_PAGEUP: scroll(-10); return;
        case SDLK_PAGEDOWN: scroll(10); return;
        default: break;
    }
    // Turning the view to one of the axes; with Ctrl from the other side.
    constexpr float FROM_ABOVE = -EditorCamera::STEEPEST;
    switch (key.scancode) {
        case SDL_SCANCODE_KP_1: m_camera.turnTo(ctrl ? -PI / 2 : PI / 2, 0); return;
        case SDL_SCANCODE_KP_3: m_camera.turnTo(ctrl ? 0 : PI, 0); return;
        case SDL_SCANCODE_KP_7: m_camera.turnTo(PI / 2, ctrl ? -FROM_ABOVE : FROM_ABOVE); return;
        case SDL_SCANCODE_KP_PERIOD: frameSelected(); return;
        default: break;
    }
    if (ctrl || key.repeat) {
        return;
    }
    switch (key.key) {
        case SDLK_F: finish(false); setFlying(true); break;
        case SDLK_G: begin(Tool::MOVE); break;
        case SDLK_R: begin(Tool::TURN); break;
        case SDLK_S: begin(Tool::SCALE); break;
        case SDLK_A: selectAll(!alt); break;
        case SDLK_D:
            if (shift) {
                copy();
            }
            break;
        case SDLK_X:
        case SDLK_DELETE: deleteThem(); break;
        case SDLK_PERIOD: frameSelected(); break;
        case SDLK_SLASH: search(true); break;
        case SDLK_RETURN:
        case SDLK_KP_ENTER:
            if (m_in_hand) {
                placeProp();
            } else if (m_new_zone) {
                placeZone();
            } else if (m_draws_road || m_draws_race) {
                stopInHand();
            } else {
                activateFocus();
            }
            break;
        case SDLK_ESCAPE: goBack(); break;
        default: break;
    }
}

// The button goes down. What it is on is selected at once, so that it can be dragged; all else waits for the release.
void WorldEditor::pressWorld() {
    typeName(false);
    m_press.reset();
    if (m_operation) {
        finish(true);
    } else if (m_in_hand) {
        placeProp();
    } else if (m_new_zone) {
        placeZone();
    } else if (m_draws_road) {
        addPoint();
    } else if (m_draws_race) {
        addRacePoint();
    } else {
        m_press = Press{.at = m_pointer, .on = pointedAt(m_pointer), .adds = isAdding()};
        const Pointed& on = m_press->on;
        if ((on.prop || on.zone || on.point || on.race_point) && !isSelected(on)) {
            select(on, m_press->adds);
            m_press->is_done = true;
        }
    }
}

void WorldEditor::dragOn() {
    constexpr float DRAG = 5, FRAME = 12;  // layout units: a hand that clicks isn't quite still
    if (!m_press || m_press->is_frame || m_operation) {
        return;
    }
    const float moved = apart(m_pointer, m_press->at);
    const Pointed& on = m_press->on;
    if (on.prop || on.zone || on.point || on.race_point) {
        if (moved > DRAG) {
            beginDrag();
        }
    } else if (moved <= FRAME || m_press->is_done) {
        return;
    } else if (on.original || !on.owner.empty()) {
        select(on, m_press->adds);
        m_message = on.original ? langText("world.not_ours") : m_message;
        m_press->is_done = true;
    } else {
        m_press->is_frame = true;
    }
}

// The thing under the mouse goes over the ground as if the mouse held it at its foot, and the others that are selected with it.
void WorldEditor::beginDrag() {
    if (isLocked()) {
        m_press.reset();
        return;
    }
    const WorldFile& world = m_document.world();
    const Pointed& on = m_press->on;
    Vec3f foot = on.race_point ? world.races[*m_selection.race].points[*on.race_point] : on.prop ? world.props[*on.prop].position : on.zone ? world.zones[*on.zone].position : world.roads[*on.road].points[*on.point].position;
    foot.z = groundHeight(foot.x, foot.y, foot.z).value_or(foot.z);
    begin(Tool::MOVE);
    if (!m_operation) {
        return;
    }
    m_operation->from = m_press->at;
    const std::optional<SDL_FPoint> at = m_camera.onScreen(foot);
    if (const std::optional<Vec3f> ground = at ? groundUnder(*at, on.point ? on.road : std::nullopt) : std::nullopt) {
        m_operation->grip = Grip{{at->x - m_press->at.x, at->y - m_press->at.y}, *ground};
    }
}

void WorldEditor::releaseWorld() {
    if (!m_press) {
        return;
    }
    if (m_operation) {
        applyOperation();
        finish(true);
        return;
    }
    if (m_press->is_frame) {
        selectInFrame();
    } else if (!m_press->is_done) {
        const std::optional<WorldProp> more = m_press->adds ? oneMore() : std::nullopt;
        if (more && (!m_press->on.prop || isSelected(m_press->on))) {
            addAtPointer(*more);
        } else {
            select(m_press->on, m_press->adds);
        }
    }
    m_press.reset();
}

void WorldEditor::handleMouse(const SDL_Event& event) {
    if (m_is_flying) {
        if (event.type == SDL_EVENT_MOUSE_MOTION) {
            const SDL_FPoint zero = m_window.toLayout(0, 0), one = m_window.toLayout(1, 1);
            constexpr float LOOK = 0.7f;
            m_camera.look(event.motion.xrel * (one.x - zero.x) * LOOK, event.motion.yrel * (one.y - zero.y) * LOOK);
        } else if (event.type == SDL_EVENT_MOUSE_WHEEL) {
            const auto* const next = event.wheel.y > 0 ? std::ranges::upper_bound(SPEEDS, m_speed) : std::ranges::lower_bound(SPEEDS, m_speed) - 1;
            m_speed = next >= std::begin(SPEEDS) && next < std::end(SPEEDS) ? *next : m_speed;
        } else if (event.type == SDL_EVENT_MOUSE_BUTTON_DOWN) {
            setFlying(false);
        }
        return;
    }
    if (event.type == SDL_EVENT_MOUSE_WHEEL) {
        if (!m_has_pointer) {
            scroll(event.wheel.y > 0 ? -3 : 3);
        } else if (m_in_hand && (SDL_GetModState() & SDL_KMOD_ALT) != 0) {
            m_in_hand->turn.z = std::remainder(m_in_hand->turn.z + (event.wheel.y + event.wheel.x > 0 ? 15.0f : -15.0f), 360.0f);
        } else {
            m_camera.zoom(event.wheel.y);
        }
        return;
    }
    m_uses_gamepad = false;
    const bool is_motion = event.type == SDL_EVENT_MOUSE_MOTION;
    const SDL_FPoint mouse = is_motion ? m_window.toLayout(event.motion.x, event.motion.y) : m_window.toLayout(event.button.x, event.button.y);
    const SDL_FPoint before = std::exchange(m_pointer, mouse);
    m_has_pointer = mouse.x > PANEL_WIDTH && SDL_PointInRectFloat(&mouse, &m_camera.area());  // with a button down, the mouse is seen outside of the window too
    if (m_press) {
        movePointer(mouse);  // it stays in the world until the button is up
    }
    if (is_motion) {
        if (m_slider) {
            const std::vector<Control> all = controls();
            const auto slider = std::ranges::find(all, *m_slider, &Control::id);
            slide(*m_slider, (mouse.x - slider->rect.x) / slider->rect.w);
        } else if (m_drag == Drag::ORBIT) {
            m_camera.orbit(mouse.x - before.x, mouse.y - before.y);
        } else if (m_drag == Drag::PAN) {
            m_camera.pan(mouse.x - before.x, mouse.y - before.y);
        } else if (m_press) {
            dragOn();
            applyOperation();
        } else if (m_operation) {
            if (!m_operation->from && m_has_pointer) {
                m_operation->from = mouse;
            }
            applyOperation();
        } else if (m_has_pointer) {
            m_pointed = pointedAt(mouse);
        } else {
            m_pointed = {};
            const std::vector<Control> all = controls();
            if (const Control* const control = controlAt(all, mouse); control != nullptr && !m_is_dragged) {
                m_focus = control->id;
            }
        }
        return;
    }
    const bool is_down = event.type == SDL_EVENT_MOUSE_BUTTON_DOWN;
    if (event.button.button == SDL_BUTTON_MIDDLE) {
        m_drag = !is_down || !m_has_pointer ? Drag::NONE : (SDL_GetModState() & SDL_KMOD_SHIFT) != 0 ? Drag::PAN : Drag::ORBIT;
        if (m_drag == Drag::ORBIT && m_pointed.place && !m_operation) {
            // As Blender's "Auto Depth": around what is in the middle of the picture, however far that is.
            const std::optional<WorldHit> met = meetWorld(m_drawing.assets.world, m_camera.eye(), m_camera.ahead(), 3000);
            m_camera.setFocusDistance(met ? std::max(met->distance, 2.0f) : m_camera.distance());
        }
    } else if (event.button.button == SDL_BUTTON_LEFT && is_down) {
        if (m_has_pointer) {
            search(false);
            pressWorld();
            m_pointed = pointedAt(mouse);
            return;
        }
        const std::vector<Control> all = controls();
        const Control* const control = controlAt(all, mouse);
        search(control != nullptr && control->id == SEARCH);
        if (control != nullptr) {
            m_focus = control->id;
            const bool was_in_hand = m_in_hand.has_value();
            press(control->id, directionAt(*control, mouse));
            if (control->kind == Control::Kind::SLIDER) {
                m_slider = control->id;
                slide(control->id, (mouse.x - control->rect.x) / control->rect.w);
            }
            m_is_dragged = m_in_hand && (!was_in_hand || control->kind == Control::Kind::ROW);
        }
    } else if (event.button.button == SDL_BUTTON_LEFT) {
        m_slider.reset();
        // Dropped in the world. Whoever lets go of it in the list has it in his hand, for a click.
        if (std::exchange(m_is_dragged, false) && m_in_hand && m_has_pointer) {
            placeProp();
        }
        if (m_press) {
            releaseWorld();
            m_pointed = pointedAt(m_pointer);
        }
    } else if (event.button.button == SDL_BUTTON_RIGHT && is_down) {
        if (m_operation) {
            finish(false);
        } else if (m_press) {
            m_press.reset();
        } else if (isBusy() || !m_has_pointer) {
            goBack();
        }
    }
}

// The sticks fly at any time; the d-pad is for the panel.
void WorldEditor::handleGamepad(const SDL_Event& event) {
    if (event.type == SDL_EVENT_GAMEPAD_AXIS_MOTION) {
        constexpr float MIDDLE = 0.2f;
        const float full = static_cast<float>(event.gaxis.value) / 32767;
        const float value = std::abs(full) < MIDDLE ? 0 : full;
        m_uses_gamepad |= value != 0;
        switch (event.gaxis.axis) {
            case SDL_GAMEPAD_AXIS_LEFTX: m_left_stick.x = value; break;
            case SDL_GAMEPAD_AXIS_LEFTY: m_left_stick.y = value; break;
            case SDL_GAMEPAD_AXIS_RIGHTX: m_right_stick.x = value; break;
            case SDL_GAMEPAD_AXIS_RIGHTY: m_right_stick.y = value; break;
            case SDL_GAMEPAD_AXIS_RIGHT_TRIGGER: m_right_trigger = value; break;
            case SDL_GAMEPAD_AXIS_LEFT_TRIGGER: m_left_trigger = value; break;
            default: break;
        }
        return;
    }
    const Uint8 button = event.gbutton.button;
    if (event.type == SDL_EVENT_GAMEPAD_BUTTON_UP) {
        if (button == SDL_GAMEPAD_BUTTON_SOUTH) {
            releaseWorld();
        } else if (button == SDL_GAMEPAD_BUTTON_LEFT_SHOULDER && std::exchange(m_holds_shoulder, false) && !m_shoulder_added) {
            press(TAB_PROPS + (static_cast<int>(m_tab) + TAB_COUNT - 1) % TAB_COUNT, 1);
        }
        return;
    }
    if (event.type != SDL_EVENT_GAMEPAD_BUTTON_DOWN) {
        return;
    }
    m_uses_gamepad = true;
    if (m_press && !m_operation) {
        if (button == SDL_GAMEPAD_BUTTON_EAST) {
            m_press.reset();
        }
        return;
    }
    switch (button) {
        case SDL_GAMEPAD_BUTTON_DPAD_UP: moveFocus(0, -1); break;
        case SDL_GAMEPAD_BUTTON_DPAD_DOWN: moveFocus(0, 1); break;
        case SDL_GAMEPAD_BUTTON_DPAD_LEFT: moveFocus(-1, 0); break;
        case SDL_GAMEPAD_BUTTON_DPAD_RIGHT: moveFocus(1, 0); break;
        case SDL_GAMEPAD_BUTTON_SOUTH:
            m_shoulder_added |= m_holds_shoulder;
            pressWorld();
            break;
        case SDL_GAMEPAD_BUTTON_WEST: activateFocus(); break;
        case SDL_GAMEPAD_BUTTON_NORTH:
            if (m_operation) {
                m_operation->axis = static_cast<Axis>((static_cast<int>(m_operation->axis) + 1) % 4);
            } else {
                begin(Tool::MOVE);
            }
            break;
        case SDL_GAMEPAD_BUTTON_EAST:
            if (m_operation) {
                finish(false);
            } else {
                goBack();
            }
            break;
        case SDL_GAMEPAD_BUTTON_LEFT_SHOULDER:
            m_holds_shoulder = true;
            m_shoulder_added = false;
            break;
        case SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER: press(TAB_PROPS + (static_cast<int>(m_tab) + 1) % TAB_COUNT, 1); break;
        case SDL_GAMEPAD_BUTTON_BACK: undo(false); break;
        case SDL_GAMEPAD_BUTTON_START: save(); break;
        case SDL_GAMEPAD_BUTTON_LEFT_STICK: m_held[6] = !m_held[6]; break;
        case SDL_GAMEPAD_BUTTON_RIGHT_STICK: frameSelected(); break;
        default: break;
    }
}

// --- Drawing ---

float WorldEditor::sunHeight() const { return 45 - std::fabs(m_hour - 12) * 7.5f; }

void WorldEditor::addLightsNow(const RunningLights& lights, const LitThing& thing) {
    const float darkness = darknessOf(m_scene.sunlight);
    if (darkness > 0) {
        addLights(m_scene.lights, lights.at(m_seconds, &m_part_clock, thing.phase), thing, darkness, false);
    }
    if (m_drawing.renderer->settings().has_halos && lights.hasBlinkers()) {
        addBlinkers(m_scene.lights, lights.at(m_seconds, &m_part_clock, thing.phase), thing, darkness);
    }
}

void WorldEditor::addOwnProps() {
    const float pulse = 0.75f + 0.25f * (std::fmod(m_seconds, 1.0) < 0.5 ? 1.0f : 0.0f);  // in two steps, as the original would do it
    const Vec3f eye = m_camera.eye();
    const auto show = [&](const WorldProp& prop, const std::optional<Rgba>& rim, bool is_there) {
        const std::optional<int> kind = solidKindOf(m_drawing.assets.world, prop.model);
        if (!kind) {
            return;
        }
        const SceneryItem item = sceneryOf(m_drawing.assets.world, *kind, prop);
        Instance thing = instanceOf(m_drawing, item);
        if (const Model* const model = m_drawing.assets.models.find(prop.model)) {
            thing.first_pose = addMovingPoses(m_scene, *model, m_part_clock);
        }
        m_scene.instances.push_back(thing);
        if (rim) {
            m_outlines.add(m_scene.instances, prop.model, thing, eye, *rim);
        }
        const auto lights = m_drawing.assets.object_lights.find(prop.model);
        const Model* const model = m_drawing.assets.models.find(prop.model);
        if (is_there && lights != m_drawing.assets.object_lights.end() && model != nullptr) {
            const auto [running, is_new] = m_lights_of_props.try_emplace(prop.model);
            if (is_new) {
                running->second = RunningLights(lights->second, *model, m_drawing.assets.textures);
            }
            addLightsNow(running->second, {thing.position, item.rotation, model->lowest.z, item.scale});
        }
    };
    const std::vector<WorldProp>& props = m_document.world().props;
    for (std::size_t i = 0; i < props.size(); i++) {
        const bool is_pointed = !isBusy() && m_has_pointer && m_pointed.prop == i;
        show(props[i], m_selection.props.contains(i) ? std::optional(times(SELECTED, pulse)) : is_pointed ? std::optional(POINTED) : std::nullopt, true);
    }
    const auto showOriginal = [&](const SceneryItem& item, const Rgba& color) { m_outlines.add(m_scene.instances, item.model, instanceOf(m_drawing, item), eye, color); };
    if (m_original) {
        showOriginal(*m_original, times(NOT_OURS, pulse));
    } else if (!isBusy() && m_has_pointer && m_pointed.original) {
        showOriginal(*m_pointed.original, times(NOT_OURS, 0.8f));
    }
    if (m_in_hand && m_has_pointer) {
        if (const std::optional<Vec3f> place = groundUnder(m_pointer)) {
            m_in_hand->position = *place;
            show(*m_in_hand, SELECTED, true);
        }
    }
    if (const std::optional<WorldProp> more = m_has_pointer && isAdding() && m_drag == Drag::NONE ? oneMore() : std::nullopt; more && (!m_pointed.prop || isSelected(m_pointed))) {
        if (const std::optional<Vec3f> place = groundUnder(m_pointer)) {
            WorldProp there = *more;
            there.position = *place;
            show(there, SELECTED, true);
        }
    }
}

// Out of whatever stands there: the smoke of a chimney, or sparks.
void WorldEditor::addEmitters() {
    const float seconds = std::exchange(m_emit_seconds, 0.0f);
    const Vec3f eye = m_camera.eye();
    const std::span<const Vec3f> eyes(&eye, 1);
    m_effects.move({m_drawing.assets.world, m_drawing.assets.ride_tuning.surfaces}, seconds, eyes, [](const Cue&) { return std::optional<Effects::Source>(); });
    const auto emit = [&](const SceneryItem& item, int phase) {
        const Model* const model = m_drawing.assets.models.find(item.model);
        if (model != nullptr && !model->emitters.empty()) {
            m_emitters.emit(m_effects, item.model, *model, {precise(item.position), item.rotation, model->lowest.z, item.scale, phase}, m_part_clock, seconds, eyes);
        }
    };
    for (const SceneryItem& item : m_originals) {
        emit(item, StandingParts::phaseAt(precise(item.position)));
    }
    for (const WorldProp& prop : m_document.world().props) {
        if (const std::optional<int> kind = solidKindOf(m_drawing.assets.world, prop.model)) {
            emit(sceneryOf(m_drawing.assets.world, *kind, prop), 0);
        }
    }
    const Rgba &direct = m_scene.sunlight.direct, &around = m_scene.sunlight.around;
    const Rgba daylight = {std::min(direct.red + around.red, 1.0f), std::min(direct.green + around.green, 1.0f), std::min(direct.blue + around.blue, 1.0f), 1};
    m_effects.addTo(m_scene.sprites, m_drawing.assets, m_drawing.uploaded, daylight);
}

void WorldEditor::addPickups() {
    if (m_tab != Tab::RACES || !m_shows_pickups) {
        return;
    }
    for (const PickupPlace& pickup : m_drawing.assets.world.pickup_places) {
        if (!m_area || m_drawing.assets.world.areaAt(pickup.position.x, pickup.position.y) == *m_area) {
            Sprite sign;
            sign.texture = m_drawing.uploaded.sprite(baseId(pickupSprite(pickup.kind)));
            sign.position = {pickup.position.x, pickup.position.y, pickup.position.z + 1.5};
            sign.width = sign.height = 2.5f;
            sign.ignores_light = true;
            m_scene.sprites.push_back(sign);
        }
    }
}

void WorldEditor::buildScene() {
    updateWorld();
    updateArea();
    updateLines();
    m_scene.instances = m_base;
    m_moving_parts.pose(m_scene, m_part_clock);
    m_scene.lights.clear();
    m_scene.sprites.clear();
    m_scene.fog.is_on = false;
    m_scene.seconds = m_seconds;
    m_scene.sunlight = sunlightAt(sunHeight(), m_hour < 12);
    m_scene.background.panorama.strips = m_drawing.uploaded.sky;
    for (const StandingLights& thing : m_lights) {
        addLightsNow(thing.lights, thing.thing);
    }
    m_scene.windows = m_drawing.windows;
    m_scene.window_light = darknessOf(m_scene.sunlight);
    addOwnProps();
    addEmitters();
    addPickups();
}

namespace {

constexpr DrawColor DARK = {0.05f, 0.03f, 0.02f, 0.8f};
constexpr Rgba ZONE = {0.75f, 0.45f, 1, 1};

}  // namespace

void WorldEditor::addLines(OverlayPainter& painter) const {
    if (m_tab != Tab::RACES || !m_lines || !m_lines->path) {
        return;
    }
    constexpr float ABOVE = 0.5f;  // metres
    const auto at = [&](const Vec3f& place) { return m_camera.onScreen({place.x, place.y, place.z + ABOVE}); };
    LineDrawer lines;
    const auto drawWay = [&](const RaceLines::Way& way, float width, const DrawColor& color, bool is_dashed) {
        std::optional<SDL_FPoint> before;
        for (std::size_t i = 0; i < way.places.size(); i++) {
            const std::optional<SDL_FPoint> now = at(way.places[i]);
            if (before && now && way.goes_on[i - 1] && way.goes_on[i] && (!is_dashed || i % 2 == 0)) {
                lines.line(*before, *now, width, color);
            }
            before = now;
        }
    };
    if (m_shows_traffic) {
        drawWay(m_lines->with_race, 2.5f, {0.35f, 0.75f, 1, 0.9f}, false);
        drawWay(m_lines->against_race, 2.5f, {1, 0.4f, 0.35f, 0.9f}, false);
    }
    if (m_shows_people) {
        drawWay(m_lines->people_left, 2.5f, {0.6f, 1, 0.45f, 0.9f}, true);
        drawWay(m_lines->people_right, 2.5f, {0.6f, 1, 0.45f, 0.9f}, true);
    }
    drawWay(m_lines->middle, 8, DARK, false);
    drawWay(m_lines->middle, 4.5f, {1, 0.85f, 0.2f, 1}, false);
    if (m_shows_police) {
        for (const Vec3f& place : m_lines->police) {
            if (const std::optional<SDL_FPoint> now = at(place)) {
                lines.diamond(*now, 6, {0.3f, 0.45f, 1, 1});
            }
        }
    }
    const auto drawGate = [&](const RaceLines::Gate& gate, const DrawColor& color) {
        const std::optional<SDL_FPoint> left = at(gate.left), right = at(gate.right);
        if (left && right) {
            lines.line(*left, *right, 12, DARK);
            lines.line(*left, *right, 8, color);
        }
    };
    drawGate(m_lines->start, {0.3f, 1, 0.35f, 1});
    drawGate(m_lines->finish, {1, 1, 1, 1});
    lines.paint(painter);
    if (m_selection.race) {
        return;  // its first and last points have names
    }
    const auto drawName = [&](const RaceLines::Gate& gate, const char* key, float up) {
        constexpr TextStyle STYLE = {26, 4.5f, 0, CREAM};
        const Vec3f middle = RR_vec3Scale(RR_vec3Add(gate.left, gate.right), 0.5f);
        if (const std::optional<SDL_FPoint> now = at(middle)) {
            const std::string name = langText(key);
            painter.text(name, now->x - textWidth(name, STYLE) / 2, now->y - up, STYLE);
        }
    };
    drawName(m_lines->start, "world.start", 50);
    drawName(m_lines->finish, "world.finish", 90);
}

// Over everything else, so that none hides behind a house.
void WorldEditor::addZones(OverlayPainter& painter) const {
    constexpr int SIDES = 32;
    constexpr TextStyle NAME = {22, 3.8f, 0, CREAM, true};
    LineDrawer shapes;
    struct Name {
        std::string text;
        SDL_FPoint at;
    };
    std::vector<Name> names;
    const auto draw = [&](const WorldZone& zone, const Rgba& color, bool is_strong) {
        if (RR_vec3Distance(zone.position, m_camera.eye()) - zone.radius > ZONES_SEEN) {
            return;
        }
        std::optional<SDL_FPoint> low_before, high_before;
        for (int i = 0; i <= SIDES; i++) {
            const float angle = 2 * PI * static_cast<float>(i) / SIDES;
            const Vec3f foot = RR_vec3Add(zone.position, {zone.radius * std::cos(angle), zone.radius * std::sin(angle), 0});
            const std::optional<SDL_FPoint> low = m_camera.onScreen(foot), high = m_camera.onScreen(RR_vec3Add(foot, {0, 0, zone.height}));
            if (low && high && low_before && high_before) {
                shapes.quad(*low_before, *low, *high, *high_before, drawColor(color, is_strong ? 0.2f : 0.12f));
                shapes.line(*low_before, *low, is_strong ? 3.0f : 2.0f, drawColor(color, 0.9f));
                shapes.line(*high_before, *high, is_strong ? 3.0f : 2.0f, drawColor(color, 0.9f));
            }
            low_before = low;
            high_before = high;
        }
        if (const std::optional<SDL_FPoint> top = m_camera.onScreen(RR_vec3Add(zone.position, {0, 0, zone.height}))) {
            names.push_back({zone.id.text(), *top});
        }
    };
    const WorldFile& world = m_document.world();
    for (const ModWorld& other : m_worlds) {
        for (const WorldZone& zone : other.world.zones) {
            if (other.mod != m_document.mod()) {
                draw(zone, NOT_OURS, false);
            }
        }
    }
    for (std::size_t i = 0; i < world.zones.size(); i++) {
        const bool is_selected = m_selection.zones.contains(i), is_pointed = !isBusy() && m_has_pointer && m_pointed.zone == i;
        draw(world.zones[i], is_selected ? SELECTED : is_pointed ? POINTED : ZONE, is_selected || is_pointed);
    }
    if (m_new_zone && m_has_pointer) {
        if (const std::optional<Vec3f> place = groundUnder(m_pointer)) {
            WorldZone zone = *m_new_zone;
            zone.position = *place;
            draw(zone, SELECTED, true);
        }
    }
    shapes.paint(painter);
    for (const Name& name : names) {
        painter.text(name.text, name.at.x - textWidth(name.text, NAME) / 2, name.at.y - 30, NAME);
    }
}

void WorldEditor::drawCurves(LineDrawer& lines, std::span<const Bezier2> curves, float height, float width, const DrawColor& color) const {
    std::optional<SDL_FPoint> before;
    for (std::size_t i = 0; i < curves.size(); i++) {
        constexpr int STEPS = 6;
        for (int step = i == 0 ? 0 : 1; step <= STEPS; step++) {
            const Vec2f place = RR_bezier2Point(curves[i], static_cast<float>(step) / STEPS);
            const std::optional<GroundSample> ground = groundNear(m_drawing.assets.world, place.x, place.y, height);
            height = ground ? ground->height : height;
            const std::optional<SDL_FPoint> now = m_camera.onScreen({place.x, place.y, height + 0.3f});
            if (before && now) {
                lines.line(*before, *now, width, color);
            }
            before = now;
        }
    }
}

// The chosen road's line and its points.
void WorldEditor::addHandles(OverlayPainter& painter) const {
    LineDrawer lines;
    if (m_selection.road) {
        const WorldRoad& road = m_document.world().roads[*m_selection.road];
        const auto at = [&](const RoadPoint& point) { return m_camera.onScreen(RR_vec3Add(point.position, {0, 0, point.lift + 0.3f})); };
        for (std::size_t i = 0; i < road.points.size(); i++) {
            const std::optional<SDL_FPoint> now = at(road.points[i]);
            if (now && road.points[i].lift > 0) {
                if (const std::optional<SDL_FPoint> foot = m_camera.onScreen(road.points[i].position)) {
                    lines.line(*now, *foot, 2, {1, 1, 1, 0.7f});
                }
            }
        }
        const auto mesh = std::ranges::find_if(m_drawing.worlds.roads, [&](const RoadMesh& of) { return of.mod == m_document.mod() && of.number == *m_selection.road; });
        if (mesh != m_drawing.worlds.roads.end() && !road.points.empty()) {
            drawCurves(lines, mesh->curves, road.points.front().position.z + road.points.front().lift, 3, drawColor(SELECTED, 0.9f));
        }
        for (std::size_t i = 0; i < road.points.size(); i++) {
            if (const std::optional<SDL_FPoint> now = at(road.points[i])) {
                const bool is_selected = m_selection.points.contains(i), is_pointed = m_pointed.point == i && !isBusy();
                lines.diamond(*now, is_pointed ? 13.0f : 11.0f, DARK);
                lines.diamond(*now, is_pointed ? 10.0f : 8.0f, is_selected ? drawColor(SELECTED) : is_pointed ? drawColor(POINTED) : DrawColor{1, 1, 1, 1});
            }
        }
        if (m_draws_road && m_has_pointer && !road.points.empty()) {
            const std::optional<SDL_FPoint> last = at(road.points.back());
            if (last) {
                lines.line(*last, m_pointer, 2, {1, 1, 1, 0.8f});
            }
        }
    }
    addHookMark(lines);
    if (m_operation && m_operation->axis != Axis::FREE) {
        const Vec3f way = m_operation->axis == Axis::X ? Vec3f{1, 0, 0} : m_operation->axis == Axis::Y ? Vec3f{0, 1, 0} : Vec3f{0, 0, 1};
        const DrawColor color = m_operation->axis == Axis::X ? DrawColor{1, 0.3f, 0.3f, 0.9f} : m_operation->axis == Axis::Y ? DrawColor{0.4f, 1, 0.3f, 0.9f} : DrawColor{0.35f, 0.55f, 1, 0.9f};
        const float reach = m_camera.metresEachUnit(m_operation->middle) * 400;
        const std::optional<SDL_FPoint> a = m_camera.onScreen(RR_vec3Sub(m_operation->middle, RR_vec3Scale(way, reach))), b = m_camera.onScreen(RR_vec3Add(m_operation->middle, RR_vec3Scale(way, reach)));
        if (a && b) {
            lines.line(*a, *b, 2.5f, color);
        }
    }
    if (m_press && m_press->is_frame) {
        const SDL_FPoint a = m_press->at, b = {m_pointer.x, a.y}, c = m_pointer, d = {a.x, m_pointer.y};
        lines.quad(a, b, c, d, drawColor(SELECTED, 0.12f));
        for (const auto& [from, to] : {std::pair(a, b), std::pair(b, c), std::pair(c, d), std::pair(d, a)}) {
            lines.line(from, to, 2, drawColor(SELECTED, 0.9f));
        }
    }
    if (m_uses_gamepad || m_is_flying) {
        const SDL_FRect& area = m_camera.area();
        const SDL_FPoint at = isBusy() || m_press ? m_pointer : SDL_FPoint{area.x + area.w / 2, area.y + area.h / 2};
        for (const float width : {5.0f, 2.0f}) {
            const DrawColor color = width > 3 ? DARK : DrawColor{1, 1, 1, 1};
            lines.line({at.x - 12, at.y}, {at.x + 12, at.y}, width, color);
            lines.line({at.x, at.y - 12}, {at.x, at.y + 12}, width, color);
        }
    }
    lines.paint(painter);
}

Frame WorldEditor::frame(int width, int height) {
    OverlayPainter painter = m_window.begin(width, height);
    const float all = layoutWidth(), right = isRaceOpen() ? all - PANEL_WIDTH : all;
    m_camera.setArea({PANEL_WIDTH, 0, right - PANEL_WIDTH, SCREEN_HEIGHT});
    buildScene();
    painter.clipTo(m_camera.area());
    addZones(painter);
    addLines(painter);
    addRacePoints(painter);
    addHandles(painter);
    if (!isBusy() && m_has_pointer && !m_pointed.owner.empty()) {
        constexpr TextStyle LABEL = {24, 4.0f, 0, CREAM, true};
        painter.text(langText("world.mod", {{"mod", m_pointed.owner}}), m_pointer.x + 24, m_pointer.y + 8, LABEL);
    }
    drawHelp(painter);
    painter.clipToAll();
    drawPanel(painter);
    drawRaceWindow(painter);
    View view;
    view.scene = &m_scene;
    view.camera = m_camera.camera();
    view.left = PANEL_WIDTH / all;
    view.right = right / all;
    Frame frame;
    frame.window = m_window.id();
    frame.overlay = &m_window.overlay();
    frame.views.push_back(view);
    if (const std::optional<View> preview = previewOf(all)) {
        frame.views.push_back(*preview);
    }
    return frame;
}

DrawResult WorldEditor::draw(Uint64 now_ns) {
    moveOn(m_last_ns != 0 ? std::min(static_cast<float>(now_ns - m_last_ns) / 1e9f, 0.1f) : 0);
    m_last_ns = now_ns;
    m_letters.nextFrame();
    const Frame shown = frame();
    return m_drawing.renderer->draw({&shown, 1});
}

RaceEnd runWorldEditor(Drawing& drawing, const Settings& settings, const std::filesystem::path& mods, SDL_Window* window) {
    WorldEditor editor(drawing, settings, mods, window);
    if (!editor.hasWindow()) {
        return RaceEnd::NO_WINDOW;
    }
    while (!editor.isDone()) {
        reportAlive();
        SDL_Event event;
        while (SDL_PollEvent(&event)) {
            editor.handleEvent(event);
        }
        if (editor.wantsQuit()) {
            return RaceEnd::QUIT;
        }
        const DrawResult result = editor.draw(SDL_GetTicksNS());
        if (result == DrawResult::LOST) {
            return RaceEnd::LOST;
        }
        if (result == DrawResult::NOTHING_TO_SHOW) {
            SDL_Delay(16);
        }
    }
    return RaceEnd::LEFT;
}
