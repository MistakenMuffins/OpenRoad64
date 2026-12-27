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

// The original's view is 240 units high for 40 degrees (RR_viewSetFov). These pictures show its middle.
const float HALF_VIEW = std::tan(20.0f * std::numbers::pi_v<float> / 180) * MenuModels::UNITS / 240;
// RR_trackPreviewDraw's and RR_bikeLineupDraw's camera.
constexpr Vec3f ISLAND_EYE = {11, 0, 6};
constexpr float ISLAND_HALF_VIEW = 0.43f;  // from farther away than the original's, which cuts off its edges
constexpr Vec3f BIKE_EYE = {5, 0, 0};
constexpr double BIKE_TURN = 0.3;  // radians a second: 0.01 in each of the original's pictures

constexpr float BIKE_HEIGHT = -1;  // with a rider: so far below the picture's middle, as in the original
// How much higher than BikeParams::rider_height the menus' riders are. From RR_bikeLineupDraw.
constexpr float SPORT_RIDER_UP = 0.14f;
constexpr float CRUISER_RIDER_UP = 0.23f;

constexpr ModelPicture::Color YELLOW = {255, 225, 26};
constexpr ModelPicture::Color EDGE = {40, 30, 0};

// Its place in the file doesn't count: the original puts the whole model where it wants it.
Model fromItsMiddle(Model model) {
    Bone& whole = model.levels.front().bones.front();
    whole.position = {};
    whole.rotation = {};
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
        const Model* const fine = find(name + "_menu");
        if (const Model* const model = fine != nullptr ? fine : find(name)) {
            const BikeParams& params = kind.tuning.bike;
            const float up = kind.tuning.is_cruiser ? CRUISER_RIDER_UP : SPORT_RIDER_UP;
            m_bikes.emplace(id, Bike{fromItsMiddle(*model), kind.tuning.is_cruiser, isPoliceBike(id), {params.rider_x, 0, params.rider_height + up}});
            takeTextures(*model);
        }
    }
    takeRiders(assets);
    if (const Model* const island = assets.models.find(baseId(MODEL_TRACK_MAP)); island != nullptr && !island->levels.empty()) {
        m_island = *island;
        takeTextures(*island);
    }
    for (const SpriteNumber sprite : {SPRITE_MAP_START, SPRITE_MAP_FINISH}) {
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
        constexpr int PIECES = 4;  // for each curve
        Way way;
        for (int node = 0; node <= path->lastCurve(); node += 2) {
            const Bezier2 curve = path->nodeCurve(node);
            for (int i = 0; i < PIECES; i++) {
                if (const std::optional<Vec3f> point = onIsland(RR_bezier2Point(curve, static_cast<float>(i) / PIECES))) {
                    way.points.push_back(*point);
                }
            }
        }
        if (way.points.size() > 1) {
            const Vec3f middle = RR_vec3Add(way.points.front(), way.points.back());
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
        m_shown = id;
        m_shown_since = seconds;
    }
    m_picture.clear();
    if (const auto bike = m_bikes.find(id); bike != m_bikes.end()) {
        drawBike(bike->second, rider, seconds);
    } else if (const auto way = m_ways.find(id); way != m_ways.end() && m_island) {
        drawWay(way->second, seconds);
    }
    m_seconds = seconds;
    return m_picture;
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
        part.texture = skinTexture(figure.skin, part.skin);
    }
    return &found->second;
}

void MenuModels::drawBike(const Bike& bike, int rider, double seconds) {
    const auto texture = [this](const TextId& id) { return m_textures.contains(id) ? &m_textures.at(id) : nullptr; };
    const Quat turn = RR_quatFromAxisAngle({0, 0, 1}, static_cast<float>(std::fmod(seconds * BIKE_TURN, 2 * std::numbers::pi)));
    const Model* const person = riderOn(bike, rider);
    const Vec3f place = {0, 0, person != nullptr ? BIKE_HEIGHT : -(bike.model.lowest.z + bike.model.highest.z) / 2};
    m_picture.look(BIKE_EYE, HALF_VIEW);
    m_picture.draw(bike.model, texture, turn, place);
    if (person != nullptr) {
        m_picture.draw(*person, texture, turn, RR_vec3Add(place, RR_quatRotate(turn, bike.seat)));
    }
}

void MenuModels::drawWay(const Way& way, double seconds) {
    constexpr double GROWS = 1.5;  // seconds until the whole way is there
    constexpr float LIFT = 0.04f;
    // A twentieth of the way in each of the original's pictures.
    const float left = std::pow(0.95f, static_cast<float>(std::clamp(seconds - m_seconds, 0.0, 1.0) * 30));
    m_turn = way.goal + std::remainder(m_turn - way.goal, 2 * std::numbers::pi_v<float>) * left;
    const Quat turn = RR_quatFromAxisAngle({0, 0, 1}, m_turn);
    m_picture.look(ISLAND_EYE, ISLAND_HALF_VIEW);
    m_picture.draw(*m_island, [this](const TextId& id) { return m_textures.contains(id) ? &m_textures.at(id) : nullptr; }, turn, {});
    const double part = std::clamp((seconds - m_shown_since) / GROWS, 0.0, 1.0);
    const auto count = std::max(static_cast<std::size_t>(part * static_cast<double>(way.points.size())), std::size_t(1));
    const auto at = [&](std::size_t i) { return RR_vec3Add(RR_quatRotate(turn, way.points[i]), {0, 0, LIFT}); };
    constexpr float HIDDEN_BEHIND = 0.4f;  // hills this much nearer don't cover it
    const float width = static_cast<float>(m_picture.size()) / UNITS * 2;
    for (const auto& [color, extra] : {std::pair(EDGE, 1.0f), std::pair(YELLOW, 0.0f)}) {
        for (std::size_t i = 1; i < count; i++) {
            m_picture.line(at(i - 1), at(i), width * (1 + extra / 2), color, HIDDEN_BEHIND);
        }
    }
    constexpr float SIGN = 10;  // units
    const float sign_size = static_cast<float>(m_picture.size()) * SIGN / UNITS;
    if (count == way.points.size() && m_signs.contains(SPRITE_MAP_FINISH)) {
        m_picture.stand(m_signs.at(SPRITE_MAP_FINISH), at(count - 1), sign_size);
    }
    if (m_signs.contains(SPRITE_MAP_START)) {
        m_picture.stand(m_signs.at(SPRITE_MAP_START), at(0), sign_size);
    }
}
