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
constexpr float STATUS_TOP = 128;
constexpr float ROWS_TOP = 168;
constexpr float ROW_HEIGHT = 74;
constexpr float ROWS_HEIGHT = 785;  // more rows are less high
constexpr float VALUE_LEFT = 460;
constexpr float TEXT_INSET = 34;
constexpr float HELP_BOTTOM = 1024;
constexpr float HELP_LINE_HEIGHT = 32;
constexpr std::size_t LONGEST_TEXT = 24;  // of what one types
constexpr TextStyle TITLE_TEXT = {44, 7.5f, 0, CREAM};

constexpr GameMode LAP_MODES[] = {GameMode::ONE_LAP, GameMode::THREE_LAPS, GameMode::SEVEN_LAPS};

constexpr RaceLevel LEVELS[] = {RaceLevel::LEVEL_1, RaceLevel::LEVEL_2, RaceLevel::LEVEL_3,  RaceLevel::LEVEL_4,
                                RaceLevel::LEVEL_5, RaceLevel::SCOOTER, RaceLevel::INSANITY};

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

std::size_t textLength(const std::string& text) {
    return static_cast<std::size_t>(std::ranges::count_if(text, [](char c) { return (c & 0xC0) != 0x80; }));  // UTF-8
}

void removeLastLetter(std::string& text) {
    while (!text.empty() && (text.back() & 0xC0) == 0x80) {
        text.pop_back();
    }
    if (!text.empty()) {
        text.pop_back();
    }
}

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
        for (int i = 0; i < MAX_SCREEN_PLAYERS; i++) {
            m_choices.players[i] = {m_bikes[0].id, i, DEVICE_AUTOMATIC, ""};
        }
        m_choices.players[0].name = m_settings.player_name;
        m_port = std::to_string(m_settings.host_port);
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
    static constexpr const char* PLAY[] = {"race.play.here", "race.play.host", "race.play.join"};
    static constexpr const char* PLAY_HELP[] = {"race.play.here.help", "race.play.host.help", "race.play.join.help"};
    const std::string play = langText(PLAY[static_cast<int>(m_play)]);
    if (m_online) {
        rows.push_back({RowKind::UNUSABLE, langText("race.play"), play, langText("race.play.online"), {}});
    } else {
        rows.push_back({RowKind::CHOICE, langText("race.play"), play, langText(PLAY_HELP[static_cast<int>(m_play)]), [this](int direction) {
            m_play = static_cast<Play>(turned(static_cast<int>(m_play), direction, static_cast<int>(std::size(PLAY))));
        }});
    }
    addRaceRows(rows);
    addPlayerRows(rows);
    if (m_play == Play::HERE) {
        rows.push_back({RowKind::ACTION, langText("race.start"), "", langText("race.start.help"), [this](int) { m_wants_start = true; }});
    } else {
        addOnlineRows(rows);
    }
    return rows;
}

// The host chooses these; the others see them.
void RacePage::addRaceRows(std::vector<MenuRow>& rows) {
    if (m_play == Play::JOIN) {
        const World* const world = m_online && m_online->isConnected() ? &m_online->client().world() : nullptr;
        const auto known = world != nullptr ? std::ranges::find(m_tracks, world->track, &TrackChoice::id) : m_tracks.end();
        if (known != m_tracks.end()) {
            const RaceRules& rules = world->rules;
            const std::string physics = langText(rules.has_n64_jumps ? "race.physics.n64_jumps" : "race.physics.rate", {{"n", std::to_string(rules.steps_per_second)}});
            const std::string help = langText("race.host_decides");
            rows.push_back({RowKind::UNUSABLE, langText("race.track"), langText(known->name_key), help, {}});
            rows.push_back({RowKind::UNUSABLE, langText("race.mode"), modeLabel(rules.mode), help, {}});
            rows.push_back({RowKind::UNUSABLE, langText("race.level"), levelLabel(rules.level), help, {}});
            rows.push_back({RowKind::UNUSABLE, langText("race.physics"), physics, help, {}});
            rows.push_back({RowKind::UNUSABLE, langText("race.handling"), langText(rules.handling == Handling::QUICK ? "race.handling.quick" : "race.handling.original"), help, {}});
        }
        return;
    }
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
    const std::string level_label = levelLabel(raceLevel(m_choices));
    rows.push_back({RowKind::CHOICE, langText("race.level"), m_choices.level ? level_label : langText("race.level.automatic", {{"level", level_label}}),
                    langText("race.level.help"), [this](int direction) {
        // 0 is automatic.
        const auto now = m_choices.level ? std::ranges::find(LEVELS, *m_choices.level) - std::begin(LEVELS) + 1 : 0;
        const int next = turned(static_cast<int>(now), direction, static_cast<int>(std::size(LEVELS)) + 1);
        m_choices.level = next == 0 ? std::nullopt : std::optional(LEVELS[next - 1]);
    }});
    rows.push_back({RowKind::CHOICE, langText("race.physics"), langText(m_choices.physics.has_n64_jumps ? "race.physics.n64_jumps" : "race.physics.rate", {{"n", std::to_string(m_choices.physics.steps_per_second)}}),
                    langText(m_choices.physics.has_n64_jumps ? "race.physics.n64_jumps.help" : "race.physics.help", {{"n", std::to_string(m_choices.physics.steps_per_second)}}), [this](int direction) {
        const auto now = std::ranges::find(PHYSICS_CHOICES, m_choices.physics) - std::begin(PHYSICS_CHOICES);
        m_choices.physics = PHYSICS_CHOICES[turned(static_cast<int>(now), direction, static_cast<int>(std::size(PHYSICS_CHOICES)))];
    }});
    rows.push_back({RowKind::CHOICE, langText("race.handling"), langText(m_choices.handling == Handling::QUICK ? "race.handling.quick" : "race.handling.original"),
                    langText("race.handling.help"), [this](int) {
        m_choices.handling = m_choices.handling == Handling::QUICK ? Handling::ORIGINAL : Handling::QUICK;
    }});
}

void RacePage::addPlayerRows(std::vector<MenuRow>& rows) {
    if (!m_online) {  // the host has been told how many we are
        rows.push_back({RowKind::CHOICE, langText("race.players"), std::to_string(m_choices.player_count), langText("race.players.help"), [this](int direction) {
            m_choices.player_count = turned(m_choices.player_count - 1, direction, MAX_SCREEN_PLAYERS) + 1;
            m_player = std::min(m_player, m_choices.player_count - 1);
        }});
    }
    if (m_choices.player_count > 1) {
        rows.push_back({RowKind::CHOICE, langText("race.screen"), langText(m_choices.has_own_windows ? "race.screen.windows" : "race.screen.split"),
                        langText("race.screen.help"), [this](int) { m_choices.has_own_windows = !m_choices.has_own_windows; }});
        rows.push_back({RowKind::CHOICE, langText("race.player_shown"), langText("race.player", {{"n", std::to_string(m_player + 1)}}),
                        langText("race.player_shown.help"), [this](int direction) { m_player = turned(m_player, direction, m_choices.player_count); }});
    }

    if (m_play != Play::HERE && !m_online) {
        rows.push_back(textRow("race.name", "race.name.help", player().name, player().name.empty() ? langText("online.nameless") : player().name));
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
}

void RacePage::addOnlineRows(std::vector<MenuRow>& rows) {
    if (!m_online) {
        if (m_play == Play::HOST) {
            rows.push_back(textRow("race.port", "race.port.help", m_port, m_port));
            rows.push_back({RowKind::CHOICE, langText("race.open_to"), langText(m_settings.host_for_network ? "race.open_to.network" : "race.open_to.this_pc"),
                            langText(m_settings.host_for_network ? "race.open_to.network.help" : "race.open_to.this_pc.help"),
                            [this](int) { m_settings.host_for_network = !m_settings.host_for_network; }});
        } else {
            rows.push_back(textRow("race.address", "race.address.help", m_settings.join_address, m_settings.join_address));
        }
        const bool hosts = m_play == Play::HOST;
        rows.push_back({RowKind::ACTION, langText(hosts ? "race.host" : "race.join"), "", langText(hosts ? "race.host.help" : "race.join.help"), [this](int) { goOnline(); }});
        return;
    }
    if (m_online->client().state() == ClientState::ASKING_FOR_MODS) {
        std::string names;
        for (const ModInfo& mod : m_online->client().missingMods()) {
            names += (names.empty() ? "" : ", ") + mod.id;
        }
        rows.push_back({RowKind::ACTION, langText("race.get_mods"), "", langText("race.get_mods.help", {{"mods", names}}),
                        [this](int) { m_online->client().answerMods(true); }});
    }
    if (m_online->isHost() && m_online->isConnected()) {
        rows.push_back({RowKind::ACTION, langText("race.start"), "", langText("race.start_online.help"),
                        [this](int) { m_online->startRace(m_choices, m_settings.bugs); }});
    }
    rows.push_back({RowKind::ACTION, langText(m_online->isHost() ? "race.stop_hosting" : "race.leave"), "",
                    langText(m_online->isHost() ? "race.stop_hosting.help" : "race.leave.help"), [this](int) { leaveOnline(); }});
}

// --- Online ---

void RacePage::goOnline() {
    if (!saveSettings(m_settings_path, m_settings)) {
        m_message = langText("settings.not_saved");
    }
    const std::optional<Assets> assets = readAssets(m_rom_path);
    if (!assets) {
        m_message = langText("rom.cant_open");
        return;
    }
    const char* const folder = SDL_GetBasePath();
    const std::string folder_text = folder != nullptr ? folder : "";
    GameData data = {assets->world, raceContent(*assets), std::u8string(folder_text.begin(), folder_text.end())};
    std::string problem;
    m_online = m_play == Play::HOST ? OnlineGame::host(std::move(data), m_choices, m_settings.bugs, {m_settings.host_port, m_settings.host_for_network}, problem)
                                    : OnlineGame::join(std::move(data), m_choices, m_settings.join_address, problem);
    m_message = problem;
    m_list.select(0);
    if (m_online && m_play == Play::HOST) {
        m_list.select(std::max(findRow(rows(), langText("race.track")), 0));
    }
}

void RacePage::leaveOnline() {
    m_online.reset();
    m_list.select(0);
}

void RacePage::close() {
    m_is_open = false;
    m_online.reset();
}

void RacePage::update(Uint64 now_ns) {
    if (!m_online) {
        return;
    }
    m_online->update(now_ns);
    if (m_online->isOver()) {
        const std::string reason = m_online->endText();
        leaveOnline();
        m_message = reason;
        return;
    }
    m_online->setPlayers(m_choices);
    m_online->showNextRace(m_choices, m_settings.bugs);
    m_wants_start = m_online->wantsRace();
    m_list.select(std::min(m_list.selected(), static_cast<int>(rows().size()) - 1));  // there may be fewer now
}

void RacePage::raceLeft() {
    if (m_online && !m_online->isOver()) {
        m_online->leaveRace();
    }
}

std::string RacePage::statusText() const { return m_online ? m_online->statusText() : std::string(); }

// --- Typing ---

MenuRow RacePage::textRow(const char* key, const char* help, std::string& text, const std::string& shown) {
    return {RowKind::TEXT, langText(key), shown, langText(help), [this, &text](int) { paste(text); }, langText("race.paste")};
}

void RacePage::paste(std::string& text) {
    char* const copied = SDL_GetClipboardText();
    std::string wanted = copied != nullptr ? copied : "";
    SDL_free(copied);
    std::erase_if(wanted, [](char c) { return static_cast<unsigned char>(c) < ' '; });
    const auto first = wanted.find_first_not_of(' ');
    if (first != std::string::npos && wanted.size() <= 4 * LONGEST_TEXT) {
        text = wanted.substr(first, wanted.find_last_not_of(' ') + 1 - first);
        textChanged();
    }
}

void RacePage::textChanged() {
    for (std::string* const text : {&m_port, &m_settings.join_address, &player().name}) {
        while (textLength(*text) > LONGEST_TEXT) {
            removeLastLetter(*text);
        }
    }
    std::erase_if(m_port, [](char c) { return c < '0' || c > '9'; });
    m_port.resize(std::min<std::size_t>(m_port.size(), 5));
    m_settings.host_port = std::clamp(SDL_atoi(m_port.c_str()), 1, 65535);
    m_settings.player_name = m_choices.players[0].name;
    m_message.clear();
}

// Whether the event was for the text. Up, Down, Enter and Escape stay the menu's.
bool RacePage::typeInto(std::string& text, const SDL_Event& event) {
    if (event.type == SDL_EVENT_TEXT_INPUT) {
        text += event.text.text;
        textChanged();
        return true;
    }
    if (event.type != SDL_EVENT_KEY_DOWN) {
        return false;
    }
    switch (event.key.key) {
        case SDLK_UP: case SDLK_DOWN: case SDLK_ESCAPE: return false;
        case SDLK_BACKSPACE:
        case SDLK_DELETE:
            removeLastLetter(text);
            textChanged();
            return true;
        case SDLK_V:
            if ((event.key.mod & SDL_KMOD_CTRL) != 0) {
                paste(text);
            }
            return true;
        default: return true;  // a letter: it comes as text, too
    }
}

void RacePage::placeList() {
    const float left = std::max((m_place.width() - PAGE_WIDTH) / 2, 0.0f);
    m_list.place({left, ROWS_TOP, PAGE_WIDTH, std::min(ROW_HEIGHT, ROWS_HEIGHT / static_cast<float>(rows().size())), VALUE_LEFT});
}

SDL_FRect RacePage::closeRect() const {
    constexpr float SIZE = 72;
    const float left = std::max((m_place.width() - PAGE_WIDTH) / 2, 0.0f);
    return {left + PAGE_WIDTH - SIZE, TITLE_TOP - (SIZE - TITLE_TEXT.height) / 2, SIZE, SIZE};
}

// Back closes the page. From an online game it first only goes to the row that ends it, so that nobody leaves by accident.
void RacePage::goBack() {
    const int last = static_cast<int>(rows().size()) - 1;
    if (!m_online) {
        m_is_open = false;
    } else if (m_list.selected() != last) {
        m_list.select(last);
    } else {
        leaveOnline();
    }
}

void RacePage::handleEvent(const SDL_Event& event) {
    placeList();
    const std::vector<MenuRow> all_rows = rows();
    const int before = m_list.selected();
    if (all_rows[before].kind == RowKind::TEXT && m_typed != nullptr && typeInto(*m_typed, event)) {
        return;
    }
    const MenuPress press = m_input.read(event);
    if (press.action == MenuAction::BACK) {
        goBack();
        return;
    }
    if (m_list.act(all_rows, press)) {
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
            if (m_points_at_close) {
                goBack();
                return;
            }
            m_list.click(all_rows, mouse);
        }
    }
    if (m_list.selected() != before) {
        m_message.clear();
    }
    // Some choices change the rows; the selected one stays the same.
    const std::vector<MenuRow> now = rows();
    if (now.size() != all_rows.size() && m_list.selected() < static_cast<int>(all_rows.size())) {
        m_list.select(std::max(findRow(now, all_rows[m_list.selected()].label), 0));
    }
    listenForText(now[m_list.selected()]);
}

void RacePage::listenForText(const MenuRow& row) {
    const bool is_text = m_is_open && row.kind == RowKind::TEXT;
    m_typed = !is_text                            ? nullptr
              : row.label == langText("race.name") ? &player().name
              : row.label == langText("race.port") ? &m_port
                                                   : &m_settings.join_address;
    if (is_text != SDL_TextInputActive(m_place.window())) {
        is_text ? SDL_StartTextInput(m_place.window()) : SDL_StopTextInput(m_place.window());
    }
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

    const TextStyle status = {21, 3.2f, 0, CREAM};
    painter.text(fitText(statusText(), PAGE_WIDTH - 2 * TEXT_INSET, status), first.x + TEXT_INSET, STATUS_TOP, status);

    const std::vector<MenuRow> all_rows = rows();
    m_list.draw(painter, all_rows);
    const std::string& text = m_message.empty() ? all_rows[m_list.selected()].help : m_message;
    const TextStyle style = {19, 2.8f, 0, m_message.empty() ? DIM : CREAM};
    const float width = PAGE_WIDTH - 2 * TEXT_INSET;
    const float height = static_cast<float>(linesOf(text, style, width).size()) * HELP_LINE_HEIGHT;
    painter.lines(text, first.x + TEXT_INSET, HELP_BOTTOM - height, width, HELP_LINE_HEIGHT, style);
}
