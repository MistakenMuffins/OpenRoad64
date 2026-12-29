#include "object_editor.hpp"

#include <algorithm>
#include <cmath>
#include <format>
#include <map>
#include <span>
#include <utility>

#include "assets/model_places.hpp"
#include "core/lang.hpp"
#include "debug/log.hpp"
#include "debug/watchdog.hpp"
#include "game/core/angles.hpp"
#include "game/race/race_content.hpp"
#include "menu/input_labels.hpp"
#include "menu/menu_style.hpp"
#include "program/object_files.hpp"
#include "race_view/object_lights.hpp"
#include "race_view/daylight.hpp"
#include "race_view/figures.hpp"

namespace {

// Enough to try it: sports bikes, cruisers and one of the police.
constexpr const char* SHOWN_BIKES[] = {"base:bike_dumoto_500", "base:bike_dumoto_750", "base:bike_rattler_600"};
constexpr std::size_t MOST_OF_OTHERS = 1;  // of the cruisers and of the police's, whatever their names

constexpr float PANEL_WIDTH = 440;
constexpr float INSET = 24, BUTTON_TOP = 80, BUTTON_HEIGHT = 36, BUTTON_GAP = 4;
constexpr float DRAG_BEGINS = 8;  // layout units: less is a click
constexpr float SPIN = 0.35f;     // radians a second
constexpr float USUAL_DISTANCE = 3.6f, NEAREST = 0.7f, FARTHEST = 9;
constexpr const char* GROUP_KEYS[] = {"editor.bikes", "editor.vehicles", "editor.street_lamps", "editor.others", "editor.buildings"};
static_assert(std::size(GROUP_KEYS) == ObjectEditor::GROUP_COUNT);
// In the order of LightKind.
constexpr const char* KIND_KEYS[] = {"editor.head", "editor.tail", "editor.street", "editor.lantern", "editor.glow", "editor.red", "editor.amber", "editor.green",
                                     "editor.crossing_left", "editor.crossing_right", "editor.warning", "editor.arrow", "editor.blinker"};
static_assert(std::size(KIND_KEYS) == LIGHT_KIND_COUNT);
// The first one is that of the light's kind.
constexpr std::pair<const char*, LightColor> COLORS[] = {
    {"editor.color.usual", {}},           {"editor.color.red", {255, 12, 8}},     {"editor.color.orange", {255, 128, 24}}, {"editor.color.yellow", {255, 224, 64}},
    {"editor.color.green", {48, 255, 96}}, {"editor.color.turquoise", {48, 240, 224}}, {"editor.color.blue", {64, 112, 255}}, {"editor.color.purple", {176, 64, 255}},
    {"editor.color.pink", {255, 80, 176}}, {"editor.color.white", {255, 255, 255}}};
constexpr float TURN_STEP = 15;  // degrees
constexpr float LOWEST_PITCH = 0.02f, HIGHEST_PITCH = 1.3f;
constexpr float VIEW_ANGLE = 40;
constexpr std::size_t MOST_OF_A_KIND = 10;
constexpr float SIZES[] = {0, 0.25f, 0.5f, 0.75f, 1, 1.5f, 2, 3, 4, 6, 8, 12, 16, 20};  // of a glow
constexpr float HALO_SIZES[] = {0, 0.5f, 0.75f, 1, 1.5f, 2, 3, 4, LARGEST_HALO};
constexpr float SNAPS = 0.035f;  // metres: so near to the middle of the thing it is meant to be in the middle

constexpr TextStyle TITLE = {32, 5.5f, 0, CREAM};
constexpr TextStyle HELP = {18, 2.8f, 0, CREAM, false};

// "base:model_car_taxi": car taxi. These are names for makers of mods, and in no language file.
std::string nameOf(const TextId& id) {
    std::string name = objectFileName(id);
    name.erase(name.find('.'));
    std::ranges::replace(name, '_', ' ');
    return name;
}

// Half the height of what the camera sees a metre ahead, in metres.
float halfViewHeight() { return std::tan(VIEW_ANGLE * PI / 360); }

// The size after this one in such a list, or before it. At its end it stays.
float nextOf(std::span<const float> sizes, float size, int direction) {
    const auto next = direction > 0 ? std::ranges::upper_bound(sizes, size) : std::ranges::lower_bound(sizes, size);
    if (direction > 0 ? next == sizes.end() : next == sizes.begin()) {
        return size;
    }
    return direction > 0 ? *next : *(next - 1);
}

Vec3d precise(const Vec3f& place) { return {place.x, place.y, place.z}; }

}  // namespace

ObjectEditor::ObjectEditor(Drawing& drawing, const Settings& settings, std::string object_folder, SDL_Window* window)
    : m_drawing(drawing),
      m_settings(settings),
      m_folder(std::move(object_folder)),
      m_letters(*drawing.renderer),
      m_pictures(drawing, settings),
      m_window(*drawing.renderer, m_letters, m_pictures, {.title = "Open Road 64", .place = std::nullopt, .vsync = settings.vsync}, window) {
    const Content content = raceContent(drawing.assets);
    std::size_t cruisers = 0, police = 0;
    for (const auto& [id, kind] : content.bikes) {
        const bool is_police = id.text().find("police") != std::string::npos || id.text().find("cop") != std::string::npos;
        bool is_shown = std::ranges::find(SHOWN_BIKES, id.text()) != std::end(SHOWN_BIKES);
        if (!is_shown && is_police) {
            is_shown = police++ < MOST_OF_OTHERS;
        } else if (!is_shown && kind.tuning.is_cruiser) {
            is_shown = cruisers++ < MOST_OF_OTHERS;
        }
        const TextId model_id = bikeModel(id);
        const Model* const model = drawing.assets.models.find(model_id);
        if (is_shown && model != nullptr && !model->levels.empty()) {
            m_objects[BIKES].push_back({id, langText(kind.name_key), model, drawing.uploaded.model(model_id)});
        }
    }
    for (const auto& [id, sort] : worldObjects(drawing.assets)) {
        const int group = sort == ObjectSort::VEHICLE ? VEHICLES : sort == ObjectSort::STREET_LAMP ? STREET_LAMPS : OTHERS;
        m_objects[static_cast<std::size_t>(group)].push_back({id, nameOf(id), drawing.assets.models.find(id), drawing.uploaded.model(id)});
    }
    if (m_objects[BIKES].empty()) {
        LOG_ERROR("editor", "there are no bikes");
        m_is_done = true;
        return;
    }
    addBuildings();
    buildFloor();
    // Night is only seen with the sunlight on, whatever the player has.
    RenderSettings shown = renderSettings(settings);
    shown.has_sunlight = true;
    drawing.renderer->setSettings(shown);
    SDL_ShowCursor();
}

ObjectEditor::~ObjectEditor() {
    m_drawing.renderer->setSettings(renderSettings(m_settings));
    for (const EditedObject& building : m_objects[BUILDINGS]) {
        m_drawing.renderer->remove(building.uploaded);
    }
    m_drawing.renderer->remove(m_floor);
    m_drawing.renderer->remove(m_floor_picture);
}

// Those with windows come first.
void ObjectEditor::addBuildings() {
    m_buildings = findBuildings(m_drawing.assets.world);
    const auto has_windows = [this](const Building& building) {
        return std::ranges::any_of(building.model.levels.front().parts, [this](const ModelPart& part) { return m_drawing.assets.windows.contains(part.texture); });
    };
    std::ranges::stable_partition(m_buildings, has_windows);
    std::map<TextId, int> count;  // so many have the same wall
    for (const Building& building : m_buildings) {
        const auto pictureOf = [this](const ModelPart& part) { return PartPicture{m_drawing.uploaded.texture(part.texture), PartPicture::OWN}; };
        const ModelId uploaded = m_drawing.renderer->addModel(building.model, {pictureOf, {}}, building.texture.text());
        std::string name = nameOf(building.texture);
        for (const std::string_view start : {"texture ", "b "}) {
            if (name.starts_with(start)) {
                name.erase(0, start.size());
            }
        }
        if (const int number = ++count[building.texture]; number > 1) {
            name += std::format(" - {}", number);
        }
        m_objects[BUILDINGS].push_back({building.texture, std::move(name), &building.model, uploaded});
    }
}

// Asphalt with a line across it now and then, on which one sees how far the light goes.
void ObjectEditor::buildFloor() {
    constexpr int SIZE = 64;
    constexpr float HALF = 400, TILE = 4;  // metres
    Texture picture;
    picture.width = picture.height = SIZE;
    std::uint32_t noise = 1;
    for (int i = 0; i < SIZE * SIZE; i++) {
        noise = noise * 1664525u + 1013904223u;
        const bool is_line = i / SIZE == 0 || i % SIZE == 0;
        const auto gray = static_cast<std::uint8_t>((is_line ? 120 : 84) + (noise >> 28));
        picture.pixels.insert(picture.pixels.end(), {gray, gray, gray, 255});
    }
    m_floor_picture = m_drawing.renderer->addTexture(picture, "editor floor");
    Mesh mesh;
    for (const auto& [x, y] : {std::pair{-HALF, -HALF}, {HALF, -HALF}, {HALF, HALF}, {-HALF, HALF}}) {
        mesh.vertices.push_back({{x, y, 0}, {0, 0, 1}, x / TILE, y / TILE});
    }
    mesh.indices = {0, 1, 2, 0, 2, 3};
    mesh.parts = {{0, 6, {m_floor_picture, PartPicture::OWN}}};
    m_floor = m_drawing.renderer->addMesh(mesh, "editor floor");
}

// --- The bike and its lamps ---

std::span<const ObjectLight> ObjectEditor::lamps() const {
    const auto found = m_drawing.assets.object_lights.find(shown().id);
    return found != m_drawing.assets.object_lights.end() ? std::span<const ObjectLight>(found->second) : std::span<const ObjectLight>();
}

void ObjectEditor::setLamps(std::vector<ObjectLight> lamps) {
    m_drawing.assets.object_lights[shown().id] = std::move(lamps);
    save();
}

void ObjectEditor::save() {
    m_message = saveObjectLook(m_folder, shown().id, lamps(), ignoresLight()) ? langText("editor.saved", {{"file", objectFileName(shown().id)}})
                                                                              : langText("editor.not_saved");
}

Vec3f ObjectEditor::standsAt() const {
    const Model& model = *shown().model;
    return {-(model.lowest.x + model.highest.x) / 2, -(model.lowest.y + model.highest.y) / 2, -model.lowest.z};
}

float ObjectEditor::size() const {
    constexpr float BIKE = 2.2f;  // metres
    const Vec3f extent = RR_vec3Sub(shown().model->highest, shown().model->lowest);
    return std::max({extent.x, extent.y, extent.z * 1.4f, BIKE}) / BIKE;  // the picture is less high than wide, and seen from above
}

void ObjectEditor::chooseGroup(int direction) {
    stopPlacing();
    do {
        m_group = (m_group + (direction < 0 ? GROUP_COUNT - 1 : 1)) % GROUP_COUNT;
    } while (all().empty());
    m_object = 0;
    nowShown();
}

void ObjectEditor::chooseObject(int direction) {
    stopPlacing();
    const std::size_t count = all().size();
    m_object = (m_object + (direction < 0 ? count - 1 : 1)) % count;
    nowShown();
}

void ObjectEditor::nowShown() {
    m_message.clear();
    m_looked_at = {};
    m_distance = USUAL_DISTANCE;
    m_glow = lamps().empty() ? 1 : lamps().front().glow;
    m_halo = lamps().empty() ? 1 : lamps().front().halo;
    m_turn = front();
    if (isBuilding()) {
        const auto found = m_drawing.assets.windows.find(shown().id);
        m_glow = found != m_drawing.assets.windows.end() ? found->second.glow : 1;
        m_spins = false;
        m_heading = 0.2f;
    }
}

void ObjectEditor::press(int button, int direction) {
    m_button = button;
    switch (button) {
        case BUTTON_GROUP: chooseGroup(direction); break;
        case BUTTON_OBJECT: chooseObject(direction); break;
        case BUTTON_KIND: changeKind(direction); break;
        case BUTTON_PLACE: beginPlacing(m_kind); break;
        case BUTTON_COLOR: changeColor(direction); break;
        case BUTTON_TURN: changeTurn(direction); break;
        case BUTTON_WINDOW: beginMarking(); break;
        case BUTTON_SIZE: changeSize(direction); break;
        case BUTTON_HALO: changeHalo(direction); break;
        case BUTTON_PAIRS: m_in_pairs = !m_in_pairs; break;
        case BUTTON_INSIDE:
            m_is_inside = !m_is_inside;
            m_depth = 0;
            break;
        case BUTTON_CLEAR: clear(); break;
        case BUTTON_IGNORE: switchIgnoresLight(); break;
        case BUTTON_DARK: m_is_dark = !m_is_dark; break;
        default:
            stopPlacing();
            m_is_done = true;
            break;
    }
}

void ObjectEditor::clear() {
    stopPlacing();
    if (lamps().empty() && windowCount() == 0) {
        if (!isBuilding()) {
            setLamps(ownLamps());
        }
        return;
    }
    if (!isBuilding()) {
        setLamps({});
    }
    for (const TextId& picture : pictures()) {
        if (const auto found = m_drawing.assets.windows.find(picture); found != m_drawing.assets.windows.end()) {
            changeWindows(picture, {{}, found->second.glow});
        }
    }
}

void ObjectEditor::switchIgnoresLight() {
    if (isBuilding()) {
        m_message = langText("editor.only_windows");
        return;
    }
    if (m_drawing.assets.ignore_light.erase(shown().id) == 0) {
        m_drawing.assets.ignore_light.insert(shown().id);
    }
    save();
}

// The camera stays where it is, so that one light can be put exactly as another.
void ObjectEditor::beginPlacing(LightKind kind) {
    stopPlacing();
    if (isBuilding()) {
        m_message = langText("editor.only_windows");
        return;
    }
    m_placing = m_kind = kind;
    m_spins = false;
    m_message.clear();
}

void ObjectEditor::beginMarking() {
    stopPlacing();
    m_marks = true;
    m_spins = false;
    m_message.clear();
}

void ObjectEditor::stopPlacing() {
    if (m_before_pick) {
        m_drawing.assets.object_lights[shown().id] = std::move(*m_before_pick);
        m_before_pick.reset();
    }
    m_placing.reset();
    m_corner.reset();
    m_marks = false;
    m_depth = 0;
}

void ObjectEditor::place() { m_marks ? markCorner() : placeLamp(); }

void ObjectEditor::placeLamp() {
    const std::vector<ObjectLight> placed = lampsAtPointer();
    if (placed.empty() || !meetModel(*shown().model, eyeFromObject(), rayThrough(m_pointer))) {
        m_message = langText("editor.beside");
        return;
    }
    std::vector<ObjectLight> all(lamps().begin(), lamps().end());
    for (const ObjectLight& lamp : placed) {
        // The oldest makes room.
        if (std::ranges::count(all, lamp.kind, &ObjectLight::kind) >= static_cast<std::ptrdiff_t>(MOST_OF_A_KIND)) {
            all.erase(std::ranges::find(all, lamp.kind, &ObjectLight::kind));
        } else if (all.size() >= MOST_OBJECT_LIGHTS) {
            all.erase(all.begin());
        }
        all.push_back(lamp);
    }
    m_before_pick.reset();
    stopPlacing();
    setLamps(std::move(all));
}

// The one nearest to the mouse, if it is near.
std::optional<std::size_t> ObjectEditor::lampAt(SDL_FPoint mouse) const {
    constexpr float NEAR = 40;  // layout units
    std::optional<std::size_t> nearest;
    float distance = NEAR;
    for (std::size_t i = 0; i < lamps().size(); i++) {
        const std::optional<SDL_FPoint> at = onScreen(lamps()[i].position);
        if (at && std::hypot(at->x - mouse.x, at->y - mouse.y) < distance) {
            nearest = i;
            distance = std::hypot(at->x - mouse.x, at->y - mouse.y);
        }
    }
    return nearest;
}

// With its twin, if they are placed in pairs. It stays as deep in the thing as it was.
void ObjectEditor::pickUpAt(SDL_FPoint mouse) {
    constexpr float SAME = 0.05f;  // metres
    const std::optional<std::size_t> number = lampAt(mouse);
    if (!number) {
        return;
    }
    std::vector<ObjectLight> all(lamps().begin(), lamps().end());
    const ObjectLight light = all[*number];
    const std::optional<ObjectLight> twin = twinOf(light);
    const std::vector<ObjectLight> before = all;
    all.erase(all.begin() + static_cast<std::ptrdiff_t>(*number));
    if (m_in_pairs && twin) {
        std::erase_if(all, [&](const ObjectLight& other) { return other.kind == light.kind && RR_vec3Distance(other.position, twin->position) < SAME; });
    }
    beginPlacing(light.kind);
    m_before_pick = before;
    m_drawing.assets.object_lights[shown().id] = std::move(all);
    m_glow = light.glow;
    m_halo = light.halo;
    m_turn = light.turn;
    m_color = light.color;
    m_depth = RR_vec3Distance(eyeFromObject(), light.position) - usualDepth(hitsOf(*shown().model, eyeFromObject(), rayThrough(mouse)));
}

// A light before a window.
void ObjectEditor::takeOffAt(SDL_FPoint mouse) {
    if (const std::optional<std::size_t> number = lampAt(mouse)) {
        std::vector<ObjectLight> all(lamps().begin(), lamps().end());
        all.erase(all.begin() + static_cast<std::ptrdiff_t>(*number));
        setLamps(std::move(all));
        return;
    }
    const std::optional<PicturePlace> at = pictureAt(mouse);
    const auto found = at ? m_drawing.assets.windows.find(at->texture) : m_drawing.assets.windows.end();
    if (found == m_drawing.assets.windows.end()) {
        return;
    }
    TextureWindows windows = found->second;
    const auto is_here = [&at](const TextureWindow& window) { return at->x >= window.left && at->x < window.right && at->y >= window.top && at->y < window.bottom; };
    if (std::erase_if(windows.windows, is_here) > 0) {
        changeWindows(at->texture, std::move(windows));
    }
}

// Of the light in the hand. With an empty hand of all that are on the thing, and on a building always of its windows.
void ObjectEditor::changeSize(int direction) {
    m_glow = nextOf(SIZES, m_glow, direction);
    if (m_marks || isBuilding()) {
        for (const TextId& picture : pictures()) {
            if (const auto found = m_drawing.assets.windows.find(picture); found != m_drawing.assets.windows.end()) {
                changeWindows(picture, {found->second.windows, m_glow});
            }
        }
    } else {
        changeAll(&ObjectLight::glow, m_glow);
    }
}

void ObjectEditor::changeHalo(int direction) {
    m_halo = nextOf(HALO_SIZES, m_halo, direction);
    if (!isBuilding()) {
        changeAll(&ObjectLight::halo, m_halo);
    }
}

void ObjectEditor::changeAll(float ObjectLight::* value, float to) {
    if (m_placing || lamps().empty()) {
        return;
    }
    std::vector<ObjectLight> all(lamps().begin(), lamps().end());
    for (ObjectLight& light : all) {
        light.*value = to;
    }
    setLamps(std::move(all));
}

void ObjectEditor::changeKind(int direction) {
    stopPlacing();
    m_kind = static_cast<LightKind>((static_cast<int>(m_kind) + (direction < 0 ? LIGHT_KIND_COUNT - 1 : 1)) % LIGHT_KIND_COUNT);
}

// Of the light in the hand, or of the next one. A colour from a file that isn't in the list is left for the first one.
void ObjectEditor::changeColor(int direction) {
    const auto* const found = std::ranges::find(COLORS, m_color, &std::pair<const char*, LightColor>::second);
    constexpr std::ptrdiff_t COUNT = std::size(COLORS);
    m_color = found == std::end(COLORS) ? LightColor() : COLORS[(found - COLORS + (direction < 0 ? COUNT - 1 : 1)) % COUNT].second;
}

void ObjectEditor::changeTurn(int direction) { m_turn = std::remainder(m_turn + static_cast<float>(direction) * TURN_STEP, 360.0f); }

float ObjectEditor::front() const { return isBuilding() ? 0 : frontOf(shown().id, *shown().model); }

std::vector<ObjectLight> ObjectEditor::ownLamps() const { return usualLights(m_group == BIKES ? bikeModel(shown().id) : shown().id, *shown().model, m_drawing.assets.textures); }

// To the side of the thing: y, or x for one whose front is along y.
float Vec3f::*ObjectEditor::sideways() const { return std::abs(front()) == 90 ? &Vec3f::x : &Vec3f::y; }

// None for a light in the middle.
std::optional<ObjectLight> ObjectEditor::twinOf(const ObjectLight& light) const {
    float Vec3f::*const side = sideways();
    const float middle = (shown().model->lowest.*side + shown().model->highest.*side) / 2;
    if (std::abs(light.position.*side - middle) < SNAPS) {
        return std::nullopt;
    }
    ObjectLight twin = light;
    twin.position.*side = 2 * middle - light.position.*side;
    twin.turn = std::remainder(2 * front() - light.turn, 360.0f);
    return twin;
}

// On the thing where it is met, or halfway to where the ray comes out again, else in the air beside it.
float ObjectEditor::usualDepth(const std::vector<ModelHit>& hits) const {
    constexpr float OUT = 0.015f, THICK = 0.02f;  // metres
    if (hits.empty()) {
        return m_distance * size();
    }
    const float first = hits.front().distance;
    if (m_is_inside) {
        const auto second = std::ranges::find_if(hits, [first](const ModelHit& hit) { return hit.distance > first + THICK; });
        return second != hits.end() ? (first + second->distance) / 2 : first;
    }
    return first - OUT;
}

std::vector<ObjectLight> ObjectEditor::lampsAtPointer() const {
    if (!m_placing || !m_has_pointer) {
        return {};
    }
    const Vec3f eye = eyeFromObject();
    const Vec3f ray = rayThrough(m_pointer);
    const std::vector<ModelHit> hits = hitsOf(*shown().model, eye, ray);
    ObjectLight light = {*m_placing, RR_vec3Add(eye, RR_vec3Scale(ray, usualDepth(hits) + m_depth)), m_glow, m_turn, m_color, m_halo};
    const std::optional<ObjectLight> twin = twinOf(light);
    if (!twin && !hits.empty()) {
        light.position.*sideways() = (shown().model->lowest.*sideways() + shown().model->highest.*sideways()) / 2;
    }
    return m_in_pairs && twin ? std::vector{light, *twin} : std::vector{light};
}

// --- Windows ---

std::vector<TextId> ObjectEditor::pictures() const {
    std::vector<TextId> all;
    for (const ModelPart& part : shown().model->levels.front().parts) {
        if (part.texture != TextId() && std::ranges::find(all, part.texture) == all.end()) {
            all.push_back(part.texture);
        }
    }
    return all;
}

std::size_t ObjectEditor::windowCount() const {
    std::size_t count = 0;
    for (const TextId& picture : pictures()) {
        const auto found = m_drawing.assets.windows.find(picture);
        count += found != m_drawing.assets.windows.end() ? found->second.windows.size() : 0;
    }
    return count;
}

void ObjectEditor::changeWindows(const TextId& texture, TextureWindows windows) {
    m_message = saveWindows(m_folder, texture, windows) ? langText("editor.saved_windows") : langText("editor.not_saved");
    m_drawing.assets.windows[texture] = std::move(windows);
    updateWindows(m_drawing);
}

std::optional<ObjectEditor::PicturePlace> ObjectEditor::pictureAt(SDL_FPoint mouse) const {
    const std::vector<ModelHit> hits = hitsOf(*shown().model, eyeFromObject(), rayThrough(mouse));
    const Texture* const texture = hits.empty() ? nullptr : m_drawing.assets.textures.find(hits.front().part->texture);
    if (texture == nullptr) {
        return std::nullopt;
    }
    const auto pixel = [](float part, int size) { return std::min(static_cast<int>((part - std::floor(part)) * static_cast<float>(size)), size - 1); };
    return PicturePlace{hits.front().part->texture, pixel(hits.front().u, texture->width), pixel(hits.front().v, texture->height)};
}

std::optional<std::pair<TextId, TextureWindow>> ObjectEditor::windowAtPointer() const {
    const std::optional<PicturePlace> at = m_marks && m_has_pointer ? pictureAt(m_pointer) : std::nullopt;
    if (!at) {
        return std::nullopt;
    }
    const PicturePlace& first = m_corner && m_corner->texture == at->texture ? *m_corner : *at;
    return std::pair{at->texture, TextureWindow{std::min(first.x, at->x), std::min(first.y, at->y), std::max(first.x, at->x) + 1, std::max(first.y, at->y) + 1}};
}

void ObjectEditor::markCorner() {
    const auto marked = windowAtPointer();
    if (!marked) {
        m_message = langText("editor.beside");
        return;
    }
    const auto& [texture, window] = *marked;
    if (!m_corner) {
        m_corner = pictureAt(m_pointer);
        return;
    }
    if (m_corner->texture != texture) {
        m_message = langText("editor.other_picture");
        return;
    }
    m_corner.reset();  // the next one can be marked at once
    TextureWindows windows = m_drawing.assets.windows[texture];
    if (windows.windows.size() >= MOST_WINDOWS) {
        windows.windows.erase(windows.windows.begin());
    }
    windows.windows.push_back(window);
    windows.glow = m_glow;
    changeWindows(texture, std::move(windows));
}

// --- The camera ---

float ObjectEditor::viewLeft() const { return PANEL_WIDTH / std::max(m_window.width(), PANEL_WIDTH * 1.5f); }

float ObjectEditor::zoomAcross() const {
    const float across = m_window.width() * (1 - viewLeft());
    return 1 / halfViewHeight() * SCREEN_HEIGHT / (across * camera().stretch);
}

// A little below the real middle.
float ObjectEditor::middleHeight() const { return (shown().model->highest.z - shown().model->lowest.z) * 0.45f; }

Camera ObjectEditor::camera() const {
    Camera camera;
    camera.view_angle = VIEW_ANGLE;
    camera.near_limit = 0.1f;
    camera.far_limit = 0;
    const Vec3d middle = precise(RR_vec3Add(m_looked_at, {0, 0, middleHeight()}));
    const float distance = m_distance * size();
    // Never below the floor.
    camera.eye = {middle.x + distance * std::cos(m_heading) * std::cos(m_pitch), middle.y + distance * std::sin(m_heading) * std::cos(m_pitch),
                  std::max(middle.z + distance * std::sin(m_pitch), 0.15)};
    lookAt(camera, middle);
    return camera;
}

Vec3f ObjectEditor::eyeFromObject() const {
    const Vec3d eye = camera().eye;
    return RR_vec3Sub({static_cast<float>(eye.x), static_cast<float>(eye.y), static_cast<float>(eye.z)}, standsAt());
}

// As on a map: what is under the mouse stays there. Going away again, the whole thing comes back to the middle.
void ObjectEditor::zoom(float steps) {
    constexpr float EACH = 0.88f;
    const float before = m_distance;
    m_distance = std::clamp(m_distance * std::pow(EACH, steps), NEAREST / size(), FARTHEST);
    const float part = m_distance / before;
    if (part < 1) {
        if (const std::optional<Vec3f> met = m_has_pointer ? meetModel(*shown().model, eyeFromObject(), rayThrough(m_pointer)) : std::nullopt) {
            const Vec3f wanted = RR_vec3Sub(RR_vec3Add(*met, standsAt()), {0, 0, middleHeight()});
            m_looked_at = RR_vec3Lerp(wanted, m_looked_at, part);
        }
    } else {
        m_looked_at = m_distance >= USUAL_DISTANCE ? Vec3f{} : RR_vec3Scale(m_looked_at, 1 / part);
    }
}

namespace {

struct Axes {
    Vec3f right, up;
};
Axes axesOf(const Camera& camera) {
    Vec3f right = RR_vec3Cross(camera.forward, {0, 0, 1});
    RR_vec3Normalize(right);
    return {right, RR_vec3Cross(right, camera.forward)};
}

}  // namespace

Vec3f ObjectEditor::rayThrough(SDL_FPoint point) const {
    const Camera seen = camera();
    const auto [right, up] = axesOf(seen);
    const float left = viewLeft() * m_window.width();
    const float x = (point.x - left) / (m_window.width() - left) * 2 - 1;
    const float y = 1 - point.y / SCREEN_HEIGHT * 2;
    Vec3f ray = RR_vec3Add(seen.forward, RR_vec3Add(RR_vec3Scale(right, x / zoomAcross()), RR_vec3Scale(up, y * halfViewHeight())));
    RR_vec3Normalize(ray);
    return ray;
}

std::optional<SDL_FPoint> ObjectEditor::onScreen(const Vec3f& place) const {
    const Camera seen = camera();
    const auto [right, up] = axesOf(seen);
    const Vec3f from_eye = RR_vec3Sub(RR_vec3Add(place, standsAt()), {static_cast<float>(seen.eye.x), static_cast<float>(seen.eye.y), static_cast<float>(seen.eye.z)});
    const float ahead = RR_vec3Dot(from_eye, seen.forward);
    if (ahead <= seen.near_limit) {
        return std::nullopt;
    }
    const float left = viewLeft() * m_window.width();
    const float x = RR_vec3Dot(from_eye, right) * zoomAcross() / ahead;
    const float y = RR_vec3Dot(from_eye, up) / halfViewHeight() / ahead;
    return SDL_FPoint{left + (x + 1) / 2 * (m_window.width() - left), (1 - y) / 2 * SCREEN_HEIGHT};
}

void ObjectEditor::turn(float across, float up) {
    m_spins = false;
    m_heading = std::remainder(m_heading + across, 2 * PI);
    m_pitch = std::clamp(m_pitch + up, LOWEST_PITCH, HIGHEST_PITCH);
}

void ObjectEditor::moveOn(float seconds) {
    constexpr float STICK_TURN = 2.5f, KEY_POINTER = 420, DEEPER = 0.5f;  // each second
    if (m_spins) {
        m_heading = std::remainder(m_heading + SPIN * seconds, 2 * PI);
    }
    if (const float way = m_zoom_keys + m_zoom_triggers; way != 0) {
        constexpr float ZOOM = 6;
        zoom(way * ZOOM * seconds);
    }
    if (m_right_stick.x != 0 || m_right_stick.y != 0) {
        turn(-m_right_stick.x * STICK_TURN * seconds, m_right_stick.y * STICK_TURN * seconds);
    }
    m_depth += m_placing ? m_depth_keys * DEEPER * size() * seconds : 0;
    if (isBusy()) {
        const float x = static_cast<float>(m_held[1]) - static_cast<float>(m_held[0]) + m_left_stick.x;
        const float y = static_cast<float>(m_held[3]) - static_cast<float>(m_held[2]) + m_left_stick.y;
        if (x != 0 || y != 0) {
            m_pointer.x = std::clamp(m_pointer.x + x * KEY_POINTER * seconds, PANEL_WIDTH + 1, m_window.width());
            m_pointer.y = std::clamp(m_pointer.y + y * KEY_POINTER * seconds, 0.0f, SCREEN_HEIGHT);
        }
    }
}

// --- Input ---

// What moves something for as long as it is held.
void ObjectEditor::noteHeld(const SDL_Event& event) {
    const bool is_down = event.type == SDL_EVENT_KEY_DOWN || event.type == SDL_EVENT_GAMEPAD_BUTTON_DOWN;
    if (is_down || event.type == SDL_EVENT_KEY_UP || event.type == SDL_EVENT_GAMEPAD_BUTTON_UP) {
        const bool is_key = event.type == SDL_EVENT_KEY_DOWN || event.type == SDL_EVENT_KEY_UP;
        constexpr SDL_Scancode KEYS[4] = {SDL_SCANCODE_LEFT, SDL_SCANCODE_RIGHT, SDL_SCANCODE_UP, SDL_SCANCODE_DOWN};
        constexpr SDL_GamepadButton BUTTONS[4] = {SDL_GAMEPAD_BUTTON_DPAD_LEFT, SDL_GAMEPAD_BUTTON_DPAD_RIGHT, SDL_GAMEPAD_BUTTON_DPAD_UP, SDL_GAMEPAD_BUTTON_DPAD_DOWN};
        for (std::size_t i = 0; i < m_held.size(); i++) {
            if (is_key ? event.key.scancode == KEYS[i] : event.gbutton.button == BUTTONS[i]) {
                m_held[i] = is_down;
            }
        }
        if (is_key) {
            const SDL_Scancode code = event.key.scancode;
            const float way = code == SDL_SCANCODE_EQUALS || code == SDL_SCANCODE_KP_PLUS ? 1.0f : code == SDL_SCANCODE_MINUS || code == SDL_SCANCODE_KP_MINUS ? -1.0f : 0.0f;
            m_zoom_keys = way != 0 ? (is_down ? way : 0) : m_zoom_keys;
        }
        const bool is_further = is_key ? event.key.scancode == SDL_SCANCODE_R : event.gbutton.button == SDL_GAMEPAD_BUTTON_NORTH;
        const bool is_nearer = is_key ? event.key.scancode == SDL_SCANCODE_F : event.gbutton.button == SDL_GAMEPAD_BUTTON_WEST;
        if (is_further || is_nearer) {
            m_depth_keys = !is_down ? 0.0f : is_further ? 1.0f : -1.0f;
        }
    } else if (event.type == SDL_EVENT_GAMEPAD_AXIS_MOTION) {
        constexpr float MIDDLE = 0.2f;
        const float full = static_cast<float>(event.gaxis.value) / 32767;
        const float value = std::abs(full) < MIDDLE ? 0 : full;
        switch (event.gaxis.axis) {
            case SDL_GAMEPAD_AXIS_LEFTX: m_left_stick.x = value; break;
            case SDL_GAMEPAD_AXIS_LEFTY: m_left_stick.y = value; break;
            case SDL_GAMEPAD_AXIS_RIGHTX: m_right_stick.x = value; break;
            case SDL_GAMEPAD_AXIS_RIGHTY: m_right_stick.y = value; break;
            case SDL_GAMEPAD_AXIS_RIGHT_TRIGGER: m_zoom_triggers = value; break;
            case SDL_GAMEPAD_AXIS_LEFT_TRIGGER: m_zoom_triggers = -value; break;
            default: break;
        }
    } else if (event.type == SDL_EVENT_WINDOW_FOCUS_LOST) {
        m_held = {};
        m_zoom_keys = m_zoom_triggers = m_depth_keys = 0;
        m_pressed_at.reset();
        m_is_dragging = false;
    }
}

void ObjectEditor::handleEvent(const SDL_Event& event) {
    if (event.type == SDL_EVENT_QUIT || event.type == SDL_EVENT_WINDOW_CLOSE_REQUESTED) {
        m_wants_quit = true;
        return;
    }
    if (event.type == SDL_EVENT_GAMEPAD_ADDED) {
        SDL_OpenGamepad(event.gdevice.which);
    }
    if (m_objects[BIKES].empty()) {
        return;
    }
    if ((event.type == SDL_EVENT_KEY_DOWN && event.key.scancode == SDL_SCANCODE_C) || (event.type == SDL_EVENT_GAMEPAD_BUTTON_DOWN && event.gbutton.button == SDL_GAMEPAD_BUTTON_RIGHT_STICK)) {
        changeColor(1);
        return;
    }
    noteHeld(event);
    const MenuPress press = m_input.read(event);
    if (isMouse(event)) {
        handleMouse(event);
    } else if (!press.repeat || press.action == MenuAction::PREVIOUS_TAB || press.action == MenuAction::NEXT_TAB) {
        act(press.action);
    }
}

std::optional<int> ObjectEditor::buttonAt(SDL_FPoint mouse) {
    for (int button = 0; button < BUTTON_COUNT; button++) {
        const SDL_FRect rect = buttonRect(button);
        if (SDL_PointInRectFloat(&mouse, &rect)) {
            return button;
        }
    }
    return std::nullopt;
}

void ObjectEditor::turnWheel(const SDL_MouseWheelEvent& wheel) {
    constexpr float DEEPER = 0.02f;  // metres for each step, on a bike
    const SDL_Keymod keys = SDL_GetModState();
    const float steps = wheel.y != 0 ? wheel.y : wheel.x;  // some systems turn it round with Shift
    if ((keys & SDL_KMOD_ALT) != 0 && steps != 0) {
        changeTurn(steps > 0 ? 1 : -1);
    } else if ((keys & SDL_KMOD_CTRL) != 0 && steps != 0) {
        changeSize(steps > 0 ? 1 : -1);
    } else if ((keys & SDL_KMOD_SHIFT) != 0 && m_placing) {
        m_depth += steps * DEEPER * size();
    } else {
        zoom(wheel.y);
    }
}

void ObjectEditor::handleMouse(const SDL_Event& event) {
    constexpr float RADIANS_EACH_UNIT = 0.007f;
    constexpr float BACK_PART = 0.25f;  // of a button's width, at its left: a click there goes to the choice before
    if (event.type == SDL_EVENT_MOUSE_WHEEL) {
        turnWheel(event.wheel);
        return;
    }
    const bool is_motion = event.type == SDL_EVENT_MOUSE_MOTION;
    const SDL_FPoint mouse = is_motion ? m_window.toLayout(event.motion.x, event.motion.y) : m_window.toLayout(event.button.x, event.button.y);
    const SDL_FPoint before = std::exchange(m_pointer, mouse);
    m_has_pointer = mouse.x > PANEL_WIDTH;
    if (is_motion) {
        if (m_pressed_at) {
            m_is_dragging |= std::hypot(mouse.x - m_pressed_at->x, mouse.y - m_pressed_at->y) > DRAG_BEGINS;
            if (m_is_dragging) {
                turn(-(mouse.x - before.x) * RADIANS_EACH_UNIT, (mouse.y - before.y) * RADIANS_EACH_UNIT);
            }
            return;
        }
        m_button = buttonAt(mouse).value_or(m_button);
    } else if (event.type == SDL_EVENT_MOUSE_BUTTON_DOWN && event.button.button == SDL_BUTTON_LEFT) {
        if (m_has_pointer) {
            m_pressed_at = mouse;
            return;
        }
        if (const std::optional<int> button = buttonAt(mouse)) {
            const SDL_FRect rect = buttonRect(*button);
            press(*button, mouse.x < rect.x + rect.w * BACK_PART ? -1 : 1);
        }
    } else if (event.type == SDL_EVENT_MOUSE_BUTTON_UP && event.button.button == SDL_BUTTON_LEFT) {
        const bool was_click = m_pressed_at && !m_is_dragging;
        m_pressed_at.reset();
        m_is_dragging = false;
        if (was_click) {
            isBusy() ? place() : pickUpAt(mouse);
        }
    } else if (event.type == SDL_EVENT_MOUSE_BUTTON_DOWN && event.button.button == SDL_BUTTON_RIGHT) {
        if (isBusy()) {
            stopPlacing();
        } else if (m_has_pointer) {
            takeOffAt(mouse);
        } else {
            m_is_done = true;
        }
    }
}

void ObjectEditor::act(MenuAction action) {
    constexpr float TURN = 0.3f;
    switch (action) {
        // With a light in the hand they turn that. The right stick turns the thing.
        case MenuAction::PREVIOUS_TAB: m_placing ? changeTurn(-1) : turn(-TURN, 0); return;
        case MenuAction::NEXT_TAB: m_placing ? changeTurn(1) : turn(TURN, 0); return;
        case MenuAction::BACK:
            if (isBusy()) {
                stopPlacing();
            } else {
                m_is_done = true;
            }
            return;
        default: break;
    }
    if (isBusy()) {  // the arrows move the light
        if (action == MenuAction::CONFIRM) {
            place();
        }
        return;
    }
    switch (action) {
        case MenuAction::UP: m_button = (m_button + BUTTON_COUNT - 1) % BUTTON_COUNT; break;
        case MenuAction::DOWN: m_button = (m_button + 1) % BUTTON_COUNT; break;
        case MenuAction::LEFT:
        case MenuAction::RIGHT: {
            const bool has_choices = m_button == BUTTON_GROUP || m_button == BUTTON_KIND || m_button == BUTTON_SIZE || m_button == BUTTON_HALO || m_button == BUTTON_COLOR || m_button == BUTTON_TURN;
            const int button = m_button;
            press(has_choices ? button : BUTTON_OBJECT, action == MenuAction::LEFT ? -1 : 1);
            m_button = button;
            break;
        }
        case MenuAction::CONFIRM:
            press(m_button);
            if (isBusy()) {
                m_pointer = {(PANEL_WIDTH + m_window.width()) / 2, SCREEN_HEIGHT / 2};
                m_has_pointer = true;
            }
            break;
        default: break;
    }
}

// --- Drawing ---

SDL_FRect ObjectEditor::buttonRect(int button) {
    return {INSET, BUTTON_TOP + static_cast<float>(button) * (BUTTON_HEIGHT + BUTTON_GAP), PANEL_WIDTH - 2 * INSET, BUTTON_HEIGHT};
}

void ObjectEditor::buildScene() {
    constexpr float NIGHT = -24, DAY = 45;
    m_scene.instances.clear();
    m_scene.lights.clear();
    m_scene.fog.is_on = false;  // a large building is far away
    m_scene.sunlight = sunlightAt(m_is_dark ? NIGHT : DAY);
    m_scene.background.panorama.strips = m_drawing.uploaded.sky;
    Instance floor;
    floor.model = m_floor;
    m_scene.instances.push_back(floor);
    const Vec3d place = precise(standsAt());
    Instance thing;
    thing.model = shown().uploaded;
    thing.position = place;
    thing.has_one_shade = true;
    thing.ignores_light = ignoresLight();
    thing.level = 0;
    m_scene.instances.push_back(thing);
    const float strength = darknessOf(m_scene.sunlight);
    const LitThing lit = {place, {}, shown().model->lowest.z};
    addLights(m_scene.lights, lamps(), lit, strength, false);
    addSignals(m_scene.lights, lamps(), lit, strength, 0xFFFF);  // all at once
    for (const ObjectLight& lamp : lampsAtPointer()) {
        m_scene.lights.push_back(lightOf(lamp, lit, 1, true));  // also by day, or one wouldn't see it
    }
    // From so near there are none in a race. While one chooses their size they are here instead of the glow, which would hide them.
    if (m_button == BUTTON_HALO) {
        for (Light& light : m_scene.lights) {
            light.halo_always = true;
            light.glow = 0;
        }
    }
    const std::size_t others = m_scene.lights.size();
    addBlinkers(m_scene.lights, lamps(), lit, strength);
    for (Light& light : std::span(m_scene.lights).subspan(others)) {
        light.halo_always = true;  // those of the game have no glow, so one wouldn't find them
    }
    m_scene.windows = m_drawing.windows;
    m_scene.window_light = m_marks ? 1 : strength;
    if (const auto marked = windowAtPointer()) {
        const auto& [id, window] = *marked;
        const auto found = m_drawing.assets.windows.find(id);
        TextureWindows windows = found != m_drawing.assets.windows.end() ? found->second : TextureWindows{};
        windows.windows.push_back(window);
        windows.glow = m_glow;
        const Texture& texture = *m_drawing.assets.textures.find(id);
        const Renderer::PictureWindows picture = {m_drawing.uploaded.texture(id), texture.width, texture.height, &windows};
        m_scene.windows = std::make_shared<const WindowTable>(m_drawing.renderer->windowTable({&picture, 1}));
    }
}

std::string ObjectEditor::labelOf(int button) const {
    const auto choice = [](const std::string& text) { return "<  " + text + "  >"; };
    switch (button) {
        case BUTTON_GROUP: return choice(langText(GROUP_KEYS[m_group]));
        case BUTTON_OBJECT: return choice(shown().name);
        case BUTTON_KIND: return choice(langText(KIND_KEYS[static_cast<int>(m_kind)]));
        case BUTTON_PLACE: return langText("editor.place");
        case BUTTON_WINDOW: return langText("editor.window");
        case BUTTON_SIZE: return choice(langText("editor.size", {{"size", std::format("{}", m_glow)}}));
        case BUTTON_HALO: return choice(langText("editor.halo", {{"size", std::format("{}", m_halo)}}));
        case BUTTON_COLOR: {
            const auto* const found = std::ranges::find(COLORS, m_color, &std::pair<const char*, LightColor>::second);
            return choice(langText("editor.color", {{"color", langText(found != std::end(COLORS) ? found->first : "editor.color.own")}}));
        }
        case BUTTON_TURN: return choice(langText("editor.turn", {{"degrees", std::format("{:.0f}", std::remainder(m_turn - front(), 360.0f))}}));
        case BUTTON_PAIRS: return langText(m_in_pairs ? "editor.pairs.on" : "editor.pairs.off");
        case BUTTON_INSIDE: return langText(m_is_inside ? "editor.inside" : "editor.surface");
        case BUTTON_CLEAR: return langText(lamps().empty() && windowCount() == 0 && !isBuilding() ? "editor.own_lights" : "editor.clear");
        case BUTTON_IGNORE: return langText(ignoresLight() ? "editor.ignores_light" : "editor.has_light");
        case BUTTON_DARK: return langText(m_is_dark ? "editor.night" : "editor.day");
        default: return langText("editor.back");
    }
}

void ObjectEditor::drawPanel(OverlayPainter& painter) {
    painter.box({0, 0, PANEL_WIDTH, SCREEN_HEIGHT}, PLATE_DARK);
    painter.text(langText("editor.title"), INSET, 44, TITLE);
    for (int button = 0; button < BUTTON_COUNT; button++) {
        const bool is_used = button == BUTTON_WINDOW ? m_marks : m_placing && button == BUTTON_PLACE;
        painter.choiceButton(labelOf(button), buttonRect(button), is_used ? ButtonLook::CHOSEN : button == m_button ? ButtonLook::POINTED : ButtonLook::PLAIN);
    }
    const float top = buttonRect(BUTTON_COUNT).y + 20;
    const float width = PANEL_WIDTH - 2 * INSET;
    float y = top + painter.lines(langText("editor.count", {{"count", std::to_string(lamps().size())}, {"windows", std::to_string(windowCount())}, {"number", std::to_string(m_object + 1)}, {"all", std::to_string(m_objects[static_cast<std::size_t>(m_group)].size())}}), INSET, top, width, 26, HELP) + 16;
    TextStyle message = HELP;
    message.color = ORANGE;
    y += painter.lines(m_message, INSET, y, width, 26, message) + (m_message.empty() ? 0.0f : 16.0f);
    painter.lines(m_marks ? langText("editor.help.window") : !m_placing ? langText("editor.help") : langText("editor.help.placing", {{"near", padLabel({SDL_GAMEPAD_BUTTON_WEST})}, {"far", padLabel({SDL_GAMEPAD_BUTTON_NORTH})}, {"color", padLabel({SDL_GAMEPAD_BUTTON_RIGHT_STICK})}}), INSET, y, width, 26, HELP);
}

Frame ObjectEditor::frame(int width, int height) {
    OverlayPainter painter = m_window.begin(width, height);
    buildScene();
    drawPanel(painter);
    View view;
    view.scene = &m_scene;
    view.camera = camera();
    view.left = viewLeft();
    Frame frame;
    frame.window = m_window.id();
    frame.overlay = &m_window.overlay();
    frame.views.push_back(view);
    return frame;
}

DrawResult ObjectEditor::draw(Uint64 now_ns) {
    if (m_objects[BIKES].empty()) {
        return DrawResult::NOTHING_TO_SHOW;
    }
    moveOn(m_last_ns != 0 ? std::min(static_cast<float>(now_ns - m_last_ns) / 1e9f, 0.1f) : 0);
    m_last_ns = now_ns;
    m_letters.nextFrame();
    const Frame shown = frame();
    return m_drawing.renderer->draw({&shown, 1});
}

RaceEnd runObjectEditor(Drawing& drawing, const Settings& settings, const std::string& object_folder, SDL_Window* window) {
    ObjectEditor editor(drawing, settings, object_folder, window);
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
