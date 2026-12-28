#include "menu_models.hpp"

#include <algorithm>
#include <cmath>
#include <limits>
#include <numbers>

#include "assets/asset_names.hpp"
#include "game/race/bezier2.hpp"
#include "game/race/police.hpp"
#include "game/race/track_path.hpp"
#include "settings/race_choices.hpp"

namespace {

// The original's view is 240 units high for 40 degrees (RR_viewSetFov). These pictures show so much of its middle.
float halfView(float units) { return std::tan(20.0f * std::numbers::pi_v<float> / 180) * units / 240; }
// RR_trackPreviewDraw's, RR_bikeLineupDraw's and RR_rewardSceneDraw's camera.
constexpr Vec3f ISLAND_EYE = {11, 0, 6};
constexpr Vec3f BIKE_EYE = {5, 0, 0};
constexpr Vec3f TROPHY_EYE = {5, 0, 2};
constexpr float DOT_SPACING = 500;  // metres along the way
constexpr double BIKE_TURN = 0.3;  // radians a second: 0.01 in each of the original's pictures

constexpr float BIKE_HEIGHT = -1;  // with a rider: so far below the picture's middle, as in the original
// How much higher than BikeParams::rider_height the menus' riders are. From RR_bikeLineupDraw.
constexpr float SPORT_RIDER_UP = 0.14f;
constexpr float CRUISER_RIDER_UP = 0.23f;

// Its place in the file doesn't count: the original puts the whole model where it wants it.
Model fromItsMiddle(Model model) {
    Bone& whole = model.levels.front().bones.front();
    whole.position = {};
    whole.rotation = {};
    measureModel(model);
    return model;
}

// A model that wasn't made for the menus begins at its rear wheel.
Model fromHalfItsLength(Model model) {
    model = fromItsMiddle(std::move(model));
    model.levels.front().bones.front().position.x = -(model.lowest.x + model.highest.x) / 2;
    measureModel(model);
    return model;
}

// From RR_instAddMenuRider.
ModelNumber menuRiderModel(const RiderFigure& figure, bool is_cruiser) {
    // s_skin_menu_models: which of the two models for sports bikes. The police have the second one.
    constexpr bool IS_FIRST[] = {true,  false, false, true,  true,  true,  false, false, false, true,
                                 false, true,  true,  false, false, false, false, true,  false, false};
    if (is_cruiser) {
        return figure.is_woman ? MODEL_RIDER_CRUISER_WOMAN_MENU : MODEL_RIDER_CRUISER_MAN_MENU;
    }
    const int number = originalNumber(figure);
    const bool is_first = number >= 0 && number < static_cast<int>(std::size(IS_FIRST)) && IS_FIRST[number];
    if (figure.is_woman) {
        return is_first ? MODEL_RIDER_SPORT_WOMAN_MENU_1 : MODEL_RIDER_SPORT_WOMAN_MENU_2;
    }
    return is_first ? MODEL_RIDER_SPORT_MAN_MENU_1 : MODEL_RIDER_SPORT_MAN_MENU_2;
}

}  // namespace

void MenuModels::take(Assets& assets, const Content& content) {
    *this = {};
    const auto takeTextures = [&](const Model& model) {
        for (const ModelPart& part : model.levels.front().parts) {
            if (const Texture* const texture = assets.textures.find(part.texture)) {
                m_textures.emplace(part.texture, *texture);
            }
        }
    };
    const auto find = [&assets](const std::string& name) -> const Model* {
        const std::optional<TextId> id = TextId::parse(name);
        const Model* const model = id ? assets.models.find(*id) : nullptr;
        return model != nullptr && !model->levels.empty() ? model : nullptr;
    };
    for (const auto& [id, kind] : content.bikes) {
        // "base:bike_rattler_600" is "base:model_bike_rattler_600", with a finer one for the menus.
        std::string name = id.text();
        name.insert(name.find(':') + 1, "model_");
        // One that a mod has put in its place counts more than the original's finer one.
        const Model* const usual = find(name);
        const Model* menu_one = find(name + "_menu");
        const Model* const fine = usual != nullptr && usual->front && menu_one != nullptr && !menu_one->front ? nullptr : menu_one;
        if (const Model* const model = fine != nullptr ? fine : usual) {
            const BikeParams& params = kind.tuning.bike;
            const float up = kind.tuning.is_cruiser ? CRUISER_RIDER_UP : SPORT_RIDER_UP;
            m_bikes.emplace(id, Bike{fine != nullptr ? fromItsMiddle(*model) : fromHalfItsLength(*model), kind.tuning.is_cruiser, isPoliceBike(id), {params.rider_x, 0, params.rider_height + up}});
            takeTextures(*model);
        }
    }
    takeRiders(assets);
    for (const auto& [number, model] : m_riders) {
        takeTextures(model);  // a mod's have pictures of their own
    }
    if (const Model* const island = assets.models.find(baseId(MODEL_TRACK_MAP)); island != nullptr && !island->levels.empty()) {
        m_island = *island;
        takeTextures(*island);
    }
    for (const auto& [number, model] : {std::pair(MODEL_TROPHY, &m_trophy), std::pair(MODEL_MONEY, &m_money)}) {
        if (const Model* const found = assets.models.find(baseId(number)); found != nullptr && !found->levels.empty()) {
            *model = fromItsMiddle(*found);
            takeTextures(*found);
        }
    }
    for (const SpriteNumber sprite : {SPRITE_MAP_DOT, SPRITE_MAP_START, SPRITE_MAP_FINISH}) {
        if (const Texture* const texture = assets.sprites.find(baseId(sprite))) {
            m_signs[sprite] = *texture;
        }
    }
    if (!m_island) {
        return;
    }
    for (const auto& [id, kind] : content.tracks) {
        const TrackPath* const path = kind.path.get();
        if (path == nullptr || path->start != 0) {
            continue;  // the arenas have pictures of their own
        }
        const auto at = [&](float dist) {
            int node = 0;
            float t = 0;
            RR_pathPlaceAt(*path, dist, 0, node, t);
            return onIsland(RR_bezier2Point(path->nodeCurve(node), t));
        };
        Way way;
        for (float dist = DOT_SPACING; dist < path->path_length; dist += DOT_SPACING) {
            if (const std::optional<Vec3f> dot = at(dist)) {
                way.dots.push_back(*dot);
            }
        }
        const std::optional<Vec3f> start = at(0);
        const std::optional<Vec3f> finish = at(path->path_length);
        if (start && finish) {
            way.start = *start;
            way.finish = *finish;
            const Vec3f middle = RR_vec3Add(way.start, way.finish);
            way.goal = -std::atan2(middle.y, middle.x);
            m_ways.emplace(id, std::move(way));
        }
    }
}

void MenuModels::takeRiders(Assets& assets) {
    for (const ModelNumber number : {MODEL_RIDER_SPORT_MAN_MENU_1, MODEL_RIDER_SPORT_MAN_MENU_2, MODEL_RIDER_SPORT_WOMAN_MENU_1,
                                     MODEL_RIDER_SPORT_WOMAN_MENU_2, MODEL_RIDER_CRUISER_MAN_MENU, MODEL_RIDER_CRUISER_WOMAN_MENU}) {
        if (const Model* const model = assets.models.find(baseId(number)); model != nullptr && !model->levels.empty()) {
            m_riders.emplace(number, fromItsMiddle(*model));
        }
    }
    for (int number = 0; number < ORIGINAL_SKIN_COUNT; number++) {
        for (const SkinPicture picture : {SkinPicture::HEAD, SkinPicture::TORSO}) {
            const TextId id = skinTexture(originalFigure(number).skin, picture);
            if (const Texture* const texture = assets.textures.find(id)) {
                m_textures.emplace(id, *texture);
            }
        }
    }
}

const ModelPicture& MenuModels::draw(const TextId& id, int rider, double seconds) {
    if (id != m_shown) {
        m_map_dots = 0;
        m_shown = id;
        m_shown_since = seconds;
    }
    const auto way = m_ways.find(id);
    const bool is_way = way != m_ways.end() && m_island;
    if (is_way) {
        drawWay(way->second, seconds);
    } else {
        m_picture.clear();
        if (const auto bike = m_bikes.find(id); bike != m_bikes.end()) {
            drawBike(bike->second, rider, seconds);
        } else if (id == baseId(MODEL_TROPHY) && m_trophy) {
            drawTrophy(seconds);
        }
    }
    m_seconds = seconds;
    return is_way ? m_map : m_picture;
}

float MenuModels::unitsOf(const TextId& id) const {
    return m_bikes.contains(id) ? UNITS : m_ways.contains(id) && m_island ? ISLAND_UNITS : id == baseId(MODEL_TROPHY) && m_trophy ? TROPHY_UNITS : 0;
}

// Where a place of the world is on the island's ground. Nothing beside it.
std::optional<Vec3f> MenuModels::onIsland(const Vec2f& place) const {
    // The original's (RR_trackMapBuild), but in metres: so many ground units are one of the map's, which is moved by OFFSET.
    constexpr float GROUND_UNITS = 8900;
    constexpr Vec2f OFFSET = {0.2f, -0.3f};
    const float x = place.x * GROUND_UNITS_PER_METRE / GROUND_UNITS + OFFSET.x;
    const float y = place.y * GROUND_UNITS_PER_METRE / GROUND_UNITS + OFFSET.y;
    const DetailLevel& level = m_island->levels.front();
    std::optional<Vec3f> found;
    for (const ModelPart& part : level.parts) {
        for (std::uint32_t i = 0; i + 2 < part.index_count; i += 3) {
            Vec3f corners[3];
            for (std::uint32_t c = 0; c < 3; c++) {
                corners[c] = placeAtRest(level, part.bone, level.vertices[level.indices[part.first_index + i + c]].position);
            }
            const auto side = [&](const Vec3f& a, const Vec3f& b) { return (b.x - a.x) * (y - a.y) - (x - a.x) * (b.y - a.y); };
            const float of_a = side(corners[1], corners[2]);
            const float of_b = side(corners[2], corners[0]);
            const float of_c = side(corners[0], corners[1]);
            const float all = of_a + of_b + of_c;
            if (all <= 0 || of_a < 0 || of_b < 0 || of_c < 0) {
                continue;
            }
            const float z = (of_a * corners[0].z + of_b * corners[1].z + of_c * corners[2].z) / all;
            if (!found || z > found->z) {
                found = {x, y, z};
            }
        }
    }
    return found;
}

// In the clothes that he will wear in the race. Null for nobody.
const Model* MenuModels::riderOn(const Bike& bike, int rider) {
    if (rider < 1 || rider > RIDER_CHOICES) {
        return nullptr;
    }
    RiderFigure figure = originalFigure(rider - 1 + (bike.is_cruiser ? RIDER_CHOICES : 0));
    if (bike.is_police) {
        figure = policeFigure(figure);
    }
    const auto found = m_riders.find(menuRiderModel(figure, bike.is_cruiser));
    if (found == m_riders.end()) {
        return nullptr;
    }
    for (ModelPart& part : found->second.levels.front().parts) {
        part.texture = part.skin == SkinPicture::NONE ? part.texture : skinTexture(figure.skin, part.skin);
    }
    return &found->second;
}

void MenuModels::drawBike(const Bike& bike, int rider, double seconds) {
    const auto findTexture = [this](const TextId& id) { return texture(id); };
    const Quat turn = RR_quatFromAxisAngle({0, 0, 1}, static_cast<float>(std::fmod(seconds * BIKE_TURN, 2 * std::numbers::pi)));
    const Model* const person = riderOn(bike, rider);
    const Vec3f place = {0, 0, person != nullptr ? BIKE_HEIGHT : -(bike.model.lowest.z + bike.model.highest.z) / 2};
    m_picture.look(BIKE_EYE, halfView(UNITS));
    m_picture.draw(bike.model, findTexture, turn, place);
    if (person != nullptr) {
        m_picture.draw(*person, findTexture, turn, RR_vec3Add(place, RR_quatRotate(turn, bike.seat)));
    }
}

void MenuModels::drawWay(const Way& way, double seconds) {
    constexpr double PICTURES = 30;  // of the original, a second
    constexpr float LIFT = 0.05f;    // of the signs
    constexpr float DOT = 0.36f;     // the size of its picture
    constexpr float HIDDEN_BEHIND = 0.4f;  // hills this much nearer don't cover it
    // A twentieth of the way in each of the original's pictures, and one dot more.
    const float left = std::pow(0.95f, static_cast<float>(std::clamp(seconds - m_seconds, 0.0, 1.0) * PICTURES));
    m_turn = way.goal + std::remainder(m_turn - way.goal, 2 * std::numbers::pi_v<float>) * left;
    if (std::abs(m_turn - way.goal) < 0.0005f) {
        m_turn = way.goal;
    }
    const std::size_t dots = std::min(static_cast<std::size_t>(std::max(seconds - m_shown_since, 0.0) * PICTURES) + 1, way.dots.size() + 1);
    if (m_map_turn == m_turn && m_map_dots == dots) {
        return;
    }
    m_map_turn = m_turn;
    m_map_dots = dots;
    const Quat turn = RR_quatFromAxisAngle({0, 0, 1}, m_turn);
    m_map.clear();
    m_map.look(ISLAND_EYE, halfView(ISLAND_UNITS));
    m_map.draw(*m_island, [this](const TextId& id) { return texture(id); }, turn, {});
    const float unit = static_cast<float>(m_map.size()) / ISLAND_UNITS;
    const auto mark = [&](SpriteNumber sign, const Vec3f& place, float lift, float scale) {
        if (m_signs.contains(sign)) {
            m_map.mark(m_signs.at(sign), RR_vec3Add(RR_quatRotate(turn, place), {0, 0, lift}), scale * unit, HIDDEN_BEHIND);
        }
    };
    for (std::size_t i = 0; i + 1 < dots; i++) {
        mark(SPRITE_MAP_DOT, way.dots[i], 0, DOT);
    }
    mark(SPRITE_MAP_START, way.start, LIFT, 1);
    if (dots > way.dots.size()) {
        mark(SPRITE_MAP_FINISH, way.finish, LIFT, 1);
    }
}

// The trophy with three piles of money around it, which turn the other way.
void MenuModels::drawTrophy(double seconds) {
    constexpr double TURN = 0.9;  // radians a second
    constexpr float RADIUS = 0.9f, TROPHY_HEIGHT = -0.7f, MONEY_HEIGHT = -0.8f;
    constexpr float QUARTER = std::numbers::pi_v<float> / 2, THIRD = 2 * std::numbers::pi_v<float> / 3;
    const auto findTexture = [this](const TextId& id) { return texture(id); };
    const auto angle = static_cast<float>(std::fmod((seconds - m_shown_since) * TURN, 2 * std::numbers::pi));
    m_picture.look(TROPHY_EYE, halfView(TROPHY_UNITS));
    m_picture.draw(*m_trophy, findTexture, RR_quatFromAxisAngle({0, 0, 1}, -angle), {0, 0, TROPHY_HEIGHT});
    for (int i = 0; m_money && i < 3; i++) {
        const float own = angle + static_cast<float>(i) * THIRD;
        m_picture.draw(*m_money, findTexture, RR_quatFromAxisAngle({0, 0, 1}, own + QUARTER), {std::cos(own) * RADIUS, std::sin(own) * RADIUS, MONEY_HEIGHT});
    }
}
