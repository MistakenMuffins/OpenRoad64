// The World Editor's panel at the left, and the keys that are shown over the world. controls() is the one list of what there
// is: it is drawn, clicked, and gone through with the arrows or a gamepad.
#include <algorithm>
#include <array>
#include <cmath>
#include <format>
#include <numeric>
#include <span>

#include "core/lang.hpp"
#include "menu/menu_style.hpp"
#include "world_editor.hpp"

namespace {

constexpr float WIDTH = 440, INSET = 20, INNER = WIDTH - 2 * INSET, GAP = 5;
constexpr float ROW = 26, EDIT_TOP = 770, EDIT_HEIGHT = 32;
constexpr SDL_FRect PREVIEW = {INSET, 604, INNER, 156};
constexpr TextStyle TITLE = {30, 5.0f, 0, CREAM};
constexpr TextStyle SMALL = {17, 2.8f, 0, CREAM, false};

// Of the props that are listed. In the order of ObjectGroup, and then those of mods.
constexpr const char* GROUP_KEYS[] = {"world.group.animals", "world.group.trees", "world.group.signs", "world.group.roadside", "world.group.large", "world.group.vehicles", "world.group.mods"};
constexpr int GROUP_COUNT = static_cast<int>(std::size(GROUP_KEYS));

constexpr std::pair<const char*, LightColor> ROAD_COLORS[] = {{"world.color.asphalt", {74, 74, 80}}, {"world.color.dark", {44, 44, 50}}, {"world.color.concrete", {150, 148, 140}},
                                                              {"world.color.dirt", {122, 92, 62}},   {"world.color.sand", {196, 172, 122}}, {"world.color.red", {140, 58, 48}},
                                                              {"world.color.blue", {58, 84, 140}},   {"world.color.green", {62, 104, 62}}};
constexpr std::pair<const char*, LightColor> LINE_COLORS[] = {{"world.color.yellow", {230, 200, 70}}, {"world.color.white", {225, 225, 220}}, {"world.color.orange", {240, 130, 40}}};
constexpr const char* MIDDLE_KEYS[] = {"world.middle.none", "world.middle.dashed", "world.middle.solid", "world.middle.double"};
static_assert(std::size(MIDDLE_KEYS) == MIDDLE_LINE_COUNT);

bool isSame(const LightColor& a, const LightColor& b) { return a.red == b.red && a.green == b.green && a.blue == b.blue; }

// A color from a file that isn't in the list is left for the first one.
template <std::size_t COUNT>
LightColor nextColor(const std::pair<const char*, LightColor> (&colors)[COUNT], const LightColor& now, int direction) {
    for (std::size_t i = 0; i < COUNT; i++) {
        if (isSame(colors[i].second, now)) {
            return colors[(i + (direction < 0 ? COUNT - 1 : 1)) % COUNT].second;
        }
    }
    return colors[0].second;
}
template <std::size_t COUNT>
std::string colorName(const std::pair<const char*, LightColor> (&colors)[COUNT], const LightColor& now) {
    const auto* const found = std::ranges::find_if(colors, [&](const auto& color) { return isSame(color.second, now); });
    return langText(found != std::end(colors) ? found->first : "world.color.own");
}

std::string lower(std::string text) {
    std::ranges::transform(text, text.begin(), [](unsigned char c) { return static_cast<char>(c < 0x80 ? std::tolower(c) : c); });
    return text;
}

SDL_FRect part(float y, float height, int number, int count) {
    const float width = (INNER - GAP * static_cast<float>(count - 1)) / static_cast<float>(count);
    return {INSET + static_cast<float>(number) * (width + GAP), y, width, height};
}

// All but the automatic one, which is shown as the kind that it chooses.
RoadLook nextLook(RoadLook now, int direction) {
    constexpr int FIRST = static_cast<int>(RoadLook::PAINTED), COUNT = ROAD_LOOK_COUNT - FIRST;
    return static_cast<RoadLook>((static_cast<int>(now) - FIRST + (direction < 0 ? COUNT - 1 : 1)) % COUNT + FIRST);
}
void useLook(WorldRoad& road, RoadLook look) {
    road.look = look;
    road.width = look != RoadLook::PAINTED ? infoOf(look).width : road.width;
}

// So many metres from one lamp to the next; 0: there are none. The last ones are a tenth, a quarter, a half and a whole mile.
constexpr float METRES_PER_MILE = 1609.344f;
constexpr float LAMP_STEPS[] = {0, 15, 20, 25, 30, 40, 50, 75, 100, METRES_PER_MILE / 10, 250, METRES_PER_MILE / 4, METRES_PER_MILE / 2, METRES_PER_MILE};
constexpr const char* LAMP_SIDES_KEYS[] = {"world.lamps.both", "world.lamps.in_turns", "world.lamps.left", "world.lamps.right"};
static_assert(std::size(LAMP_SIDES_KEYS) == LAMP_SIDES_COUNT);

void changeLamps(WorldRoad& road, int direction) {
    constexpr float SAME = 0.01f;
    const float now = road.lamps ? road.lamps->every : 0;
    const float* next = nullptr;
    if (direction > 0) {
        next = std::ranges::find_if(LAMP_STEPS, [&](float step) { return step > now + SAME; });
        next = next != std::end(LAMP_STEPS) ? next : std::begin(LAMP_STEPS);
    } else {
        next = std::end(LAMP_STEPS) - 1;
        while (next > std::begin(LAMP_STEPS) && *next > now - SAME) {
            next--;
        }
        next = now == 0 ? std::end(LAMP_STEPS) - 1 : next;
    }
    if (*next == 0) {
        road.lamps.reset();
        return;
    }
    road.lamps = road.lamps.value_or(RoadLamps());
    road.lamps->every = *next;
}

const char* onOff(bool is_on) { return is_on ? "world.on" : "world.off"; }

}  // namespace

// --- The list ---

std::vector<std::size_t> WorldEditor::kindsOn(Tab tab) const {
    std::vector<std::size_t> shown;
    const std::string wanted = lower(m_search);
    for (std::size_t i = 0; i < m_kinds.size(); i++) {
        const bool is_of_page = tab == Tab::LIGHTS ? m_kinds[i].is_lamp : !m_kinds[i].is_lamp && (m_group < 0 || m_kinds[i].group == m_group);
        if (is_of_page && m_kinds[i].name.find(wanted) != std::string::npos) {
            shown.push_back(i);
        }
    }
    return shown;
}

std::vector<std::string> WorldEditor::listNames() const {
    std::vector<std::string> names;
    if (listsProps()) {
        for (const std::size_t number : shownKinds()) {
            names.push_back(m_kinds[number].name);
        }
    } else if (m_tab == Tab::ZONES) {
        std::ranges::transform(m_document.world().zones, std::back_inserter(names), [](const WorldZone& zone) { return zone.id.text(); });
    } else if (m_tab == Tab::ROADS) {
        std::ranges::transform(m_document.world().roads, std::back_inserter(names), &WorldRoad::name);
    } else {  // one's own first
        std::ranges::transform(m_document.world().races, std::back_inserter(names), &WorldRace::name);
        std::ranges::transform(m_races, std::back_inserter(names), &RaceEntry::name);
    }
    return names;
}

std::optional<std::size_t> WorldEditor::listChoice() const {
    if (m_tab == Tab::ROADS) {
        return m_selection.road;
    }
    if (m_tab == Tab::RACES) {
        return m_selection.race ? m_selection.race : m_race ? std::optional(m_document.world().races.size() + *m_race) : std::nullopt;
    }
    if (m_tab == Tab::ZONES) {
        return m_selection.zones.size() == 1 ? std::optional(*m_selection.zones.begin()) : std::nullopt;
    }
    const std::vector<std::size_t> shown = shownKinds();
    const auto found = m_kind ? std::ranges::find(shown, *m_kind) : shown.end();
    return found != shown.end() ? std::optional(static_cast<std::size_t>(found - shown.begin())) : std::nullopt;
}

float WorldEditor::listTop() const { return m_tab == Tab::PROPS ? 250.0f : 212.0f; }
std::size_t WorldEditor::rowsShown() const { return m_tab == Tab::PROPS ? 13 : m_tab == Tab::LIGHTS ? 14 : m_tab == Tab::ROADS ? 6 : m_tab == Tab::ZONES ? 14 : 20; }

void WorldEditor::scroll(int rows) {
    const std::size_t count = listNames().size(), shown = rowsShown();
    const auto last = static_cast<int>(count > shown ? count - shown : 0);
    m_scroll = static_cast<std::size_t>(std::clamp(static_cast<int>(m_scroll) + rows, 0, last));
}

void WorldEditor::pressRow(std::size_t number) {
    if (listsProps()) {
        const std::vector<std::size_t> shown = shownKinds();
        if (number < shown.size()) {
            m_kind = shown[number];
            takeProp(m_kinds[*m_kind].model);
        }
    } else if (m_tab == Tab::ROADS) {
        finish(true);
        stopInHand();
        if (number < m_document.world().roads.size()) {
            m_selection = {};
            m_original.reset();
            m_selection.road = number;
        }
    } else if (m_tab == Tab::ZONES) {
        finish(true);
        stopInHand();
        if (number < m_document.world().zones.size()) {
            m_selection = {};
            m_original.reset();
            m_selection.zones.insert(number);
        }
    } else {
        finish(true);
        stopInHand();
        const std::size_t own = m_document.world().races.size();
        m_selection = {};
        m_original.reset();
        m_lines.reset();
        m_race.reset();
        if (number < own) {
            m_selection.race = number;
            updateLines();
        } else if (number - own < m_races.size()) {
            m_race = number - own;
        }
        press(GO_TO_START, 1);
    }
}

// --- All controls ---

void WorldEditor::addEditButtons(std::vector<Control>& to) const {
    constexpr const char* AXES[] = {"world.axis.free", "world.axis.x", "world.axis.y", "world.axis.z"};
    const Axis axis = m_operation ? m_operation->axis : m_axis;
    const auto add = [&](int id, int number, std::string label, bool is_on = false, Control::Kind kind = Control::Kind::BUTTON) {
        to.push_back({id, part(EDIT_TOP + static_cast<float>(number / 4) * (EDIT_HEIGHT + GAP), EDIT_HEIGHT, number % 4, 4), std::move(label), kind, is_on});
    };
    const auto uses = [this](Tool tool) { return m_operation && m_operation->tool == tool; };
    add(MOVE, 0, langText("world.move"), uses(Tool::MOVE));
    add(TURN, 1, langText("world.turn"), uses(Tool::TURN));
    add(SCALE, 2, langText("world.scale"), uses(Tool::SCALE));
    add(AXIS, 3, langText(AXES[static_cast<int>(axis)]), axis != Axis::FREE);
    add(COPY, 4, langText("world.copy"));
    add(DELETE_IT, 5, langText("world.delete"));
    add(UNDO, 6, langText("world.undo"));
    add(REDO, 7, langText("world.redo"));
    add(FRAME, 8, langText("world.frame"));
    add(ALL, 9, langText("world.all"));
    add(NONE, 10, langText("world.none"));
}

std::vector<WorldEditor::Control> WorldEditor::controls() const {
    using Kind = Control::Kind;
    std::vector<Control> all;
    const auto choice = [](const std::string& text) { return "<  " + text + "  >"; };
    constexpr std::pair<ControlId, const char*> TABS[] = {{TAB_PROPS, "world.props"}, {TAB_LIGHTS, "world.lights"}, {TAB_ROADS, "world.roads"}, {TAB_ZONES, "world.zones"}, {TAB_RACES, "world.races"}};
    static_assert(std::size(TABS) == TAB_COUNT);
    // Each as wide as its name needs, so that all are readable.
    constexpr float TABS_ROOM = INNER - GAP * (TAB_COUNT - 1), AROUND_NAME = 10;
    std::array<float, TAB_COUNT> widths;
    std::ranges::transform(TABS, widths.begin(), [](const auto& tab) { return textWidth(langText(tab.second), SMALL) + AROUND_NAME; });
    const float scale = TABS_ROOM / std::accumulate(widths.begin(), widths.end(), 0.0f);
    float left = INSET;
    for (int i = 0; i < TAB_COUNT; i++) {
        const float width = widths[static_cast<std::size_t>(i)] * scale;
        all.push_back({TABS[i].first, {left, 66, width, 36}, langText(TABS[i].second), Kind::BUTTON, static_cast<int>(m_tab) == i});
        left += width + GAP;
    }
    const int minutes = static_cast<int>(std::lround(m_hour * 60)) % (24 * 60);
    all.push_back({TIME, {INSET, 112, INNER, 44}, langText("world.time", {{"time", std::format("{}:{:02}", minutes / 60, minutes % 60)}}), Kind::SLIDER, false, m_hour / 24});

    if (listsProps()) {
        all.push_back({SEARCH, {INSET, 166, INNER, 36}, m_search, Kind::TEXT, m_is_searching});
        if (m_tab == Tab::PROPS) {
            all.push_back({GROUP, {INSET, 208, INNER, 36}, choice(langText(m_group < 0 ? "world.group.all" : GROUP_KEYS[m_group])), Kind::CHOICE});
        }
    } else if (m_tab == Tab::ROADS) {
        all.push_back({NEW_ROAD, part(166, 38, 0, 2), langText("world.new_road")});
        all.push_back({ADD_POINTS, part(166, 38, 1, 2), langText("world.add_points"), Kind::BUTTON, m_draws_road});
    } else if (m_tab == Tab::ZONES) {
        all.push_back({NEW_ZONE, {INSET, 166, INNER, 38}, langText("world.new_zone"), Kind::BUTTON, m_new_zone.has_value()});
    } else {
        all.push_back({NEW_RACE, {INSET, 166, INNER, 38}, langText("world.new_race")});
    }
    const std::vector<std::string> names = listNames();
    if (listsProps() && names.empty()) {
        const bool is_props = m_tab == Tab::PROPS;
        if (const std::size_t count = kindsOn(is_props ? Tab::LIGHTS : Tab::PROPS).size(); count > 0 && !m_search.empty()) {
            all.push_back({OTHER_PAGE, {INSET, listTop(), INNER, 36}, langText(is_props ? "world.found_lamps" : "world.found_props", {{"count", std::to_string(count)}})});
        }
    }
    const std::optional<std::size_t> chosen = listChoice();
    for (std::size_t i = m_scroll; i < std::min(names.size(), m_scroll + rowsShown()); i++) {
        all.push_back({LIST_ROW + static_cast<int>(i), {INSET, listTop() + static_cast<float>(i - m_scroll) * ROW, INNER - 10, ROW}, names[i], Kind::ROW, chosen == i});
    }
    if (m_tab == Tab::ROADS && m_selection.road) {
        const WorldRoad& road = m_document.world().roads[*m_selection.road];
        constexpr float TOP = 378;
        const std::size_t first_control = all.size();
        float y = TOP;
        const auto add = [&](int id, const std::string& label, Kind kind, bool is_on = false) {
            all.push_back({id, {INSET, y, INNER, 38}, kind == Kind::CHOICE ? choice(label) : label, kind, is_on});
            y += 38 + GAP;
        };
        add(ROAD_WIDTH, langText("world.width", {{"metres", std::format("{:g}", road.width)}}), Kind::CHOICE);
        const auto addTwo = [&](int first, const std::string& label, bool is_on, int second, const std::string& other, bool other_is_on) {
            all.push_back({first, part(y, 38, 0, 2), label, Kind::BUTTON, is_on});
            all.push_back({second, part(y, 38, 1, 2), other, Kind::BUTTON, other_is_on});
            y += 38 + GAP;
        };
        const bool is_painted = lookOf(road) == RoadLook::PAINTED;
        add(ROAD_LOOK, langText("world.look", {{"kind", langText(infoOf(lookOf(road)).name_key)}}), Kind::CHOICE);
        if (is_painted) {
            add(ROAD_COLOR, langText("world.color", {{"color", colorName(ROAD_COLORS, road.color)}}), Kind::CHOICE);
            add(ROAD_MIDDLE, langText("world.middle", {{"kind", langText(MIDDLE_KEYS[static_cast<int>(road.middle)])}}), Kind::CHOICE);
            add(ROAD_LINE_COLOR, langText("world.line_color", {{"color", colorName(LINE_COLORS, road.line_color)}}), Kind::CHOICE);
            addTwo(ROAD_EDGES, langText("world.edge_lines", {{"on", langText(onOff(road.has_edge_lines))}}), road.has_edge_lines, INSERT_POINT, langText("world.insert_point"), false);
        } else {
            add(INSERT_POINT, langText("world.insert_point"), Kind::BUTTON);
        }
        const std::string every = !road.lamps ? langText("world.lamps.none") : langText("world.lamps.every", {{"metres", std::format("{:.0f}", road.lamps->every)}, {"miles", std::format("{:.2f}", road.lamps->every / METRES_PER_MILE)}});
        add(ROAD_LAMPS, langText("world.lamps", {{"every", every}}), Kind::CHOICE);
        if (road.lamps) {
            all.push_back({LAMP_SIDES, part(y, 38, 0, 2), choice(langText(LAMP_SIDES_KEYS[static_cast<int>(road.lamps->sides)])), Kind::CHOICE});
            const auto kind = std::ranges::find(m_kinds, road.lamps->model, &PropKind::model);
            all.push_back({LAMP_MODEL, part(y, 38, 1, 2), choice(kind != m_kinds.end() ? kind->name : road.lamps->model.text()), Kind::CHOICE});
            y += 38 + GAP;
        }
        const bool is_hooked = road.start_hook || road.end_hook;
        if (is_hooked) {
            add(ROAD_STRAIGHT, langText("world.straight", {{"metres", std::format("{:g}", (road.start_hook ? road.start_hook : road.end_hook)->straight)}}), Kind::CHOICE);
        }
        addTwo(HOOK_ENDS, langText(is_hooked ? "world.free_ends" : "world.hook_ends"), is_hooked, SNAP, langText("world.snap", {{"on", langText(onOff(m_snaps))}}), m_snaps);
        addTwo(ROAD_RACE, langText("world.race", {{"on", langText(onOff(road.is_race))}}), road.is_race, ROAD_LOOP, langText("world.loop", {{"on", langText(onOff(road.is_loop))}}), road.is_loop);
        // With all of them there is only room if they are a little lower.
        if (const float scale = (EDIT_TOP - TOP) / (y - TOP); scale < 1) {
            for (Control& control : std::span(all).subspan(first_control)) {
                control.rect.y = TOP + (control.rect.y - TOP) * scale;
                control.rect.h = (control.rect.h + GAP) * scale - GAP;
            }
        }
    } else if (m_tab == Tab::ZONES && m_selection.zones.size() == 1) {
        const WorldZone& zone = m_document.world().zones[*m_selection.zones.begin()];
        const auto row = [](int number) { return SDL_FRect{INSET, 596 + static_cast<float>(number) * (38 + GAP), INNER, 38}; };
        const std::string name = m_typed_name ? std::string(zone.id.mod()) + ":" + *m_typed_name : zone.id.text();
        all.push_back({ZONE_NAME, row(0), name, Kind::TEXT, m_typed_name.has_value()});
        all.push_back({ZONE_RADIUS, row(1), choice(langText("world.radius", {{"metres", std::format("{:.1f}", zone.radius)}})), Kind::CHOICE});
        all.push_back({ZONE_HEIGHT, row(2), choice(langText("world.height", {{"metres", std::format("{:.1f}", zone.height)}})), Kind::CHOICE});
    } else if (m_tab == Tab::RACES) {
        const auto add = [&](int id, int number, const char* key, bool is_on) { all.push_back({id, part(760 + static_cast<float>(number / 2) * 43, 38, number % 2, 2), langText(key), Kind::BUTTON, is_on}); };
        add(SHOW_TRAFFIC, 0, "world.traffic", m_shows_traffic);
        add(SHOW_PEOPLE, 1, "world.people", m_shows_people);
        add(SHOW_POLICE, 2, "world.police", m_shows_police);
        add(SHOW_PICKUPS, 3, "world.pickups", m_shows_pickups);
        all.push_back({GO_TO_START, {INSET, 846, INNER, 38}, langText("world.go_to_start")});
    }
    if (m_tab != Tab::RACES) {
        addEditButtons(all);
    }
    if (isRaceOpen()) {
        addRaceControls(all);
    }
    all.push_back({WORLD, {INSET, 984, INNER, 36}, choice(langText("world.mod", {{"mod", m_document.mod()}})), Kind::CHOICE});
    all.push_back({SAVE, part(1026, 40, 0, 2), langText(m_document.isSaved() ? "world.save" : "world.save_changes")});
    all.push_back({BACK, part(1026, 40, 1, 2), langText("world.back")});
    return all;
}

// --- Using them ---

void WorldEditor::search(bool on) {
    if (on == m_is_searching) {
        return;
    }
    if (on) {
        m_tab = listsProps() ? m_tab : Tab::PROPS;
        m_focus = SEARCH;
        SDL_StartTextInput(m_window.window());
    } else {
        SDL_StopTextInput(m_window.window());
    }
    m_is_searching = on;
}

void WorldEditor::slide(int id, float value) {
    if (id == TIME) {
        constexpr float STEPS = 24 * 12;  // five minutes
        m_hour = std::round(std::clamp(value, 0.0f, 1.0f) * STEPS) / STEPS * 24;
    }
}

void WorldEditor::press(int id, int direction) {
    typeName(false);
    if (id >= LIST_ROW) {
        pressRow(static_cast<std::size_t>(id - LIST_ROW));
        return;
    }
    const auto open = [this](Tab tab) {
        finish(true);
        stopInHand();
        if (m_tab != tab) {
            m_search.clear();
            m_kind.reset();
        }
        if (tab != Tab::RACES) {
            m_selection.race.reset();
            m_selection.race_points.clear();
        }
        m_tab = tab;
        m_scroll = 0;
    };
    switch (id) {
        case TAB_PROPS: open(Tab::PROPS); break;
        case TAB_LIGHTS: open(Tab::LIGHTS); break;
        case TAB_ROADS: open(Tab::ROADS); break;
        case TAB_ZONES: open(Tab::ZONES); break;
        case TAB_RACES: open(Tab::RACES); break;
        case SEARCH: search(true); break;
        case OTHER_PAGE:
            m_tab = m_tab == Tab::PROPS ? Tab::LIGHTS : Tab::PROPS;
            m_scroll = 0;
            break;
        case GROUP:
            m_group = (m_group + 1 + (direction < 0 ? GROUP_COUNT : 1)) % (GROUP_COUNT + 1) - 1;
            m_scroll = 0;
            break;
        case NEW_ROAD: newRoad(); break;
        case ADD_POINTS:
            finish(true);
            if (!m_selection.road) {
                m_message = langText("world.choose_road");
            } else {
                m_draws_road = !m_draws_road;
            }
            break;
        case ROAD_WIDTH: changeRoad([&](WorldRoad& road) { road.width = std::clamp(road.width + static_cast<float>(direction), WorldRoad::NARROWEST, WorldRoad::WIDEST); }); break;
        case ROAD_LOOK: changeRoad([&](WorldRoad& road) { useLook(road, nextLook(lookOf(road), direction)); }); break;
        case ROAD_STRAIGHT:
            changeRoad([&](WorldRoad& road) {
                constexpr float STEP = 5;
                const float straight = std::clamp((road.start_hook ? road.start_hook : road.end_hook).value_or(RoadHook()).straight + static_cast<float>(direction) * STEP, RoadHook::SHORTEST, RoadHook::LONGEST);
                for (std::optional<RoadHook>* const hook : {&road.start_hook, &road.end_hook}) {
                    if (*hook) {
                        (*hook)->straight = straight;
                    }
                }
            });
            break;
        case HOOK_ENDS: hookEnds(); break;
        case SNAP: m_snaps = !m_snaps; break;
        case ROAD_LAMPS: changeRoad([&](WorldRoad& road) { changeLamps(road, direction); }); break;
        case LAMP_SIDES:
            changeRoad([&](WorldRoad& road) {
                if (road.lamps) {
                    road.lamps->sides = static_cast<LampSides>((static_cast<int>(road.lamps->sides) + (direction < 0 ? LAMP_SIDES_COUNT - 1 : 1)) % LAMP_SIDES_COUNT);
                }
            });
            break;
        case LAMP_MODEL:
            changeRoad([&](WorldRoad& road) {
                std::vector<TextId> models;
                for (const PropKind& kind : m_kinds) {
                    if (kind.is_lamp) {
                        models.push_back(kind.model);
                    }
                }
                if (road.lamps && !models.empty()) {
                    const auto now = static_cast<std::size_t>(std::ranges::find(models, road.lamps->model) - models.begin());
                    road.lamps->model = models[now < models.size() ? (now + (direction < 0 ? models.size() - 1 : 1)) % models.size() : 0];
                }
            });
            break;
        case ROAD_COLOR: changeRoad([&](WorldRoad& road) { road.color = nextColor(ROAD_COLORS, road.color, direction); }); break;
        case ROAD_LINE_COLOR: changeRoad([&](WorldRoad& road) { road.line_color = nextColor(LINE_COLORS, road.line_color, direction); }); break;
        case ROAD_MIDDLE:
            changeRoad([&](WorldRoad& road) { road.middle = static_cast<MiddleLine>((static_cast<int>(road.middle) + (direction < 0 ? MIDDLE_LINE_COUNT - 1 : 1)) % MIDDLE_LINE_COUNT); });
            break;
        case ROAD_EDGES: changeRoad([](WorldRoad& road) { road.has_edge_lines = !road.has_edge_lines; }); break;
        case ROAD_LOOP: 
            changeRoad([](WorldRoad& road) {
                road.is_loop = !road.is_loop;
                road.start_hook.reset();  // a loop has no ends
                road.end_hook.reset();
            });
            break;
        case ROAD_RACE:
            changeRoad([](WorldRoad& road) { road.is_race = !road.is_race; });
            if (m_selection.road) {
                const WorldRoad& road = m_document.world().roads[*m_selection.road];
                const bool is_too_short = road.is_race && !trackOf(road, shapeRoad(m_drawing.assets.world, road, ownLaidRoads()));
                m_message = is_too_short ? langText("world.too_short", {{"metres", std::format("{:g}", SHORTEST_RACE)}}) : "";
            }
            break;
        case NEW_ZONE: newZone(); break;
        case ZONE_NAME: typeName(true); break;
        case ZONE_RADIUS:
            changeZone([&](WorldZone& zone) { zone.radius = std::clamp(zone.radius + static_cast<float>(direction), WorldZone::SMALLEST, WorldZone::LARGEST); });
            break;
        case ZONE_HEIGHT:
            changeZone([&](WorldZone& zone) { zone.height = std::clamp(zone.height + static_cast<float>(direction), WorldZone::SMALLEST, WorldZone::LARGEST); });
            break;
        case INSERT_POINT: insertPoint(); break;
        case SHOW_TRAFFIC: m_shows_traffic = !m_shows_traffic; break;
        case SHOW_PEOPLE: m_shows_people = !m_shows_people; break;
        case SHOW_POLICE: m_shows_police = !m_shows_police; break;
        case SHOW_PICKUPS: m_shows_pickups = !m_shows_pickups; break;
        case GO_TO_START:
        case RACE_GO_TO_START: goToStart(); break;
        case NEW_RACE: newRace(); break;
        case MOVE: begin(Tool::MOVE); break;
        case TURN: begin(Tool::TURN); break;
        case SCALE: begin(Tool::SCALE); break;
        case AXIS: {
            Axis& axis = m_operation ? m_operation->axis : m_axis;
            axis = static_cast<Axis>((static_cast<int>(axis) + (direction < 0 ? 3 : 1)) % 4);
            break;
        }
        case COPY: copy(); break;
        case DELETE_IT: deleteThem(); break;
        case UNDO: undo(false); break;
        case REDO: undo(true); break;
        case FRAME: frameSelected(); break;
        case ALL: selectAll(true); break;
        case NONE: selectAll(false); break;
        case WORLD:
            finish(true);
            stopInHand();
            if (!m_document.isSaved()) {
                m_message = langText("world.save_first");
            } else {
                m_document.openNext(direction);
                m_selection = {};
                m_original.reset();
                openMods();
            }
            break;
        case SAVE: save(); break;
        case BACK: leave(true); break;
        default: pressRace(id, direction); break;
    }
}

void WorldEditor::activateFocus() {
    const std::vector<Control> all = controls();
    if (std::ranges::find(all, m_focus, &Control::id) != all.end()) {
        press(m_focus, 1);
        if (isBusy() && !m_has_pointer) {  // then the sticks move it from the middle
            const SDL_FRect& area = m_camera.area();
            movePointer({area.x + area.w / 2, area.y + area.h / 2});
        }
    }
}

// To the nearest one that way. In a row of a choice or a slider, left and right change that.
void WorldEditor::moveFocus(int across, int down) {
    const std::vector<Control> all = controls();
    const auto now = std::ranges::find(all, m_focus, &Control::id);
    if (now == all.end()) {
        m_focus = all.front().id;
        return;
    }
    if (across != 0 && now->kind == Control::Kind::CHOICE) {
        press(m_focus, across);
        return;
    }
    if (across != 0 && now->kind == Control::Kind::SLIDER) {
        constexpr float HALF_HOUR = 1.0f / 48;
        slide(m_focus, now->value + static_cast<float>(across) * HALF_HOUR);
        return;
    }
    if (now->kind == Control::Kind::ROW && down != 0) {
        const auto number = static_cast<std::size_t>(m_focus - LIST_ROW);
        const std::size_t first = m_scroll, last = m_scroll + rowsShown() - 1;
        if ((down < 0 && number == first && first > 0) || (down > 0 && number == last && last + 1 < listNames().size())) {
            scroll(down);
            m_focus += down;
            return;
        }
    }
    // Up and down stay in one of the two windows; from its side one gets into the other.
    const float edge = m_camera.area().x + m_camera.area().w;
    const bool is_in_race = now->rect.x > edge;
    std::vector<Control> here, there;
    for (const Control& control : all) {
        ((control.rect.x > edge) == is_in_race ? here : there).push_back(control);
    }
    const int beside = controlBeside(here, *now, across, down).id;
    if (beside == m_focus && across == (is_in_race ? -1 : 1) && !there.empty()) {
        m_focus = std::ranges::min_element(there, {}, [&](const Control& control) { return std::fabs(control.rect.y - now->rect.y); })->id;
    } else {
        m_focus = beside;
    }
}

// --- Drawing ---

std::string WorldEditor::selectionText() const {
    const WorldFile& world = m_document.world();
    if (m_original) {
        std::string name = m_original->model.text();
        const auto found = std::ranges::find(m_kinds, m_original->model, &PropKind::model);
        const std::string owner = ownerOf(*m_original);
        if (owner == m_document.mod()) {
            return langText("world.lamp_of_road", {{"name", found != m_kinds.end() ? found->name : name}});
        }
        return langText(owner.empty() ? "world.original" : "world.of_mod", {{"name", found != m_kinds.end() ? found->name : name}, {"mod", owner}});
    }
    if (m_selection.props.size() == 1) {
        const WorldProp& prop = world.props[*m_selection.props.begin()];
        const auto found = std::ranges::find(m_kinds, prop.model, &PropKind::model);
        return langText("world.one_prop", {{"name", found != m_kinds.end() ? found->name : prop.model.text()},
                                           {"place", std::format("{:.1f}, {:.1f}, {:.1f}", prop.position.x, prop.position.y, prop.position.z)},
                                           {"turn", std::format("{:.0f}", prop.turn.z)},
                                           {"scale", prop.scale.x == prop.scale.y && prop.scale.y == prop.scale.z ? std::format("{:.2f}", prop.scale.x)
                                                                                                                  : std::format("{:.2f}, {:.2f}, {:.2f}", prop.scale.x, prop.scale.y, prop.scale.z)}});
    }
    if (m_selection.road && m_selection.props.empty()) {
        const WorldRoad& road = world.roads[*m_selection.road];
        return langText("world.one_road", {{"name", road.name}, {"points", std::to_string(road.points.size())}, {"selected", std::to_string(m_selection.points.size())}});
    }
    if (m_selection.race) {
        const WorldRace& race = world.races[*m_selection.race];
        return langText("world.one_road", {{"name", race.name}, {"points", std::to_string(race.points.size())}, {"selected", std::to_string(m_selection.race_points.size())}});
    }
    if (m_selection.zones.size() == 1 && m_selection.props.empty()) {
        const WorldZone& zone = world.zones[*m_selection.zones.begin()];
        return langText("world.one_zone", {{"name", zone.id.text()}, {"place", std::format("{:.1f}, {:.1f}, {:.1f}", zone.position.x, zone.position.y, zone.position.z)}});
    }
    return langText("world.count", {{"zones", std::to_string(world.zones.size())}, {"selected", std::to_string(m_selection.props.size() + m_selection.zones.size())}, {"props", std::to_string(world.props.size())}, {"roads", std::to_string(world.roads.size())}});
}

const WorldEditor::PropKind* WorldEditor::previewed() const {
    if (!listsProps()) {
        return nullptr;
    }
    const std::vector<std::size_t> shown = shownKinds();
    const int row = m_focus - LIST_ROW;
    if (row >= 0 && row < static_cast<int>(shown.size())) {
        return &m_kinds[shown[static_cast<std::size_t>(row)]];
    }
    return m_kind ? &m_kinds[*m_kind] : nullptr;
}

// A small picture in the panel, which leaves room for it.
std::optional<View> WorldEditor::previewOf(float width) {
    const PropKind* const kind = previewed();
    if (kind == nullptr) {
        return std::nullopt;
    }
    constexpr float ANGLE = 30, TURN = 0.7f;  // degrees; radians a second
    const Model& model = *m_drawing.assets.models.find(kind->model);
    const Vec3f middle = RR_vec3Scale(RR_vec3Add(model.lowest, model.highest), 0.5f);
    const float size = std::max(RR_vec3Length(RR_vec3Sub(model.highest, model.lowest)), 0.5f);
    Instance thing;
    thing.model = m_drawing.uploaded.model(kind->model);
    thing.faces_eye = kind->group == static_cast<int>(ObjectGroup::TREES);
    thing.level = 0;
    m_preview.poses.clear();
    thing.first_pose = addMovingPoses(m_preview, model, m_part_clock);
    m_preview.instances = {thing};
    m_preview.fog.is_on = false;
    m_preview.background.horizon = m_preview.background.above = {0.30f, 0.33f, 0.40f, 1};
    View view;
    view.scene = &m_preview;
    const float distance = size * 0.55f / std::tan(ANGLE * 3.14159265f / 360);
    const double angle = std::fmod(m_seconds * TURN, 6.283185307);
    view.camera.eye = {middle.x + distance * std::cos(angle), middle.y + distance * std::sin(angle), middle.z + distance * 0.25};
    view.camera.view_angle = ANGLE;
    view.camera.near_limit = std::max(distance * 0.02f, 0.02f);
    view.camera.far_limit = 0;
    view.camera.stretch = 1;
    lookAt(view.camera, {middle.x, middle.y, middle.z});
    view.left = PREVIEW.x / width;
    view.right = (PREVIEW.x + PREVIEW.w) / width;
    view.top = PREVIEW.y / SCREEN_HEIGHT;
    view.bottom = (PREVIEW.y + PREVIEW.h) / SCREEN_HEIGHT;
    return view;
}

void WorldEditor::drawPanel(OverlayPainter& painter) {
    if (previewed() != nullptr) {
        painter.box({0, 0, WIDTH, PREVIEW.y}, PLATE_DARK);
        painter.box({0, PREVIEW.y, INSET, PREVIEW.h}, PLATE_DARK);
        painter.box({WIDTH - INSET, PREVIEW.y, INSET, PREVIEW.h}, PLATE_DARK);
        painter.box({0, PREVIEW.y + PREVIEW.h, WIDTH, SCREEN_HEIGHT - PREVIEW.y - PREVIEW.h}, PLATE_DARK);
    } else {
        painter.box({0, 0, WIDTH, SCREEN_HEIGHT}, PLATE_DARK);
    }
    painter.text(langText("world.title"), INSET, 22, TITLE);
    const float list_height = static_cast<float>(rowsShown()) * ROW;
    painter.box({INSET, listTop(), INNER, list_height}, PLATE_LIGHT);
    if (const std::size_t count = listNames().size(); count > rowsShown()) {
        const float each = list_height / static_cast<float>(count);
        painter.box({INSET + INNER - 7, listTop() + static_cast<float>(m_scroll) * each, 5, static_cast<float>(rowsShown()) * each}, DIM);
    }
    for (const Control& control : controls()) {
        if (control.rect.x < WIDTH) {  // else it is in the race's window
            drawControl(painter, control, control.id == m_focus, langText("world.search"));
        }
    }
    float y = 890;
    y += painter.lines(selectionText(), INSET, y, INNER, 22, SMALL) + 4;
    TextStyle message = SMALL;
    message.color = ORANGE;
    painter.lines(m_message, INSET, y, INNER, 22, message);
}

void WorldEditor::drawHelp(OverlayPainter& painter) const {
    const SDL_FRect& area = m_camera.area();
    const auto key = [](std::string name, const char* what) { return Hint{{std::move(name)}, langText(what)}; };
    std::vector<Hint> all;
    if (m_uses_gamepad) {
        all = {key("A", m_operation ? "world.key.confirm" : m_press ? "world.key.select" : isBusy() ? "world.key.place" : "world.key.select"), key("HOLD A", "world.key.drag"),
                 key("LB + A", m_in_hand || oneMore() ? "world.key.more" : "world.key.add"), key("X", "world.key.press"), key("Y", m_operation ? "world.key.axis" : "world.key.move"),
                 key("B", isBusy() ? "world.key.cancel" : "world.key.leave"), key("LB / RB", "world.key.pages"), key("LT / RT", "world.key.up_down"), key("D-PAD", "world.key.panel")};
    } else if (m_is_flying) {
        all = {key("W A S D", "world.key.fly"), key("E / Q", "world.key.up_down"), key("SHIFT", "world.key.faster"), key("WHEEL", "world.key.speed"), key("F", "world.key.stop_flying")};
    } else if (m_press && m_press->is_frame) {
        all = {key("LET GO", "world.key.select"), key("RIGHT CLICK", "world.key.cancel")};
    } else if (m_operation && m_press) {
        all = {key("LET GO", "world.key.place"), key("X Y Z", "world.key.axis"), key("CTRL", "world.key.snap"), key("RIGHT CLICK", "world.key.cancel")};
    } else if (m_operation) {
        all = {key("X Y Z", "world.key.axis"), key("0 - 9", "world.key.number"), key("CTRL", "world.key.snap"), key("ALT", "world.key.no_hook"), key("LEFT CLICK", "world.key.confirm"), key("RIGHT CLICK", "world.key.cancel")};
    } else if (m_in_hand) {
        all = {key("LEFT CLICK", "world.key.place"), key("SHIFT + CLICK", "world.key.more"), key("ALT + WHEEL", "world.key.turn"), key("RIGHT CLICK", "world.key.stop")};
    } else if (m_new_zone) {
        all = {key("LEFT CLICK", "world.key.place"), key("RIGHT CLICK", "world.key.stop")};
    } else if (m_draws_race) {
        all = {key("LEFT CLICK", "world.key.add_point"), key("MIDDLE", "world.key.orbit"), key("SHIFT + MIDDLE", "world.key.pan"), key("WHEEL", "world.key.zoom"), key("CTRL + Z", "world.key.undo"), key("RIGHT CLICK", "world.key.stop")};
    } else if (m_draws_road) {
        all = {key("LEFT CLICK", m_hook ? "world.key.hook" : "world.key.add_point"), key("ALT", "world.key.no_hook"), key("CTRL + Z", "world.key.undo"), key("RIGHT CLICK", "world.key.stop")};
    } else {
        all = {key("F", "world.key.fly"), key("MIDDLE", "world.key.orbit"), key("SHIFT + MIDDLE", "world.key.pan"), key("WHEEL", "world.key.zoom"), key("LEFT CLICK", "world.key.select"),
               key("SHIFT + CLICK", oneMore() ? "world.key.more" : "world.key.add"), key("DRAG", "world.key.drag"), key("G", "world.key.move"), key("R", "world.key.turn"), key("S", "world.key.scale"), key("SHIFT + D", "world.key.copy"), key("X", "world.key.delete"), key("CTRL + Z", "world.key.undo"),
                 key("A / ALT + A", "world.key.all"), key("NUM . 1 3 7", "world.key.views")};
    }
    drawKeyHints(painter, all, area);
    if (m_operation || m_is_flying) {
        std::string text = m_is_flying ? langText("world.speed", {{"speed", std::format("{:g}", m_speed)}}) : m_operation->typed;
        painter.text(text, area.x + 24, 24, TITLE);
    }
}
