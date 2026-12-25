#include "race_page.hpp"

#include <algorithm>
#include <format>
#include <optional>
#include <utility>

#include "assets/assets.hpp"
#include "core/lang.hpp"
#include "debug/log.hpp"
#include "game/race/race_content.hpp"
#include "game/race/track_path.hpp"
#include "menu_style.hpp"

namespace {

constexpr float PAGE_WIDTH = 1248;
constexpr float TITLE_TOP = 60;
constexpr float ROWS_TOP = 150;
constexpr float ROW_HEIGHT = 74;
constexpr float VALUE_LEFT = 460;
constexpr float TEXT_INSET = 34;
constexpr float HELP_BOTTOM = 1024;
constexpr float HELP_LINE_HEIGHT = 32;
constexpr TextStyle TITLE_TEXT = {44, 7.5f, 0, CREAM};

constexpr GameMode LAP_MODES[] = {GameMode::ONE_LAP, GameMode::THREE_LAPS, GameMode::SEVEN_LAPS};

std::string modeLabel(GameMode mode) {
    switch (mode) {
        case GameMode::ONE_LAP: return langText("race.mode.one_lap");
        case GameMode::THREE_LAPS: return langText("race.mode.three_laps");
        case GameMode::SEVEN_LAPS: return langText("race.mode.seven_laps");
        default: return langText("race.mode.thrash");
    }
}

// The police's own bikes come with the police.
bool isPoliceBike(const TextId& id) { return id.text().find("police") != std::string::npos; }

int turned(int value, int direction, int count) { return (value + direction + count) % count; }

std::optional<Assets> readAssets(const std::string& rom_path) {
    std::size_t size = 0;
    auto* const bytes = static_cast<std::uint8_t*>(SDL_LoadFile(rom_path.c_str(), &size));
    if (bytes == nullptr) {
        return std::nullopt;
    }
    std::vector<std::uint8_t> rom(bytes, bytes + size);
    SDL_free(bytes);
    return loadAssets(std::move(rom));
}

}  // namespace

bool RacePage::open(const std::string& rom_path) {
    if (m_tracks.empty() || rom_path != m_rom_path) {
        const std::optional<Assets> assets = readAssets(rom_path);
        if (!assets) {
            return false;
        }
        const Content content = raceContent(*assets);
        m_tracks.clear();
        m_bikes.clear();
        for (const auto& [id, kind] : content.tracks) {
            const bool is_circuit = kind.path->start != 0;
            m_tracks.push_back({id, kind.name_key, is_circuit, is_circuit ? kind.path->lap_length : kind.path->path_length});
        }
        for (const auto& [id, kind] : content.bikes) {
            if (!isPoliceBike(id)) {
                m_bikes.push_back({id, kind.name_key, kind.tuning.is_cruiser});
            }
        }
        if (m_tracks.empty() || m_bikes.empty()) {
            LOG_ERROR("race", "the ROM has {} tracks and {} bikes", m_tracks.size(), m_bikes.size());
            m_tracks.clear();
            return false;
        }
        m_rom_path = rom_path;
        for (int i = 0; i < MAX_LOCAL_PLAYERS; i++) {
            m_choices.players[i] = {m_bikes[0].id, i, DEVICE_AUTOMATIC};
        }
        chooseTrack(0);
    }
    m_is_open = true;
    m_message.clear();
    m_list.select(0);
    return true;
}

void RacePage::chooseTrack(int number) {
    m_track = number;
    m_choices.track = track().id;
    if (!track().is_circuit) {
        m_choices.mode = GameMode::THRASH;
    } else if (m_choices.mode == GameMode::THRASH) {
        m_choices.mode = GameMode::THREE_LAPS;
    }
}

std::vector<MenuRow> RacePage::rows() {
    std::vector<MenuRow> rows;
    const std::string length = std::format("{:.1f}", track().length / 1000);
    rows.push_back({RowKind::CHOICE, langText("race.track"), langText(track().name_key),
                    langText(track().is_circuit ? "race.track.circuit" : "race.track.help", {{"km", length}}),
                    [this](int direction) { chooseTrack(turned(m_track, direction, static_cast<int>(m_tracks.size()))); }});
    if (track().is_circuit) {
        rows.push_back({RowKind::CHOICE, langText("race.mode"), modeLabel(m_choices.mode), langText("race.mode.help"), [this](int direction) {
            const auto now = std::ranges::find(LAP_MODES, m_choices.mode) - std::begin(LAP_MODES);
            m_choices.mode = LAP_MODES[turned(static_cast<int>(now), direction, static_cast<int>(std::size(LAP_MODES)))];
        }});
    } else {
        rows.push_back({RowKind::UNUSABLE, langText("race.mode"), modeLabel(m_choices.mode), langText("race.mode.no_laps"), {}});
    }
    rows.push_back({RowKind::CHOICE, langText("race.physics"), langText(m_choices.physics.has_n64_jumps ? "race.physics.n64_jumps" : "race.physics.rate", {{"n", std::to_string(m_choices.physics.steps_per_second)}}),
                    langText(m_choices.physics.has_n64_jumps ? "race.physics.n64_jumps.help" : "race.physics.help", {{"n", std::to_string(m_choices.physics.steps_per_second)}}), [this](int direction) {
        const auto now = std::ranges::find(PHYSICS_CHOICES, m_choices.physics) - std::begin(PHYSICS_CHOICES);
        m_choices.physics = PHYSICS_CHOICES[turned(static_cast<int>(now), direction, static_cast<int>(std::size(PHYSICS_CHOICES)))];
    }});
    rows.push_back({RowKind::CHOICE, langText("race.handling"), langText(m_choices.handling == Handling::QUICK ? "race.handling.quick" : "race.handling.original"),
                    langText("race.handling.help"), [this](int) {
        m_choices.handling = m_choices.handling == Handling::QUICK ? Handling::ORIGINAL : Handling::QUICK;
    }});
    rows.push_back({RowKind::CHOICE, langText("race.players"), std::to_string(m_choices.player_count), langText("race.players.help"), [this](int direction) {
        m_choices.player_count = turned(m_choices.player_count - 1, direction, MAX_LOCAL_PLAYERS) + 1;
        m_player = std::min(m_player, m_choices.player_count - 1);
    }});
    if (m_choices.player_count > 1) {
        rows.push_back({RowKind::CHOICE, langText("race.screen"), langText(m_choices.has_own_windows ? "race.screen.windows" : "race.screen.split"),
                        langText("race.screen.help"), [this](int) { m_choices.has_own_windows = !m_choices.has_own_windows; }});
        rows.push_back({RowKind::CHOICE, langText("race.player_shown"), langText("race.player", {{"n", std::to_string(m_player + 1)}}),
                        langText("race.player_shown.help"), [this](int direction) { m_player = turned(m_player, direction, m_choices.player_count); }});
    }

    const auto bike = std::ranges::find(m_bikes, player().bike, &BikeChoice::id) - m_bikes.begin();
    rows.push_back({RowKind::CHOICE, langText("race.bike"), langText(m_bikes[bike].name_key),
                    langText(m_bikes[bike].is_cruiser ? "race.bike.cruiser" : "race.bike.sport"),
                    [this, bike](int direction) { player().bike = m_bikes[turned(static_cast<int>(bike), direction, static_cast<int>(m_bikes.size()))].id; }});
    constexpr int MEN = RIDER_CHOICES / 2;
    const bool is_woman = player().rider >= MEN;
    rows.push_back({RowKind::CHOICE, langText("race.rider"),
                    langText(is_woman ? "race.rider.woman" : "race.rider.man", {{"n", std::to_string(player().rider % MEN + 1)}}),
                    langText("race.rider.help"), [this](int direction) { player().rider = turned(player().rider, direction, RIDER_CHOICES); }});

    const std::vector<SDL_JoystickID> gamepads = connectedGamepads();
    const PlayerDevices devices = assignDevices(m_choices, gamepads)[m_player];
    const std::string help = devices.hasNone() ? langText("race.device.none") : langText("race.device.help", {{"devices", devicesText(devices, gamepads)}});
    rows.push_back({RowKind::CHOICE, langText("race.device"), deviceLabel(player().device), help,
                    [this](int direction) { player().device = turned(player().device, direction, DEVICE_COUNT); }});
    rows.push_back({RowKind::ACTION, langText("race.start"), "", langText("race.start.help"), [this](int) { m_wants_start = true; }});
    return rows;
}

void RacePage::placeList() {
    const float left = std::max((m_place.width() - PAGE_WIDTH) / 2, 0.0f);
    m_list.place({left, ROWS_TOP, PAGE_WIDTH, ROW_HEIGHT, VALUE_LEFT});
}

SDL_FRect RacePage::closeRect() const {
    constexpr float SIZE = 72;
    const float left = std::max((m_place.width() - PAGE_WIDTH) / 2, 0.0f);
    return {left + PAGE_WIDTH - SIZE, TITLE_TOP - (SIZE - TITLE_TEXT.height) / 2, SIZE, SIZE};
}

void RacePage::handleEvent(const SDL_Event& event) {
    placeList();
    const std::vector<MenuRow> all_rows = rows();
    const int before = m_list.selected();
    const MenuPress press = m_input.read(event);
    if (press.action == MenuAction::BACK) {
        m_is_open = false;
    } else if (m_list.act(all_rows, press)) {
        m_message.clear();
    } else if (event.type == SDL_EVENT_MOUSE_MOTION || event.type == SDL_EVENT_MOUSE_BUTTON_DOWN) {
        const bool is_click = event.type == SDL_EVENT_MOUSE_BUTTON_DOWN;
        const SDL_FPoint mouse = is_click ? m_place.toLayout(event.button.x, event.button.y) : m_place.toLayout(event.motion.x, event.motion.y);
        const SDL_FRect close = closeRect();
        m_points_at_close = SDL_PointInRectFloat(&mouse, &close);
        if (!is_click) {
            m_list.pointAt(all_rows, mouse);
        } else if (event.button.button == SDL_BUTTON_LEFT) {
            m_message.clear();
            m_is_open = !m_points_at_close;
            m_list.click(all_rows, mouse);
        }
    }
    if (m_list.selected() != before) {
        m_message.clear();
    }
    // The number of players changes the rows; the selected one stays the same.
    const int row = findRow(rows(), all_rows[m_list.selected()].label);
    m_list.select(std::max(row, 0));
}

void RacePage::draw(MenuPainter& painter) {
    placeList();
    painter.box({0, 0, m_place.width(), SCREEN_HEIGHT}, {0.03f, 0.015f, 0.015f, 0.80f});
    const SDL_FRect first = m_list.rowRect(0);
    painter.text(langText("race.title"), first.x + TEXT_INSET, TITLE_TOP, TITLE_TEXT);
    const SDL_FRect close = closeRect();
    if (m_points_at_close) {
        painter.box(close, {RED.r, RED.g, RED.b, 0.24f});
    }
    painter.textCentered("X", close, {23, 4, 0, m_points_at_close ? CREAM : DIM});

    const std::vector<MenuRow> all_rows = rows();
    m_list.draw(painter, all_rows);
    const std::string& text = m_message.empty() ? all_rows[m_list.selected()].help : m_message;
    const TextStyle style = {19, 2.8f, 0, m_message.empty() ? DIM : CREAM};
    const float width = PAGE_WIDTH - 2 * TEXT_INSET;
    const float height = static_cast<float>(linesOf(text, style, width).size()) * HELP_LINE_HEIGHT;
    painter.lines(text, first.x + TEXT_INSET, HELP_BOTTOM - height, width, HELP_LINE_HEIGHT, style);
}
