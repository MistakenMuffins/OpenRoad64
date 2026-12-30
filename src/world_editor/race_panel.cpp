// The World Editor's window for a race of one's own, at the right side: one clicks points along the roads, and sees at once which way
// the race takes and how long it is. Everything else about it is chosen here too. Its controls are in the one list of controls().
#include <algorithm>
#include <cmath>
#include <format>
#include <utility>

#include "core/lang.hpp"
#include "game/core/angles.hpp"
#include "game/race/police.hpp"
#include "menu/menu_style.hpp"
#include "settings/weather_kinds.hpp"
#include "world_editor.hpp"
#include "worlds/road_ground.hpp"
#include "worlds/road_maker.hpp"

namespace {

constexpr float WIDTH = 440, INSET = 20, INNER = WIDTH - 2 * INSET, GAP = 5, ROW = 38;
constexpr float METRES_PER_MILE = 1609.344f;
constexpr TextStyle TITLE = {30, 5.0f, 0, CREAM};
constexpr TextStyle SMALL = {17, 2.8f, 0, CREAM, false};

// What a row goes through. Without a value it is as the player has chosen it in the menus.
template <typename Value>
using Amounts = std::vector<std::optional<Value>>;
const Amounts<int> BIKE_LEVELS = {std::nullopt, 1, 2, 3, 4, 5};
const Amounts<int> RIDERS = {std::nullopt, 0, 1, 2, 4, 7, 10, 13, 20, 30, 50, 75, 100, 150, 200};
const Amounts<int> POLICE = {std::nullopt, 0, 1, 2, 3, 5, 8, 15, 30};
const Amounts<float> PEOPLE = {std::nullopt, 0.0f, 1.0f, 2.5f, 3.0f, 6.0f, 12.0f, 25.0f};
const Amounts<float> VEHICLES = {std::nullopt, 0.0f, 1.5f, 5.0f, 9.0f, 15.0f, 25.0f};

struct NamedAmount {
    const char* name_key;
    float amount;
};
constexpr NamedAmount SKILLS[] = {{"race.skill.easiest", 0}, {"race.skill.easy", 0.25f}, {"race.skill.average", 0.5f}, {"race.skill.tougher", 0.75f}, {"race.skill.toughest", 1}};

Amounts<float> amountsOf(std::span<const NamedAmount> named) {
    Amounts<float> amounts = {std::nullopt};
    std::ranges::transform(named, std::back_inserter(amounts), &NamedAmount::amount);
    return amounts;
}

Amounts<Weather> weathers() {
    Amounts<Weather> amounts = {std::nullopt};
    std::ranges::transform(weatherKinds(), std::back_inserter(amounts), &WeatherKind::weather);
    return amounts;
}

Amounts<float> times() {
    Amounts<float> amounts = {std::nullopt};
    std::ranges::transform(dayTimes(), std::back_inserter(amounts), &DayTime::sun_height);
    return amounts;
}

// One that isn't in the list, from a file, is left for the first one.
template <typename Value>
std::optional<Value> nextOf(const Amounts<Value>& amounts, const std::optional<Value>& now, int direction) {
    const auto found = std::ranges::find(amounts, now);
    if (found == amounts.end()) {
        return amounts.front();
    }
    const std::size_t place = static_cast<std::size_t>(found - amounts.begin());
    return amounts[(place + (direction < 0 ? amounts.size() - 1 : 1)) % amounts.size()];
}

std::string chosenInMenu() { return langText("world.race.as_chosen"); }

template <typename Value>
std::string numberText(const std::optional<Value>& amount) { return !amount ? chosenInMenu() : *amount == 0 ? langText("race.amount.none") : std::format("{:g}", static_cast<float>(*amount)); }

std::string perKmText(const std::optional<float>& amount) { return amount.value_or(0) == 0 ? numberText(amount) : langText("race.amount.per_km", {{"n", std::format("{:g}", *amount)}}); }

std::string namedText(std::span<const NamedAmount> named, const std::optional<float>& amount) {
    if (!amount) {
        return chosenInMenu();
    }
    const auto found = std::ranges::find(named, *amount, &NamedAmount::amount);
    return found != named.end() ? langText(found->name_key) : std::format("{:.0f} %", *amount * 100);
}

std::string weatherText(const std::optional<Weather>& weather) {
    if (!weather) {
        return chosenInMenu();
    }
    const auto found = std::ranges::find(weatherKinds(), *weather, &WeatherKind::weather);
    return langText(found != weatherKinds().end() ? found->name_key : "race.weather.own");
}

std::string timeText(const std::optional<float>& sun_height) {
    if (!sun_height) {
        return chosenInMenu();
    }
    const auto found = std::ranges::find(dayTimes(), *sun_height, &DayTime::sun_height);
    return found != dayTimes().end() ? langText(found->name_key) : langText("race.time.degrees", {{"n", std::format("{:g}", *sun_height)}});
}

const char* onOff(bool is_on) { return is_on ? "world.on" : "world.off"; }

std::span<const NamedAmount> aggressions() {
    static const std::vector<NamedAmount> named = [] {
        std::vector<NamedAmount> all;
        std::ranges::transform(AGGRESSIONS, std::back_inserter(all), [](const Aggression& entry) { return NamedAmount{entry.name_key, entry.factor}; });
        return all;
    }();
    return named;
}

}  // namespace

float WorldEditor::layoutWidth() const {
    constexpr float LEAST_WORLD = 220;  // between the windows
    return std::max(m_window.width(), WIDTH * (isRaceOpen() ? 2 : 1) + LEAST_WORLD);
}

// --- Its points ---

void WorldEditor::newRace() {
    finish(true);
    stopInHand();
    WorldFile world = m_document.world();
    if (world.races.size() >= WorldFile::MOST_RACES) {
        m_message = langText("world.full");
        return;
    }
    if (isLocked()) {
        return;
    }
    WorldRace race;
    std::size_t number = world.races.size();
    do {
        race.name = langText("world.race_number", {{"number", std::to_string(++number)}});
    } while (std::ranges::find(world.races, race.name, &WorldRace::name) != world.races.end());
    world.races.push_back(race);
    m_selection = {};
    m_original.reset();
    m_race.reset();
    m_selection.race = world.races.size() - 1;
    changeSelected(std::move(world));
    m_draws_race = true;
    m_focus = RACE_ADD_POINTS;
}

void WorldEditor::changeRace(const std::function<void(WorldRace&)>& change) {
    if (!m_selection.race) {
        return;
    }
    finish(true);
    WorldFile world = m_document.world();
    change(world.races[*m_selection.race]);
    changeSelected(std::move(world));
}

void WorldEditor::addRacePoint() {
    constexpr float SAME_PLACE = 1;  // metres
    const std::optional<Vec3f> place = m_has_pointer ? groundUnder(m_pointer) : std::nullopt;
    const std::vector<Vec3f>& points = m_document.world().races[*m_selection.race].points;
    if (!place || points.size() >= WorldRace::MOST_POINTS) {
        m_message = langText(place ? "world.full" : "world.no_ground");
        return;
    }
    if (points.empty() || RR_vec3Distance(points.back(), *place) > SAME_PLACE) {  // else a double click
        changeRace([&](WorldRace& race) { race.points.push_back(*place); });
    }
}

// Half way between the selected point and the next one, for a race that shall take another road there.
void WorldEditor::insertRacePoint() {
    if (m_selection.race_points.size() != 1) {
        m_message = langText("world.choose_point");
        return;
    }
    const std::size_t first = *m_selection.race_points.begin();
    changeRace([&](WorldRace& race) {
        const std::size_t next = first + 1 < race.points.size() ? first + 1 : race.is_circuit ? 0 : first;
        if (next == first || race.points.size() >= WorldRace::MOST_POINTS) {
            return;
        }
        Vec3f middle = RR_vec3Scale(RR_vec3Add(race.points[first], race.points[next]), 0.5f);
        middle.z = groundHeight(middle.x, middle.y, middle.z).value_or(middle.z);
        race.points.insert(race.points.begin() + static_cast<std::ptrdiff_t>(first) + 1, middle);
        m_selection.race_points = {first + 1};
    });
}

void WorldEditor::closeRace() {
    finish(true);
    stopInHand();
    m_selection.race.reset();
    m_selection.race_points.clear();
    m_lines.reset();
    m_message.clear();
    m_focus = NEW_RACE;
}

// Fast enough for every picture while a point is moved.
void WorldEditor::updateRoute() {
    if (!m_joined || m_joined_of != m_roads_number) {
        m_joined = joinRoads(m_drawing.assets.world.roads, m_drawing.worlds.laid);
        m_joined_of = m_roads_number;
        m_lines.reset();
    }
    if (m_lines && m_route_of == m_document.revision() && m_route_race == m_selection.race) {
        return;
    }
    m_route_of = m_document.revision();
    m_route_race = m_selection.race;
    m_route = findRoute(m_drawing.assets.world.roads, *m_joined, m_document.world().races[*m_selection.race]);
    m_lines = m_route.track ? raceLines(m_drawing.assets, *m_route.track) : RaceLines();
}

void WorldEditor::goToStart() {
    constexpr float BEHIND = 60, DOWN = -0.35f;
    const auto look = [&](const TrackPlace& start) { m_camera.lookFrom({start.x, start.y, groundHeight(start.x, start.y, 0).value_or(0)}, BEHIND, start.heading, DOWN); };
    if (m_selection.race) {
        const std::vector<Vec3f>& points = m_document.world().races[*m_selection.race].points;
        if (m_route.track) {
            look(m_route.track->start);
        } else if (!points.empty()) {
            m_camera.lookFrom(points.front(), BEHIND, 0, DOWN);
        }
    } else if (m_race) {
        look(m_drawing.assets.tracks.find(m_races[*m_race].id)->start);
    }
}

// --- Its window ---

void WorldEditor::addRaceControls(std::vector<Control>& to) const {
    using Kind = Control::Kind;
    const WorldRace& race = m_document.world().races[*m_selection.race];
    const float left = layoutWidth() - WIDTH + INSET;
    float y = 66;
    const auto add = [&](int id, const std::string& label, Kind kind) {
        to.push_back({id, {left, y, INNER, ROW}, kind == Kind::CHOICE ? "<  " + label + "  >" : label, kind});
        y += ROW + GAP;
    };
    const auto addTwo = [&](int first, const std::string& label, bool is_on, int second, const std::string& other, bool other_is_on) {
        constexpr float HALF = (INNER - GAP) / 2;
        to.push_back({first, {left, y, HALF, ROW}, label, Kind::BUTTON, is_on});
        to.push_back({second, {left + HALF + GAP, y, HALF, ROW}, other, Kind::BUTTON, other_is_on});
        y += ROW + GAP;
    };
    const auto addChoice = [&](int id, const char* key, const std::string& amount) { add(id, langText(key, {{"amount", amount}}), Kind::CHOICE); };
    const bool is_typing = m_typed_name.has_value();
    to.push_back({RACE_NAME, {left, y, INNER, ROW}, is_typing ? *m_typed_name : race.name, Kind::TEXT, is_typing});
    y += ROW + GAP;
    addTwo(RACE_ADD_POINTS, langText("world.race.points"), m_draws_race, RACE_INSERT, langText("world.race.insert"), false);
    addTwo(RACE_CIRCUIT, langText("world.race.circuit", {{"on", langText(onOff(race.is_circuit))}}), race.is_circuit, RACE_BIG_GAME, langText("world.race.big_game", {{"on", langText(onOff(race.in_big_game))}}),
           race.in_big_game);
    add(RACE_LEVEL, langText("world.race.level", {{"level", race.isCustomLevel() ? langText("world.race.custom") : std::to_string(race.level)}}), Kind::CHOICE);
    add(RACE_BIKE_LEVEL, langText("world.race.bike_level", {{"level", race.bike_level ? langText("world.race.bikes_of_level", {{"level", std::to_string(*race.bike_level)}}) : langText("world.race.bikes_as_level")}}), Kind::CHOICE);
    addChoice(RACE_RIDERS, "world.race.riders", numberText(race.riders));
    addChoice(RACE_SKILL, "world.race.skill", namedText(SKILLS, race.skill));
    addChoice(RACE_AGGRESSION, "world.race.aggression", namedText(aggressions(), race.aggression));
    addChoice(RACE_POLICE, "world.race.police", numberText(race.police));
    addChoice(RACE_PEOPLE, "world.race.people", perKmText(race.people_per_km));
    addChoice(RACE_VEHICLES, "world.race.vehicles", perKmText(race.vehicles_per_km));
    addChoice(RACE_WEATHER, "world.race.weather", weatherText(race.weather));
    addChoice(RACE_TIME, "world.race.time", timeText(race.sun_height));
    addTwo(RACE_UNDO, langText("world.undo"), false, RACE_REDO, langText("world.redo"), false);
    addTwo(RACE_DELETE, langText(m_selection.race_points.empty() ? "world.race.delete" : "world.race.delete_points"), false, RACE_GO_TO_START, langText("world.go_to_start"), false);
    add(RACE_CLOSE, langText("world.race.close"), Kind::BUTTON);
}

void WorldEditor::pressRace(int id, int direction) {
    switch (id) {
        case RACE_NAME: typeName(true); break;
        case RACE_ADD_POINTS:
            finish(true);
            m_draws_race = !m_draws_race && !isLocked();
            break;
        case RACE_INSERT: insertRacePoint(); break;
        case RACE_CIRCUIT: changeRace([](WorldRace& race) { race.is_circuit = !race.is_circuit; }); break;
        case RACE_BIG_GAME: changeRace([](WorldRace& race) { race.in_big_game = !race.in_big_game; }); break;
        case RACE_LEVEL:
            changeRace([&](WorldRace& race) { race.level = (race.level - 1 + (direction < 0 ? WorldRace::CUSTOM_LEVEL - 1 : 1)) % WorldRace::CUSTOM_LEVEL + 1; });
            break;
        case RACE_BIKE_LEVEL: changeRace([&](WorldRace& race) { race.bike_level = nextOf(BIKE_LEVELS, race.bike_level, direction); }); break;
        case RACE_RIDERS: changeRace([&](WorldRace& race) { race.riders = nextOf(RIDERS, race.riders, direction); }); break;
        case RACE_SKILL: changeRace([&](WorldRace& race) { race.skill = nextOf(amountsOf(SKILLS), race.skill, direction); }); break;
        case RACE_AGGRESSION: changeRace([&](WorldRace& race) { race.aggression = nextOf(amountsOf(aggressions()), race.aggression, direction); }); break;
        case RACE_POLICE: changeRace([&](WorldRace& race) { race.police = nextOf(POLICE, race.police, direction); }); break;
        case RACE_PEOPLE: changeRace([&](WorldRace& race) { race.people_per_km = nextOf(PEOPLE, race.people_per_km, direction); }); break;
        case RACE_VEHICLES: changeRace([&](WorldRace& race) { race.vehicles_per_km = nextOf(VEHICLES, race.vehicles_per_km, direction); }); break;
        case RACE_WEATHER: changeRace([&](WorldRace& race) { race.weather = nextOf(weathers(), race.weather, direction); }); break;
        case RACE_TIME: changeRace([&](WorldRace& race) { race.sun_height = nextOf(times(), race.sun_height, direction); }); break;
        case RACE_UNDO: undo(false); break;
        case RACE_REDO: undo(true); break;
        case RACE_DELETE: deleteThem(); break;
        case RACE_CLOSE: closeRace(); break;
        default: break;
    }
}

std::string WorldEditor::routeText() const {
    switch (m_route.problem) {
        case RouteProblem::NONE: {
            const bool is_circuit = m_document.world().races[*m_selection.race].is_circuit;
            return langText(is_circuit ? "world.race.lap" : "world.race.length", {{"km", std::format("{:.2f}", m_route.length / 1000)}, {"miles", std::format("{:.2f}", m_route.length / METRES_PER_MILE)}});
        }
        case RouteProblem::TOO_FEW_POINTS: return langText("world.race.few_points");
        case RouteProblem::NO_WAY: return langText("world.race.no_way", {{"point", std::to_string(m_route.point + 1)}});
        case RouteProblem::TOO_SHORT: return langText("world.race.too_short", {{"metres", std::format("{:g}", SHORTEST_RACE)}});
        case RouteProblem::CROSSES_ITSELF: return langText("world.race.crosses");
    }
    return "";
}

void WorldEditor::drawRaceWindow(OverlayPainter& painter) {
    if (!isRaceOpen()) {
        return;
    }
    const float left = layoutWidth() - WIDTH;
    painter.box({left, 0, WIDTH, SCREEN_HEIGHT}, PLATE_DARK);
    painter.text(langText("world.race.title"), left + INSET, 22, TITLE);
    float bottom = 0;
    for (const Control& control : controls()) {
        if (control.rect.x > left) {
            drawControl(painter, control, control.id == m_focus, langText("world.race.name"));
            bottom = std::max(bottom, control.rect.y + control.rect.h);
        }
    }
    TextStyle style = SMALL;
    style.color = m_route.problem == RouteProblem::NONE ? CREAM : ORANGE;
    float y = bottom + 16;
    y += painter.lines(routeText(), left + INSET, y, INNER, 22, style) + 10;
    if (m_route.track && !m_document.isSaved()) {
        painter.lines(langText("world.race.saved"), left + INSET, y, INNER, 22, SMALL);
    }
}

// --- In the world ---

// The way so far, if it isn't a race yet, and the numbered points.
void WorldEditor::addRacePoints(OverlayPainter& painter) const {
    if (!isRaceOpen()) {
        return;
    }
    constexpr TextStyle NUMBER = {24, 4.0f, 0, CREAM, true};
    constexpr DrawColor DARK = {0.05f, 0.03f, 0.02f, 0.8f}, WHITE = {1, 1, 1, 1}, SELECTED = {1, 0.62f, 0.1f, 1}, POINTED = {1, 0.95f, 0.75f, 1}, UNFINISHED = {1, 0.45f, 0.3f, 0.9f}, WRONG = {1, 0.25f, 0.2f, 1};
    const WorldRace& race = m_document.world().races[*m_selection.race];
    LineDrawer lines;
    if (!m_route.track && !race.points.empty()) {
        drawCurves(lines, m_route.way, race.points.front().z, 4.5f, UNFINISHED);
    }
    for (std::size_t i = 0; i < race.points.size(); i++) {
        if (const std::optional<SDL_FPoint> now = m_camera.onScreen(race.points[i])) {
            const bool is_pointed = m_pointed.race_point == i && !isBusy(), is_wrong = m_route.problem == RouteProblem::NO_WAY && m_route.point == i;
            lines.diamond(*now, is_pointed ? 15.0f : 13.0f, DARK);
            lines.diamond(*now, is_pointed ? 12.0f : 10.0f, m_selection.race_points.contains(i) ? SELECTED : is_pointed ? POINTED : is_wrong ? WRONG : WHITE);
        }
    }
    if (m_draws_race && m_has_pointer && !race.points.empty()) {
        if (const std::optional<SDL_FPoint> last = m_camera.onScreen(race.points.back())) {
            lines.line(*last, m_pointer, 2, {1, 1, 1, 0.8f});
        }
    }
    lines.paint(painter);
    for (std::size_t i = 0; i < race.points.size(); i++) {
        if (const std::optional<SDL_FPoint> now = m_camera.onScreen(race.points[i])) {
            const bool is_last = i + 1 == race.points.size() && i > 0 && !race.is_circuit;
            const std::string name = i == 0 ? langText("world.start") : is_last ? langText("world.finish") : std::to_string(i + 1);
            painter.text(name, now->x - textWidth(name, NUMBER) / 2, now->y - 44, NUMBER);
        }
    }
}
