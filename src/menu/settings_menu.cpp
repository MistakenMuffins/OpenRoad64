#include "settings_menu.hpp"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <utility>

#include "core/lang.hpp"
#include "debug/log.hpp"
#include "discord/discord.hpp"
#include "game_ui.hpp"
#include "input_labels.hpp"
#include "menu_style.hpp"
#include "program/languages.hpp"
#include "updates/updates.hpp"

namespace {

enum Column : int { COLUMN_KEY, COLUMN_GAMEPAD, COLUMN_COUNT };

constexpr const char* TAB_KEYS[TAB_COUNT] = {"settings.tabs.gameplay", "settings.tabs.graphics", "settings.tabs.controls",
                                             "settings.tabs.bugs",     "settings.tabs.audio",    "settings.tabs.online",
                                             "settings.tabs.mods",     "settings.tabs.importers", "settings.tabs.dev",
                                             "settings.tabs.about"};
constexpr const char* COLUMN_KEYS[COLUMN_COUNT] = {"settings.controls.keys", "settings.controls.gamepad"};
constexpr const char* BUG_GROUP_KEYS[BUG_GROUP_COUNT] = {"settings.bugs.tires", "settings.bugs.crashes", "settings.bugs.walls",
                                                         "settings.bugs.race",  "settings.bugs.camera",  "settings.bugs.looks", "settings.bugs.sound"};

struct InputGroup {
    const char* heading_key;
    std::vector<N64Input> inputs;
};
const InputGroup INPUT_GROUPS[] = {
    {"settings.controls.riding", {N64_Z, N64_R, N64_B, N64_STICK_LEFT, N64_STICK_RIGHT, N64_STICK_UP, N64_STICK_DOWN, N64_A}},
    {"settings.controls.fighting", {N64_C_RIGHT, N64_C_DOWN, N64_C_LEFT, N64_C_UP, N64_L}},
    {"settings.controls.other", {N64_START, LIGHTS_INPUT, N64_DPAD_UP, N64_DPAD_DOWN, N64_DPAD_LEFT, N64_DPAD_RIGHT}},
};

// The panel fits a 4:3 screen, and is wider and centred on wider ones.
constexpr float PANEL_MARGIN = 40.0f;
constexpr float PANEL_LEAST_WIDTH = 1360.0f;
constexpr float PANEL_MOST_WIDTH = 1720.0f;
constexpr float RAIL_PART = 0.17f;   // of its width: the sections
constexpr float ASIDE_PART = 0.23f;  // and the help
constexpr float HINTS_HEIGHT = 56.0f;
constexpr float INSET = 24.0f;  // of texts from the edge of their part

constexpr float CONTENT_TOP = PANEL_MARGIN + 24.0f;
constexpr float CONTENT_BOTTOM = SCREEN_HEIGHT - PANEL_MARGIN - HINTS_HEIGHT - 16.0f;
constexpr float CLOSE_SIZE = 60.0f;

constexpr float TAB_HEIGHT = 66.0f;
constexpr float TAB_SLANT = 20.0f;
constexpr TextStyle TAB_TEXT = {23.0f, 3.8f, 0.0f, DIM, false};

constexpr float ROW_HEIGHT = 52.0f;
constexpr float ROW_MARGIN = 20.0f;  // beside the rows; the scroll bar is in there
constexpr float CHOICE_MARGIN = 10.0f;
constexpr float CHOICE_GAP = 24.0f;  // at least that far from the row's name
constexpr float SCROLL_BAR_WIDTH = 10.0f;
constexpr TextStyle ROW_TEXT = {21.0f, 3.5f, 0.0f, DIM, false};
constexpr TextStyle HEADING_TEXT = {19.0f, 3.4f, 0.0f, ORANGE, false};
constexpr float PANEL_GAP = 12.0f;  // above a heading, to the panel before it
constexpr TextStyle NOTE_TEXT = {14.0f, 2.3f, 0.0f, ORANGE, false};
constexpr float NOTE_WIDTH = 100.0f;

// "< value >", where the choices don't fit beside each other.
constexpr float ARROWS_MOST_WIDTH = 400.0f;
constexpr float ARROW_SIZE = 44.0f;

constexpr float VOLUME_STEP = 38.0f;
constexpr float VOLUME_WIDTH = (VOLUME_MAX + 1) * VOLUME_STEP;  // left of the first bar it is silent

// Help.
constexpr float ASIDE_TOP = PANEL_MARGIN + CLOSE_SIZE + 16.0f;
constexpr float HELP_LINE_HEIGHT = 30.0f;
constexpr TextStyle NAME_TEXT = {22.0f, 3.7f, 0.0f, ORANGE, false};
constexpr TextStyle HELP_TEXT = {19.0f, 2.8f, 0.0f, DIM, false};
constexpr TextStyle MESSAGE_TEXT = {19.0f, 2.8f, 0.0f, CREAM, false};

// The Controls: the players' tabs, and the window under them with the rows and, at its bottom, the help.
constexpr float PLAYER_TABS_HEIGHT = 84.0f;
constexpr float PLAYER_WINDOW_EDGE = 8.0f;  // from the section's, and from it to the rows
constexpr float CONTROLS_HELP_HEIGHT = 106.0f;
constexpr float CONTROL_COLUMN_PART = 0.29f;  // of the row's width

// A mod's page: its name above the rows, and the button back below them.
constexpr float MOD_TOP_HEIGHT = 108.0f;
constexpr float MOD_BACK_HEIGHT = 56.0f;
constexpr TextStyle MOD_NAME_TEXT = {44.0f, 7.6f, 0.0f, CREAM, false};
constexpr TextStyle MOD_ABOUT_TEXT = {19.0f, 2.8f, 0.0f, DIM, false};

// About has text instead of rows.
constexpr float ABOUT_LINE_HEIGHT = 40.0f;
constexpr float ABOUT_GAP = 32.0f;
constexpr TextStyle ABOUT_NAME = {52.0f, 10.0f, 0.16f, CREAM, false};
constexpr TextStyle ABOUT_VERSION = {24.0f, 3.9f, 0.0f, ORANGE, false};
constexpr TextStyle ABOUT_TEXT = {22.0f, 3.4f, 0.0f, CREAM, false};

const std::vector<SDL_Point> WINDOW_SIZES = {{1024, 768},  {1280, 720},  {1280, 960},  {1600, 900},
                                             {1920, 1080}, {2560, 1080}, {2560, 1440}, {3440, 1440}, {3840, 1080},
                                             {3840, 1600}, {3840, 2160}, {5120, 1440}, {5120, 2160}};

std::string sizeLabel(int width, int height) {
    return std::to_string(width) + " x " + std::to_string(height);
}

std::string onOff(bool on) {
    return langText(on ? "settings.on" : "settings.off");
}

std::vector<std::string> speakerNames() {
    std::vector<std::string> names;
    int count = 0;
    SDL_AudioDeviceID* const devices = SDL_GetAudioPlaybackDevices(&count);
    for (int i = 0; i < count; i++) {
        const char* const name = SDL_GetAudioDeviceName(devices[i]);
        if (name != nullptr) {
            names.push_back(name);
        }
    }
    SDL_free(devices);
    return names;
}

bool isIn(const SDL_FRect& rect, SDL_FPoint point) { return SDL_PointInRectFloat(&point, &rect); }

// The first one that can be selected, or -1.
int firstRow(const std::vector<MenuRow>& rows) {
    const auto found = std::ranges::find_if(rows, canBeSelected);
    return found == rows.end() ? -1 : static_cast<int>(found - rows.begin());
}

// The heading that a row belongs to, or -1 if there is none above it.
int headingOf(const std::vector<MenuRow>& rows, int row) {
    while (row >= 0 && rows[static_cast<std::size_t>(row)].kind != RowKind::HEADING) {
        row--;
    }
    return row;
}

// Whether keys and gamepad buttons are listed below this heading.
bool isAboveControls(const std::vector<MenuRow>& rows, int heading) {
    const auto first = rows.begin() + heading + 1;
    const auto end = std::find_if(first, rows.end(), [](const MenuRow& row) { return row.kind == RowKind::HEADING; });
    return std::any_of(first, end, [](const MenuRow& row) { return row.kind == RowKind::CONTROL; });
}

}  // namespace

SettingsMenu::SettingsMenu(MenuPlace& place, Settings& settings, std::string settings_path, RaceChoices& choices)
    : m_place(place),
      m_window(place.window()),
      m_settings(settings),
      m_settings_path(std::move(settings_path)),
      m_choices(choices),
      m_player_tabs(choices, settings.controls) {}

void SettingsMenu::update() {
    if (m_import_pages) {
        m_import_pages->update();
    }
}

void SettingsMenu::applyAll() {
    applyBackgroundInput();
    applyWindowSize();
    m_place.setVsync(m_settings.vsync);
    if (m_settings.fullscreen) {
        SDL_SetWindowFullscreen(m_window, true);
    }
}

void SettingsMenu::open(SDL_JoystickID device, bool is_in_race) {
    SDL_InitSubSystem(SDL_INIT_AUDIO);  // to list the speakers; without it there is just the default
    m_open = true;
    m_is_in_race = is_in_race;
    m_input.useDevice(device);
    m_input.ignorePushedSticks();
    if (m_mod_pages) {
        m_mod_pages->open(is_in_race);
    }
    openTab(TAB_GAMEPLAY);
}

void SettingsMenu::close() {
    const bool was_open = m_open;
    if (m_open) {
        SDL_QuitSubSystem(SDL_INIT_AUDIO);
    }
    endTyping();
    m_open = false;
    if (was_open && m_mod_pages) {
        m_mod_pages->close();
    }
    m_listening = Listening::NOTHING;
    m_dragging_volume = false;
    m_dragging_scroll_bar = false;
}

void SettingsMenu::save() {
    putPlayersInto(m_settings, m_choices);
    if (!saveSettings(m_settings_path, m_settings)) {
        m_message = langText("settings.not_saved");
    }
}

// ---- What is in each section ----

std::vector<MenuRow> SettingsMenu::rowsOf(SettingsTab tab) {
    switch (tab) {
    case TAB_GAMEPLAY:
        return gameplayRows();
    case TAB_GRAPHICS:
        return graphicsRows();
    case TAB_BUGS:
        return bugRows();
    case TAB_AUDIO:
        return audioRows();
    default:
        return {};
    }
}

std::vector<MenuRow> SettingsMenu::importerRows() {
    return m_import_pages ? m_import_pages->rows() : std::vector<MenuRow>{headingRow("import.heading"), {RowKind::UNUSABLE, langText("import.not_here"), "", langText("import.not_here.help"), {}}};
}

std::string SettingsMenu::openPage(const char* address) const {
    return m_open_page(address) ? "" : langText("page.failed", {{"address", address}});
}

MenuRow SettingsMenu::folderRow(const char* label_key, const char* folder, const char* help_key) {
    return {RowKind::ACTION, langText(label_key), "", langText(help_key), [this, folder](int) {
                const std::u8string path = (m_ui->folder() / folder).u8string();
                if (!SDL_OpenURL(std::string(path.begin(), path.end()).c_str())) {
                    m_message = langText("settings.dev.folder.failed");
                }
            }};
}

// What only those need who make mods, or look for a mistake.
std::vector<MenuRow> SettingsMenu::devRows() {
    std::vector<MenuRow> rows = {
        headingRow("settings.dev.editors_heading"),
        onOffRow("main.world_editor", m_settings.shows_world_editor, "settings.dev.world_editor.help"),
        onOffRow("main.animation_maker", m_settings.shows_animation_maker, "settings.dev.animation_maker.help"),
        onOffRow("main.object_editor", m_settings.shows_object_editor, "settings.dev.object_editor.help"),
#if OR64_DEV_TOOLS
        onOffRow("launcher.viewer", m_settings.shows_viewer, "settings.dev.viewer.help"),
#endif
        headingRow("settings.dev.race_heading"),
        onOffRow("settings.dev.debug_panel", m_settings.has_debug_panel, "settings.dev.debug_panel.help"),
        onOffRow("settings.dev.lights_key", m_settings.has_lights_key, "settings.dev.lights_key.help"),
    };
    if (m_ui != nullptr) {
        const bool can_read = !m_is_in_race && !m_ui->isInRace();
        rows.push_back(headingRow("settings.dev.mods_heading"));
        rows.push_back({can_read ? RowKind::ACTION : RowKind::UNUSABLE, langText("settings.dev.read_mods"), "",
                        langText(can_read ? "settings.dev.read_mods.help" : "settings.mods.not_in_race"), [this](int) {
                            m_ui->takeNewMods();
                            m_message = langText("settings.dev.read_mods.done");
                        }});
        rows.push_back(folderRow("settings.dev.mods_folder", "mods"));
        rows.push_back(folderRow("settings.dev.logs_folder", "logs"));
    }
    return rows;
}

std::vector<MenuRow> SettingsMenu::rows() {
    switch (m_tab) {
    case TAB_CONTROLS:
        return playerRows();
    case TAB_ONLINE:
        return onlineRows();
    case TAB_MODS:
        return m_mod_pages ? m_mod_pages->rows() : std::vector<MenuRow>();
    case TAB_IMPORTERS:
        return importerRows();
    case TAB_DEV:
        return devRows();
    default:
        return rowsOf(static_cast<SettingsTab>(m_tab));
    }
}

MenuRow SettingsMenu::headingRow(const char* label_key) const { return {RowKind::HEADING, langText(label_key), "", "", {}}; }

MenuRow SettingsMenu::onOffRow(const char* label_key, bool is_on, const char* help_key, std::function<void(bool is_on)> set) {
    MenuRow row = {RowKind::CHOICE, langText(label_key), onOff(is_on), langText(help_key), [is_on, set = std::move(set)](int) { set(!is_on); }};
    row.choices = {onOff(false), onOff(true)};
    row.chosen = is_on ? 1 : 0;
    return row;
}

MenuRow SettingsMenu::onOffRow(const char* label_key, bool& setting, const char* help_key) {
    return onOffRow(label_key, setting, help_key, [&setting](bool is_on) { setting = is_on; });
}

MenuRow SettingsMenu::choiceRow(const char* label_key, int& setting, const std::vector<Choice>& choices, const char* help_key) {
    const int count = static_cast<int>(choices.size());
    MenuRow row = {RowKind::CHOICE, langText(label_key), "", langText(help_key), {}};
    for (int i = 0; i < count; i++) {
        row.choices.push_back(choices[i].label);
        if (choices[i].value == setting) {
            row.chosen = i;
        }
    }
    row.value = row.choices[row.chosen];
    row.change = [&setting, choices, current = row.chosen, count](int direction) {
        setting = choices[(current + direction + count) % count].value;
    };
    return row;
}

std::vector<MenuRow> SettingsMenu::gameplayRows() {
    std::vector<Choice> slot_counts;
    for (int count = 1; count <= SAVE_SLOTS_MAX; count++) {
        slot_counts.push_back({count, std::to_string(count)});
    }
    return {
        headingRow("settings.gameplay.start_heading"),
        onOffRow("settings.gameplay.open_launcher", m_settings.open_launcher, "settings.gameplay.open_launcher.help"),
        onOffRow("settings.gameplay.skip_intro", m_settings.skip_intro, "settings.gameplay.skip_intro.help"),
        headingRow("settings.gameplay.game_heading"),
        choiceRow("settings.gameplay.hud", m_settings.hud,
                  {{0, langText("settings.gameplay.hud.n64")}, {1, langText("settings.gameplay.hud.plain")}}, "settings.gameplay.hud.help"),
        choiceRow("settings.gameplay.save_slots", m_settings.save_slots, slot_counts, "settings.gameplay.save_slots.help"),
        onOffRow("settings.gameplay.background_input", m_settings.background_input, "settings.gameplay.background_input.help"),
        headingRow("settings.gameplay.program_heading"),
        languageRow(),
        onOffRow("settings.gameplay.updates", m_settings.check_updates, "settings.gameplay.updates.help"),
        {RowKind::ACTION, langText("settings.gameplay.discord"), "", langText("settings.gameplay.discord.help"),
         [this](int) { m_message = openPage(DISCORD_INVITE); }},
        HAS_DISCORD_APP ? onOffRow("settings.gameplay.discord_presence", m_settings.discord_presence, "settings.gameplay.discord_presence.help")
                        : MenuRow{RowKind::UNUSABLE, langText("settings.gameplay.discord_presence"), onOff(false),
                                  langText("settings.gameplay.discord_presence.no_app"), {}},
        {RowKind::ACTION, langText("settings.gameplay.quit"), "", langText("settings.gameplay.quit.help"),
         [this](int) { m_wants_quit = true; }},
    };
}

MenuRow SettingsMenu::textRow(const std::string& label, const std::string& value, bool is_number, const char* help_key,
                              std::function<void(const std::string& text)> set) {
    MenuRow row = {RowKind::TEXT, label, value, langText(help_key), [this, value](int) { startTyping(value); }};
    row.set_text = [is_number, set = std::move(set)](const std::string& text) {
        std::string clean = text;
        if (is_number) {
            std::erase_if(clean, [](char letter) { return letter < '0' || letter > '9'; });
        }
        set(clean);
    };
    return row;
}

std::vector<MenuRow> SettingsMenu::onlineRows() {
    std::vector<MenuRow> rows = {headingRow("settings.online.names_heading")};
    for (int player = 0; player < m_choices.player_count; player++) {
        const auto number = static_cast<std::size_t>(player);
        rows.push_back(textRow(m_choices.player_count == 1 ? langText("race.name") : playerName(player), m_settings.player_names[number], false, "race.name.help",
                               [this, number](const std::string& text) { m_settings.player_names[number] = m_choices.players[number].name = text; }));
    }
    rows.push_back(headingRow("settings.online.network_heading"));
    rows.push_back(textRow(langText("race.port"), std::to_string(m_settings.host_port), true, "race.port.help",
                           [this](const std::string& text) {
                               // While one types, it may be empty or too large: then the last good one stays.
                               const int port = SDL_atoi(text.c_str());
                               m_settings.host_port = port >= 1 && port <= 65535 ? port : m_settings.host_port;
                           }));
    MenuRow open_to = onOffRow("race.open_to", m_settings.host_for_network, m_settings.host_for_network ? "race.open_to.network.help" : "race.open_to.this_pc.help");
    open_to.choices = {langText("race.open_to.this_pc"), langText("race.open_to.network")};
    open_to.value = open_to.choices[static_cast<std::size_t>(open_to.chosen)];
    rows.push_back(std::move(open_to));
    rows.push_back(onOffRow("settings.online.mod_downloads", m_settings.allow_mod_downloads, "settings.online.mod_downloads.help"));
    return rows;
}

// Every file in lang/ is a choice. With English alone there is nothing to choose.
MenuRow SettingsMenu::languageRow() {
    const std::vector<Language> all = languages();
    const int count = static_cast<int>(all.size());
    int current = 0;
    for (int i = 0; i < count; i++) {
        if (all[i].code == currentLanguage()) {
            current = i;
        }
    }
    const std::string label = langText("settings.gameplay.language");
    if (count == 1) {
        return {RowKind::UNUSABLE, label, all[0].name, langText("settings.gameplay.language.only_one"), {}};
    }
    const auto change = [this, all, current, count](int direction) {
        m_settings.language = all[(current + direction + count) % count].code;
        useLanguage(m_settings.language);
    };
    MenuRow row = {RowKind::CHOICE, label, all[current].name, langText("settings.gameplay.language.help"), change};
    for (const Language& language : all) {
        row.choices.push_back(language.name);
    }
    row.chosen = current;
    return row;
}

std::vector<MenuRow> SettingsMenu::graphicsRows() {
    MenuRow mode = onOffRow("settings.graphics.window_mode", m_settings.fullscreen, "settings.graphics.window_mode.help",
                            [this](bool is_fullscreen) { setFullscreen(is_fullscreen); });
    mode.choices = {langText("settings.graphics.window_mode.window"), langText("settings.graphics.window_mode.fullscreen")};
    mode.value = mode.choices[mode.chosen];
    MenuRow clouds = onOffRow("settings.graphics.clouds", m_settings.has_new_clouds, "settings.graphics.clouds.help");
    clouds.choices = {langText("settings.graphics.style.original"), langText("settings.graphics.style.new")};
    clouds.value = clouds.choices[clouds.chosen];
    MenuRow sky_turns = onOffRow("settings.graphics.sky_turns", m_settings.sky_turns, "settings.graphics.sky_turns.help");
    sky_turns.choices = {langText("settings.graphics.sky_turns.still"), langText("settings.graphics.sky_turns.camera")};
    sky_turns.value = sky_turns.choices[sky_turns.chosen];
    return {
        headingRow("settings.graphics.window_heading"),
        windowSizeRow(),
        std::move(mode),
        onOffRow("settings.graphics.vsync", m_settings.vsync, "settings.graphics.vsync.help", [this](bool is_on) { setVsync(is_on); }),
        onOffRow("settings.graphics.frame_rate", m_settings.show_frame_rate, "settings.graphics.frame_rate.help"),
        headingRow("settings.graphics.picture_heading"),
        choiceRow("settings.graphics.style", m_settings.graphics_style,
                  {{static_cast<int>(GraphicsStyle::ORIGINAL), langText("settings.graphics.style.original")},
                   {static_cast<int>(GraphicsStyle::NEW), langText("settings.graphics.style.new")}},
                  "settings.graphics.style.help"),
        std::move(clouds),
        std::move(sky_turns),
        choiceRow("settings.graphics.resolution", m_settings.internal_resolution,
                  {{0, langText("settings.graphics.resolution.window")},
                   {1, langText("settings.graphics.resolution.original")},
                   {2, "2x"},
                   {3, "3x"},
                   {4, "4x"},
                   {6, "6x"},
                   {8, "8x"}},
                  "settings.graphics.resolution.help"),
        choiceRow("settings.graphics.anti_aliasing", m_settings.anti_aliasing,
                  {{0, onOff(false)}, {2, "2x"}, {4, "4x"}, {8, "8x"}}, "settings.graphics.anti_aliasing.help"),
        choiceRow("settings.graphics.aspect_ratio", m_settings.aspect_ratio,
                  {{ASPECT_ORIGINAL, langText("settings.graphics.aspect_ratio.original")},
                   {ASPECT_16_9, langText("settings.graphics.aspect_ratio.16_9")},
                   {ASPECT_21_9, langText("settings.graphics.aspect_ratio.21_9")},
                   {ASPECT_32_9, langText("settings.graphics.aspect_ratio.32_9")},
                   {ASPECT_WINDOW, langText("settings.graphics.aspect_ratio.fill")}},
                  "settings.graphics.aspect_ratio.help"),
        choiceRow("settings.graphics.texture_filter", m_settings.texture_filter,
                  {{0, langText("settings.graphics.texture_filter.original")},
                   {1, langText("settings.graphics.texture_filter.smooth")},
                   {2, langText("settings.graphics.texture_filter.sharp")}},
                  "settings.graphics.texture_filter.help"),
        headingRow("settings.graphics.light_heading"),
        onOffRow("settings.graphics.sunlight", m_settings.has_sunlight, "settings.graphics.sunlight.help"),
        onOffRow("settings.graphics.shadows", m_settings.has_shadows, "settings.graphics.shadows.help"),
        onOffRow("settings.graphics.halos", m_settings.has_halos, "settings.graphics.halos.help"),
        headingRow("settings.graphics.game_heading"),
        choiceRow("settings.graphics.draw_distance", m_settings.draw_distance,
                  {{0, langText("settings.graphics.draw_distance.original")},
                   {1, langText("settings.graphics.draw_distance.further")},
                   {2, langText("settings.graphics.draw_distance.no_limit")}},
                  "settings.graphics.draw_distance.help"),
        onOffRow("settings.graphics.always_show_cars", m_settings.always_show_cars, "settings.graphics.always_show_cars.help"),
        choiceRow("settings.graphics.detail", m_settings.detail_distance,
                  {{0, langText("settings.graphics.detail.original")},
                   {1, langText("settings.graphics.detail.far")},
                   {2, langText("settings.graphics.detail.farthest")}},
                  "settings.graphics.detail.help"),
    };
}

// Another size than the ones listed is what you get by dragging the window's edge.
MenuRow SettingsMenu::windowSizeRow() {
    int width = 0;
    int height = 0;
    SDL_GetWindowSize(m_window, &width, &height);
    if (m_settings.fullscreen) {
        return {RowKind::UNUSABLE, langText("settings.graphics.window_size"),
                sizeLabel(m_settings.window_width, m_settings.window_height),
                langText("settings.graphics.window_size.fullscreen"), {}};
    }
    return {RowKind::CHOICE, langText("settings.graphics.window_size"), sizeLabel(width, height),
            langText("settings.graphics.window_size.help"),
            [this, width, height](int direction) {
                SDL_Rect screen = {};
                SDL_GetDisplayUsableBounds(SDL_GetDisplayForWindow(m_window), &screen);
                std::vector<SDL_Point> sizes;
                int next = 0;  // the first one that is larger
                bool listed = false;
                for (const SDL_Point& size : WINDOW_SIZES) {
                    if (size.x > screen.w || size.y > screen.h) {
                        continue;
                    }
                    if (size.x < width || (size.x == width && size.y <= height)) {
                        next++;
                        listed = size.x == width && size.y == height;
                    }
                    sizes.push_back(size);
                }
                if (sizes.empty()) {
                    return;
                }
                const int count = static_cast<int>(sizes.size());
                const int previous = next - (listed ? 2 : 1);
                const SDL_Point size = sizes[((direction > 0 ? next : previous) + count) % count];
                m_settings.window_width = size.x;
                m_settings.window_height = size.y;
                applyWindowSize();
            }};
}

// The same device row as on the race's page.
MenuRow SettingsMenu::deviceRow() {
    MenuRow row = {RowKind::CHOICE, langText("settings.controls.device"), "", "", {}};
    for (int device = 0; device < DEVICE_COUNT; device++) {
        row.choices.push_back(deviceLabel(device));
    }
    int& device = m_choices.players[static_cast<std::size_t>(m_player)].device;
    row.chosen = device;
    row.value = row.choices[device];
    row.change = [&device](int direction) { device = (device + direction + DEVICE_COUNT) % DEVICE_COUNT; };
    const std::vector<SDL_JoystickID> gamepads = connectedGamepads();
    const PlayerDevices devices = devicesOf(m_player);
    row.help = devices.hasNone() ? langText("race.device.none")
                                 : langText("settings.controls.device.help", {{"devices", devicesText(devices, gamepads)}});
    return row;
}

MenuRow SettingsMenu::controlRow(int input, const PlayerDevices& devices) {
    const PlayerControls& own = shownControls();
    MenuRow row = {RowKind::CONTROL, inputLabel(input), keyLabel(own.keys[input]), langText("settings.controls.help"),
                   [this](int) { m_listening = Listening::INPUT; }};
    row.right = padLabel(padsInUse(own)[input]);
    row.input = input;
    for (int other = 0; other < MAX_SCREEN_PLAYERS; other++) {
        const SDL_Scancode key = m_settings.controls.players[other].keys[input];
        if (other != m_player && devices.keys[other] && key != SDL_SCANCODE_UNKNOWN) {
            row.help += " " + langText("settings.controls.also", {{"key", keyLabel(key)}});
        }
    }
    return row;
}

std::vector<MenuRow> SettingsMenu::playerRows() {
    const auto reset = [this](int) {
        const bool has_all = resetControls(m_settings.controls, m_player, true);
        m_message = langText(has_all ? "settings.controls.reset.done" : "settings.controls.reset.some_taken");
    };
    MenuRow rumble = choiceRow("settings.controls.rumble", shownControls().rumble,
                               {{RUMBLE_OFF, onOff(false)},
                                {RUMBLE_LIGHT, langText("settings.controls.rumble.light")},
                                {RUMBLE_MEDIUM, langText("settings.controls.rumble.medium")},
                                {RUMBLE_FULL, langText("settings.controls.rumble.full")}},
                               "settings.controls.rumble.help");
    rumble.change = [this, choose = rumble.change](int direction) {
        choose(direction);
        buzz();
    };
    MenuRow right_stick = choiceRow("settings.controls.right_stick", shownControls().right_stick,
                                    {{RIGHT_STICK_FIGHTS, langText("settings.controls.right_stick.fights")},
                                     {RIGHT_STICK_CAMERA, langText("settings.controls.right_stick.camera")},
                                     {RIGHT_STICK_CAMERA_FLIPPED, langText("settings.controls.right_stick.flipped")}},
                                    "settings.controls.right_stick.help");
    MenuRow mouse_look = onOffRow("settings.controls.mouse_look", shownControls().has_mouse_look, "settings.controls.mouse_look.help");
    std::vector<MenuRow> rows = {
        headingRow("settings.controls.setup"),
        deviceRow(),
        {RowKind::ACTION, langText("settings.controls.find_device"),
         m_listening == Listening::DEVICE ? langText("settings.controls.press") : "", langText("settings.controls.find_device.help"),
         [this](int) { m_listening = Listening::DEVICE; }},
        std::move(rumble),
        std::move(right_stick),
        std::move(mouse_look),
    };
    const PlayerDevices devices = devicesOf(m_player);
    for (const InputGroup& group : INPUT_GROUPS) {
        rows.push_back(headingRow(group.heading_key));
        for (const N64Input input : group.inputs) {
            rows.push_back(controlRow(input, devices));
        }
    }
    rows.push_back({RowKind::ACTION, langText("settings.controls.reset"), "", langText("settings.controls.reset.help"), reset});
    return rows;
}

// One for each line of game/original_bugs.inc, under the headings of their groups.
std::vector<MenuRow> SettingsMenu::bugRows() {
    const auto change_all = [this](bool is_on, const char* message_key) {
        for (const OriginalBugInfo& info : ORIGINAL_BUGS) {
            m_settings.bugs.set(info.bug, is_on);
        }
        m_message = langText(message_key);
    };
    std::vector<MenuRow> rows = {
        headingRow("settings.bugs.all_heading"),
        {RowKind::ACTION, langText("settings.bugs.all_on"), "", langText("settings.bugs.all_on.help"),
         [change_all](int) { change_all(true, "settings.bugs.all_on.done"); }},
        {RowKind::ACTION, langText("settings.bugs.all_off"), "", langText("settings.bugs.all_off.help"),
         [change_all](int) { change_all(false, "settings.bugs.all_off.done"); }},
    };
    for (int group = 0; group < BUG_GROUP_COUNT; group++) {
        rows.push_back(headingRow(BUG_GROUP_KEYS[group]));
        for (const OriginalBugInfo& info : ORIGINAL_BUGS) {
            if (static_cast<int>(info.group) != group) {
                continue;
            }
            const std::string key = "bugs." + settingName(info.bug);
            MenuRow row = onOffRow(key.c_str(), m_settings.bugs.has(info.bug), (key + ".help").c_str(),
                                   [this, bug = info.bug](bool is_on) { m_settings.bugs.set(bug, is_on); });
            if (info.scope == BugScope::IN_RACE) {
                row.help += " " + langText("settings.bugs.host.help");
                row.note = langText("settings.bugs.host");
            }
            rows.push_back(std::move(row));
        }
    }
    return rows;
}

std::vector<MenuRow> SettingsMenu::audioRows() {
    std::vector<MenuRow> rows = {
        headingRow("settings.audio.heading"),
        volumeRow("settings.audio.volume", m_settings.volume, "settings.audio.volume.help"),
        speakersRow(),
        choiceRow("settings.audio.setup", m_settings.speaker_setup,
                  {{static_cast<int>(SpeakerSetup::AUTO), langText("settings.audio.setup.auto")},
                   {static_cast<int>(SpeakerSetup::STEREO), langText("settings.audio.setup.stereo")},
                   {static_cast<int>(SpeakerSetup::HEADPHONES), langText("settings.audio.setup.headphones")},
                   {static_cast<int>(SpeakerSetup::SURROUND_5_1), langText("settings.audio.setup.5_1")},
                   {static_cast<int>(SpeakerSetup::SURROUND_7_1), langText("settings.audio.setup.7_1")}},
                  "settings.audio.setup.help"),
        onOffRow("settings.audio.background_sound", m_settings.background_sound, "settings.audio.background_sound.help"),
        headingRow("settings.audio.music_heading"),
        volumeRow("settings.audio.music_race", m_settings.music_volume_race, "settings.audio.music_race.help"),
        volumeRow("settings.audio.music_menu", m_settings.music_volume_menu, "settings.audio.music_menu.help"),
        choiceRow("settings.audio.songs", m_settings.songs,
                  {{static_cast<int>(SongChoice::GAME), langText("settings.audio.songs.game")},
                   {static_cast<int>(SongChoice::BOTH), langText("settings.audio.songs.both")},
                   {static_cast<int>(SongChoice::OWN), langText("settings.audio.songs.own")}},
                  "settings.audio.songs.help"),
    };
    if (m_music_player.title) {
        const std::string title = m_music_player.title();
        rows.push_back({RowKind::CHOICE, langText("settings.audio.now_playing"), title.empty() ? langText("settings.audio.now_playing.none") : title, langText("settings.audio.now_playing.help"),
                        [this](int direction) { m_music_player.skip(direction); }});
    }
    if (m_ui != nullptr) {
        rows.push_back(folderRow("settings.audio.music_folder", "music", "settings.audio.music_folder.help"));
    }
    rows.insert(rows.end(), {
        headingRow("settings.audio.effects_heading"),
        onOffRow("settings.audio.other_engines", m_settings.other_engines, "settings.audio.other_engines.help"),
        onOffRow("settings.audio.variety", m_settings.vary_sounds, "settings.audio.variety.help"),
    });
    return rows;
}

MenuRow SettingsMenu::volumeRow(const char* label_key, int& setting, const char* help_key) {
    MenuRow row = {RowKind::VOLUME, langText(label_key), "", langText(help_key), [&setting](int direction) { setting = std::clamp(setting + direction, 0, VOLUME_MAX); }};
    row.level = setting;
    row.set_level = [&setting](int level) { setting = level; };
    return row;
}

std::optional<MusicLevel> SettingsMenu::musicToHear(MusicLevel here) {
    if (!m_open || m_tab != TAB_AUDIO) {
        return std::nullopt;
    }
    const std::vector<MenuRow> shown = audioRows();
    const auto isSelected = [&](const char* label_key) { return m_row != ON_TABS && m_row == ::findRow(shown, langText(label_key)); };
    return isSelected("settings.audio.music_race") ? MusicLevel::RACE : isSelected("settings.audio.music_menu") ? MusicLevel::MENU : here;
}

MenuRow SettingsMenu::speakersRow() {
    std::vector<std::string> names = speakerNames();
    names.insert(names.begin(), "");
    int current = 0;  // also when the chosen ones are unplugged
    const int count = static_cast<int>(names.size());
    for (int i = 0; i < count; i++) {
        if (names[i] == m_settings.speakers) {
            current = i;
        }
    }
    const std::string value = current == 0 ? langText("settings.audio.speakers.default") : names[current];
    const auto change = [this, names, current, count](int direction) {
        m_settings.speakers = names[(current + direction + count) % count];
    };
    return {RowKind::CHOICE, langText("settings.audio.speakers"), value, langText("settings.audio.speakers.help"),
            change};
}

// ---- What the settings do right away ----

void SettingsMenu::setFullscreen(bool fullscreen) {
    if (SDL_SetWindowFullscreen(m_window, fullscreen)) {
        m_settings.fullscreen = fullscreen;
    } else {
        m_message = langText("settings.graphics.window_mode.failed");
    }
}

void SettingsMenu::toggleFullscreen() {
    setFullscreen(!m_settings.fullscreen);
    save();
}

void SettingsMenu::setVsync(bool vsync) {
    if (m_place.setVsync(vsync)) {
        m_settings.vsync = vsync;
    } else {
        m_message = langText("settings.graphics.vsync.failed");
    }
}

void SettingsMenu::applyWindowSize() {
    SDL_Rect screen = {};
    if (!SDL_GetDisplayUsableBounds(SDL_GetDisplayForWindow(m_window), &screen) ||
        m_settings.window_width > screen.w || m_settings.window_height > screen.h) {
        return;  // e.g. moved to a smaller screen: keep the window as it is
    }
    SDL_RestoreWindow(m_window);
    SDL_SetWindowSize(m_window, m_settings.window_width, m_settings.window_height);
    SDL_SetWindowPosition(m_window, SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED);
}

void SettingsMenu::applyBackgroundInput() {
    SDL_SetHint(SDL_HINT_JOYSTICK_ALLOW_BACKGROUND_EVENTS, m_settings.background_input ? "1" : "0");
}

void SettingsMenu::buzz() {
    std::vector<SDL_JoystickID> gamepads = devicesOf(m_player).gamepads;
    if (std::ranges::find(gamepads, m_input.deviceInUse()) != gamepads.end()) {
        gamepads = {m_input.deviceInUse()};
    }
    const Uint16 strength = rumbleStrength(shownControls().rumble);
    for (const SDL_JoystickID gamepad : gamepads) {
        SDL_RumbleGamepad(SDL_GetGamepadFromID(gamepad), strength, strength, RUMBLE_MS);
    }
}

// ---- Players ----

PlayerDevices SettingsMenu::devicesOf(int player) const {
    return assignDevices(m_choices, m_settings.controls, connectedGamepads())[static_cast<std::size_t>(player)];
}

std::string SettingsMenu::playerName(int player) const { return langText("race.player", {{"n", std::to_string(player + 1)}}); }

void SettingsMenu::selectPlayers(bool adds) {
    m_row = ON_PLAYERS;
    m_adds_player = adds;
    m_scroll = 0;
    m_pointed_choice = -1;
}

void SettingsMenu::showPlayer(int player) {
    m_player = player;
    m_pointed = Pointed::NOTHING;
    m_column = m_input.deviceInUse() == KEYS_AND_MOUSE ? COLUMN_KEY : COLUMN_GAMEPAD;
    m_message.clear();
    selectPlayers();
}

PlayerTabs::Spot SettingsMenu::litPlayerSpot() const {
    using Part = PlayerTabs::Part;
    switch (m_pointed) {
    case Pointed::PLAYER: return {Part::TAB, m_pointed_number};
    case Pointed::CROSS: return {Part::CROSS, m_pointed_number};
    case Pointed::ADD: return {Part::ADD};
    case Pointed::NOTHING: return !isOnPlayers() ? PlayerTabs::Spot{} : m_adds_player ? PlayerTabs::Spot{Part::ADD} : PlayerTabs::Spot{Part::TAB, m_player};
    default: return {};
    }
}

void SettingsMenu::addPlayer() {
    if (m_choices.is_count_fixed) {
        m_message = langText("settings.controls.players_fixed");
        return;
    }
    m_choices.player_count++;
    showPlayer(m_choices.player_count - 1);
    m_message = m_is_in_race ? langText("settings.controls.next_race") : "";
    save();
}

void SettingsMenu::removePlayer(int player) {
    if (m_choices.is_count_fixed) {
        m_message = langText("settings.controls.players_fixed");
        return;
    }
    ::removePlayer(m_choices, m_settings.controls, player);
    for (std::size_t i = 0; i < m_choices.players.size(); i++) {
        m_settings.player_names[i] = m_choices.players[i].name;
    }
    showPlayer(std::min(m_player > player ? m_player - 1 : m_player, m_choices.player_count - 1));
    m_message = m_is_in_race ? langText("settings.controls.next_race") : "";
    save();
}

// ---- Moving around ----

void SettingsMenu::openTab(int tab) {
    m_tab = (tab + TAB_COUNT) % TAB_COUNT;
    m_player = 0;
    m_pointed = Pointed::NOTHING;
    m_row_left = ON_TABS;
    m_scroll = 0;
    m_message.clear();
    enterRows();
}

void SettingsMenu::enterRows() {
    m_row = m_row_left != ON_TABS ? m_row_left : m_tab == TAB_CONTROLS ? ON_PLAYERS : firstRow(rows());
    m_pointed_choice = -1;
    m_adds_player = false;
    if (m_row >= 0) {
        scrollTo(m_row);
    }
}

void SettingsMenu::leaveRows() {
    if (m_row != ON_TABS) {
        m_row_left = m_row;
    }
    m_row = ON_TABS;
}

// Up from the first row are the sections, on Controls the players before them, and down from the last one is the first again.
void SettingsMenu::moveRow(int direction) {
    m_message.clear();
    m_pointed_choice = -1;
    if (isOnPlayers() && direction < 0) {
        leaveRows();
        return;
    }
    const std::vector<MenuRow> all_rows = rows();
    const int count = static_cast<int>(all_rows.size());
    int next = isOnPlayers() ? firstRow(all_rows) : m_row + direction;
    while (next >= 0 && next < count && !canBeSelected(all_rows[next])) {
        next += direction;
    }
    if (next < 0) {
        m_tab == TAB_CONTROLS ? selectPlayers() : leaveRows();
        m_scroll = 0;
        return;
    }
    m_row = next < count ? next : firstRow(all_rows);
    scrollTo(m_row);
}

bool SettingsMenu::isShown(int row) const { return row >= m_scroll && row < m_scroll + rowsShown(); }

int SettingsMenu::scrollEnd() { return std::max(static_cast<int>(rows().size()) - rowsShown(), 0); }

// With the row before it, which can be the group's heading.
void SettingsMenu::scrollTo(int row) {
    m_scroll = std::clamp(m_scroll, row - rowsShown() + 1, std::max(row - 1, 0));
    m_scroll = std::clamp(m_scroll, 0, scrollEnd());
}

void SettingsMenu::scroll(int rows) {
    m_scroll = std::clamp(m_scroll + rows, 0, scrollEnd());
}

void SettingsMenu::scrollWithMouse(SDL_FPoint mouse) {
    const SDL_FRect bar = scrollBarRect();
    const int shown = rowsShown();
    const float part = (mouse.y - bar.y) / bar.h * static_cast<float>(scrollEnd() + shown) - static_cast<float>(shown) / 2.0f;
    m_scroll = std::clamp(static_cast<int>(std::lround(part)), 0, scrollEnd());
}

void SettingsMenu::change(const MenuRow& row, int direction) {
    m_message.clear();
    row.change(direction);
    if (m_tab == TAB_MODS && m_mod_pages) {
        if (row.kind == RowKind::CONTROL) {
            m_listening = Listening::INPUT;
        } else if (row.kind == RowKind::TEXT) {
            startTyping(row.value);
        }
        afterModPage();
    }
    applyBackgroundInput();
    save();
}

void SettingsMenu::confirm() {
    if (m_row == ON_TABS) {
        enterRows();
    } else if (isOnPlayers()) {
        m_adds_player ? addPlayer() : moveRow(1);
    } else if (const MenuRow row = rows()[m_row]; row.use) {
        row.use();
        afterModPage();
    } else if (row.change) {
        change(row, 1);
    }
}

void SettingsMenu::moveAcross(int direction, bool repeat) {
    if (m_row == ON_TABS) {
        if (direction > 0) {
            enterRows();
        }
        return;
    }
    if (isOnPlayers()) {
        const int count = m_choices.player_count;
        const int next = std::clamp((m_adds_player ? count : m_player) + direction, 0, m_player_tabs.canAdd() ? count : count - 1);
        next == count ? selectPlayers(true) : showPlayer(next);
        return;
    }
    const MenuRow row = rows()[m_row];
    if (row.kind == RowKind::CONTROL) {
        m_column = std::clamp(m_column + direction, 0, COLUMN_COUNT - 1);
    } else if (row.kind == RowKind::VOLUME || (row.kind == RowKind::CHOICE && (!repeat || row.repeats))) {
        change(row, direction);
    }
}

void SettingsMenu::goBack() {
    m_message.clear();
    if (isListening()) {
        endTyping();
        m_listening = Listening::NOTHING;
    } else if (m_tab == TAB_CONTROLS && m_row >= 0) {
        showPlayer(m_player);  // to his tab
    } else if (m_tab == TAB_MODS && m_mod_pages && m_mod_pages->goBack()) {
        afterModPage();
    } else {
        close();
    }
}

// What it did may have opened another of its pages.
void SettingsMenu::afterModPage() {
    m_message = m_mod_pages->takeMessage();
    if (const int row = m_mod_pages->takeRowToSelect(); row >= 0) {
        m_row = row;
        m_scroll = 0;
        m_pointed = Pointed::NOTHING;
        m_pointed_choice = -1;
        m_column = m_input.deviceInUse() == KEYS_AND_MOUSE ? COLUMN_KEY : COLUMN_GAMEPAD;
        scrollTo(m_row);
    }
}

// What a click does there.
void SettingsMenu::usePointed() {
    switch (m_pointed) {
    case Pointed::TAB:
        openTab(m_pointed_number);
        m_pointed = Pointed::TAB;  // the mouse is still there
        break;
    case Pointed::CLOSE: close(); break;
    case Pointed::BACK: goBack(); break;
    case Pointed::PLAYER: showPlayer(m_pointed_number); break;
    case Pointed::CROSS: removePlayer(m_pointed_number); break;
    case Pointed::ADD: addPlayer(); break;
    default: break;
    }
}

// Keyboard and gamepad go on from what the mouse is on. If that isn't among the sections, the first press only shows again
// what is selected. Returns whether that was all.
bool SettingsMenu::goOnFromMouse(const MenuPress& press) {
    const bool is_confirm = press.action == MenuAction::CONFIRM;
    const bool is_arrow = press.action == MenuAction::UP || press.action == MenuAction::DOWN || press.action == MenuAction::LEFT || press.action == MenuAction::RIGHT;
    if (isSelectedLit() || (!is_confirm && !is_arrow)) {
        return false;
    }
    if (m_pointed == Pointed::TAB) {
        m_pointed = Pointed::NOTHING;
        if (m_pointed_number != m_tab) {
            openTab(m_pointed_number);
        }
        leaveRows();
        return false;
    }
    const bool is_button = m_pointed == Pointed::CLOSE || m_pointed == Pointed::BACK || m_pointed == Pointed::PLAYER || m_pointed == Pointed::CROSS || m_pointed == Pointed::ADD;
    if (is_confirm && is_button) {
        if (!press.repeat) {
            usePointed();
        }
        return true;
    }
    m_pointed = Pointed::NOTHING;
    if (m_row >= 0) {
        scrollTo(m_row);
    }
    return true;
}

// ---- Waiting for a key, button, device or text ----

void SettingsMenu::setTyped(std::string text) {
    const auto most_letters = static_cast<std::size_t>(rows()[m_row].most_letters);
    std::erase_if(text, [](char letter) { return static_cast<unsigned char>(letter) < ' '; });
    while (SDL_utf8strlen(text.c_str()) > most_letters) {
        removeLastLetter(text);
    }
    m_typed = std::move(text);
    rows()[m_row].set_text(m_typed);
}

void SettingsMenu::startTyping(const std::string& text) {
    m_listening = Listening::TEXT;
    m_typed = text;
    SDL_StartTextInput(m_window);
}

void SettingsMenu::endTyping() {
    if (m_listening == Listening::TEXT) {
        m_listening = Listening::NOTHING;
        SDL_StopTextInput(m_window);
        save();
    }
}

// Whatever isn't for the text ends it, and then does what it always does.
bool SettingsMenu::type(const SDL_Event& event) {
    switch (event.type) {
    case SDL_EVENT_TEXT_INPUT: setTyped(m_typed + event.text.text); return true;
    case SDL_EVENT_KEY_DOWN:
        if (event.key.key == SDLK_BACKSPACE) {
            std::string text = m_typed;
            removeLastLetter(text);
            setTyped(std::move(text));
            return true;
        }
        if (event.key.key == SDLK_V && (event.key.mod & SDL_KMOD_CTRL) != 0) {
            char* const pasted = SDL_GetClipboardText();
            setTyped(m_typed + pasted);
            SDL_free(pasted);
            return true;
        }
        if (event.key.key == SDLK_RETURN || event.key.key == SDLK_KP_ENTER || event.key.key == SDLK_ESCAPE) {
            endTyping();
            return true;
        }
        if (event.key.key != SDLK_UP && event.key.key != SDLK_DOWN && !opensSettings(event)) {
            return true;  // a letter: it comes as text, too
        }
        endTyping();
        return false;
    case SDL_EVENT_MOUSE_BUTTON_DOWN:
        endTyping();
        return event.button.button == SDL_BUTTON_RIGHT;
    case SDL_EVENT_GAMEPAD_BUTTON_DOWN: endTyping(); return true;
    case SDL_EVENT_MOUSE_MOTION:
    case SDL_EVENT_MOUSE_WHEEL: return true;
    default: return false;
    }
}

// Whether the event was used up.
bool SettingsMenu::listen(const SDL_Event& event) {
    if (m_listening == Listening::TEXT) {
        return type(event);
    }
    switch (event.type) {
    case SDL_EVENT_KEY_DOWN:
        if (event.key.repeat) {
            return true;
        }
        if (event.key.scancode == SDL_SCANCODE_ESCAPE) {
            goBack();
            return true;
        }
        break;
    case SDL_EVENT_MOUSE_BUTTON_DOWN:
        if (event.button.button == SDL_BUTTON_RIGHT) {
            goBack();
            return true;
        }
        break;
    case SDL_EVENT_MOUSE_MOTION:
    case SDL_EVENT_MOUSE_WHEEL:
        return true;
    case SDL_EVENT_GAMEPAD_BUTTON_DOWN:
    case SDL_EVENT_GAMEPAD_AXIS_MOTION:
        break;
    default:
        return false;
    }
    m_input.noticeDevice(event);
    m_listening == Listening::INPUT ? listenForInput(event) : listenForDevice(event);
    return true;
}

void SettingsMenu::listenForInput(const SDL_Event& event) {
    if (event.type == SDL_EVENT_MOUSE_BUTTON_DOWN) {
        goBack();
    } else if (event.type == SDL_EVENT_KEY_DOWN) {
        if (m_column == COLUMN_KEY && *SDL_GetScancodeName(event.key.scancode) != '\0') {
            takeKey(event.key.scancode);
        }
    } else if (event.type == SDL_EVENT_GAMEPAD_BUTTON_DOWN) {
        if (m_column == COLUMN_GAMEPAD) {
            takePad({static_cast<SDL_GamepadButton>(event.gbutton.button)});
        } else {
            goBack();
        }
    } else if (m_column == COLUMN_GAMEPAD && std::abs(static_cast<int>(event.gaxis.value)) > STICK_PUSHED) {
        const auto axis = static_cast<SDL_GamepadAxis>(event.gaxis.axis);
        m_input.ignorePush(axis);  // it shouldn't also move the highlight
        takePad({SDL_GAMEPAD_BUTTON_INVALID, axis, event.gaxis.value < 0 ? -1 : 1});
    }
}

void SettingsMenu::listenForDevice(const SDL_Event& event) {
    if (event.type == SDL_EVENT_KEY_DOWN) {
        takeDevice(DEVICE_KEYS);
    } else if (event.type == SDL_EVENT_MOUSE_BUTTON_DOWN) {
        takeDevice(DEVICE_MOUSE);
    } else if (event.type == SDL_EVENT_GAMEPAD_BUTTON_DOWN) {
        const std::vector<SDL_JoystickID> gamepads = connectedGamepads();
        const auto number = static_cast<int>(std::ranges::find(gamepads, event.gbutton.which) - gamepads.begin());
        if (number < static_cast<int>(gamepads.size()) && DEVICE_GAMEPAD + number < DEVICE_COUNT) {
            takeDevice(DEVICE_GAMEPAD + number);
        }
    }
}

void SettingsMenu::takeKey(SDL_Scancode key) {
    if (m_tab == TAB_MODS) {
        modButtonTaken(m_mod_pages->takeKey(rows()[m_row], key));
        return;
    }
    const KeyTrade trade = bindKey(m_settings.controls, m_player, rows()[m_row].input, key);
    if (trade.is_refused) {
        m_message = key == SETTINGS_KEY ? langText("settings.controls.for_settings", {{"input", keyLabel(key)}})
                    : key == LIGHTS_KEY ? langText("settings.controls.for_lights", {{"input", keyLabel(key)}})
                    : key == DEBUG_KEY  ? langText("settings.controls.for_debug", {{"input", keyLabel(key)}})
                                        : langText("settings.controls.key_refused", {{"key", keyLabel(key)}, {"player", playerName(trade.player)}});
        return;  // he can press another one
    }
    m_message = trade.left_without >= 0 ? langText("settings.controls.without_key", {{"input", inputLabel(trade.left_without)}})
                : trade.player < 0      ? ""
                                        : langText("settings.controls.key_traded", {{"player", playerName(trade.player)}});
    m_listening = Listening::NOTHING;
    save();
}

// Else he can press another one.
void SettingsMenu::modButtonTaken(bool is_done) {
    m_message = m_mod_pages->takeMessage();
    if (is_done) {
        m_listening = Listening::NOTHING;
        save();
    }
}

void SettingsMenu::takePad(PadInput pad) {
    if (m_tab == TAB_MODS) {
        modButtonTaken(m_mod_pages->takePad(rows()[m_row], pad));
        return;
    }
    const PadTrade trade = bindPad(shownControls(), rows()[m_row].input, pad);
    if (trade.is_refused) {
        m_message = pad.button == SETTINGS_BUTTON ? langText("settings.controls.for_settings", {{"input", padLabel(pad)}}) : langText("settings.controls.right_stick.taken");
        return;  // he can press another one
    }
    m_message = trade.left_without >= 0 ? langText("settings.controls.without_button", {{"input", inputLabel(trade.left_without)}}) : "";
    m_listening = Listening::NOTHING;
    save();
}

void SettingsMenu::takeDevice(int device) {
    m_choices.players[static_cast<std::size_t>(m_player)].device = device;
    m_listening = Listening::NOTHING;
    m_message = langText("settings.controls.find_device.done", {{"device", deviceLabel(device)}});
    save();
}

// ---- Input ----

void SettingsMenu::act(const MenuPress& press) {
    switch (press.action) {
    case MenuAction::UP:
    case MenuAction::DOWN: {
        const int direction = press.action == MenuAction::UP ? -1 : 1;
        if (m_row != ON_TABS) {
            moveRow(direction);
        } else if (!press.repeat) {  // whoever holds the key to get to the first row wants no other section
            openTab(m_tab + direction);
            leaveRows();
        }
        return;
    }
    case MenuAction::LEFT:
        moveAcross(-1, press.repeat);
        return;
    case MenuAction::RIGHT:
        moveAcross(1, press.repeat);
        return;
    case MenuAction::PREVIOUS_TAB:
        openTab(m_tab - 1);
        return;
    case MenuAction::NEXT_TAB:
        openTab(m_tab + 1);
        return;
    case MenuAction::CONFIRM:
        if (!press.repeat) {
            confirm();
        }
        return;
    case MenuAction::BACK:
        if (!press.repeat) {
            goBack();
        }
        return;
    case MenuAction::NONE:
        break;
    }
}

void SettingsMenu::handleMouse(const SDL_Event& event) {
    if (event.type == SDL_EVENT_MOUSE_MOTION) {
        const SDL_FPoint mouse = m_place.toLayout(event.motion.x, event.motion.y);
        m_dragging_volume = m_dragging_volume && (event.motion.state & SDL_BUTTON_LMASK) != 0;
        m_dragging_scroll_bar = m_dragging_scroll_bar && (event.motion.state & SDL_BUTTON_LMASK) != 0;
        if (m_dragging_scroll_bar) {
            scrollWithMouse(mouse);
        } else if (m_dragging_volume) {
            setVolumeWithMouse(mouse);
        } else {
            pointAt(mouse);
        }
    } else if (event.type == SDL_EVENT_MOUSE_BUTTON_DOWN && event.button.button == SDL_BUTTON_LEFT) {
        click(m_place.toLayout(event.button.x, event.button.y));
    } else if (event.type == SDL_EVENT_MOUSE_WHEEL && event.wheel.y != 0) {
        constexpr int WHEEL_ROWS = 3;
        scroll(event.wheel.y > 0 ? -WHEEL_ROWS : WHEEL_ROWS);
        pointAt(m_place.toLayout(event.wheel.mouse_x, event.wheel.mouse_y));
    }
}

// Delete, or the gamepad's button for it, removes the highlighted player.
bool SettingsMenu::isRemoval(const SDL_Event& event) const {
    const bool is_pressed = (event.type == SDL_EVENT_KEY_DOWN && event.key.key == SDLK_DELETE && !event.key.repeat) ||
                            (event.type == SDL_EVENT_GAMEPAD_BUTTON_DOWN && event.gbutton.button == SDL_GAMEPAD_BUTTON_WEST);
    return is_pressed && litPlayerSpot().player > 0;
}

void SettingsMenu::handleEvent(const SDL_Event& event) {
    if (isListening() && listen(event)) {
        return;
    }
    if (opensSettings(event)) {
        close();
        return;
    }
    const MenuPress press = m_input.read(event);
    if (MenuInput::isTremble(event) || goOnFromMouse(press)) {
        return;
    }
    if (press.action != MenuAction::NONE) {
        act(press);
    } else if (isRemoval(event)) {
        removePlayer(litPlayerSpot().player);
    } else {
        handleMouse(event);
    }
}

// Everything but the rows.
SettingsMenu::Pointed SettingsMenu::pointedAt(SDL_FPoint mouse) {
    for (int tab = 0; tab < TAB_COUNT; tab++) {
        if (isIn(tabRect(tab), mouse)) {
            m_pointed_number = tab;
            return Pointed::TAB;
        }
    }
    if (isIn(closeRect(), mouse)) {
        return Pointed::CLOSE;
    }
    if (showsMod() && isIn(backRect(), mouse)) {
        return Pointed::BACK;
    }
    if (m_tab == TAB_CONTROLS) {
        const PlayerTabs::Spot spot = playerTabs().spotAt(mouse);
        m_pointed_number = spot.player;
        switch (spot.part) {
        case PlayerTabs::Part::TAB: return Pointed::PLAYER;
        case PlayerTabs::Part::CROSS: return Pointed::CROSS;
        case PlayerTabs::Part::ADD: return Pointed::ADD;
        case PlayerTabs::Part::NOTHING: break;
        }
    }
    if (scrollEnd() > 0 && isIn(scrollBarRect(), mouse)) {
        return Pointed::SCROLL_BAR;
    }
    return Pointed::NOTHING;
}

// Highlights what the mouse is on. Returns whether that is something that can be selected.
bool SettingsMenu::pointAt(SDL_FPoint mouse) {
    m_pointed_choice = -1;
    const Pointed before = m_pointed;
    m_pointed = pointedAt(mouse);
    if (m_pointed != Pointed::NOTHING) {
        return false;
    }
    if (before != Pointed::NOTHING) {
        m_pointed = Pointed::BESIDE;  // unless there is something here
    }
    const std::vector<MenuRow> all_rows = rows();
    for (int row = m_scroll; row < static_cast<int>(all_rows.size()) && isShown(row); row++) {
        if (!canBeSelected(all_rows[row]) || !isIn(rowRect(row), mouse)) {
            continue;
        }
        m_pointed = Pointed::NOTHING;
        if (row != m_row) {
            m_row = row;
            m_message.clear();
        }
        if (all_rows[row].kind == RowKind::CONTROL) {
            m_column = mouse.x < controlRect(row, COLUMN_GAMEPAD).x ? COLUMN_KEY : COLUMN_GAMEPAD;
        } else if (all_rows[row].kind == RowKind::CHOICE) {
            const std::vector<SDL_FRect> buttons = choiceRectsOf(all_rows[row], row);
            for (int i = 0; i < static_cast<int>(buttons.size()); i++) {
                if (isIn(buttons[i], mouse)) {
                    m_pointed_choice = i;
                }
            }
        }
        return true;
    }
    return false;
}

void SettingsMenu::click(SDL_FPoint mouse) {
    if (!pointAt(mouse)) {
        usePointed();
        if (m_pointed == Pointed::SCROLL_BAR) {
            m_dragging_scroll_bar = true;
            scrollWithMouse(mouse);
        }
    } else {
        clickRow(mouse);
    }
}

void SettingsMenu::clickRow(SDL_FPoint mouse) {
    const MenuRow row = rows()[m_row];
    if (row.kind == RowKind::VOLUME) {
        if (mouse.x >= volumeRect(m_row).x) {
            m_dragging_volume = true;
            setVolumeWithMouse(mouse);
        }
        return;
    }
    if (row.kind != RowKind::CHOICE) {
        confirm();
        return;
    }
    const std::vector<SDL_FRect> buttons = choiceRectsOf(row, m_row);
    const bool shows_all = buttons.size() == row.choices.size() && !row.choices.empty();
    if (m_pointed_choice < 0) {
        if (mouse.x < buttons[0].x) {
            confirm();  // on the row's name; between the buttons it is just a miss
        }
    } else if (!shows_all) {
        change(row, m_pointed_choice == 0 ? -1 : 1);
    } else if (m_pointed_choice != row.chosen) {
        change(row, m_pointed_choice - row.chosen);
    }
}

void SettingsMenu::setVolumeWithMouse(SDL_FPoint mouse) {
    const float across = (mouse.x - volumeRect(m_row).x) / VOLUME_STEP - 1.0f;
    const int volume = std::clamp(static_cast<int>(std::ceil(across)), 0, VOLUME_MAX);
    if (const MenuRow volume_row = row(m_row); volume_row.kind == RowKind::VOLUME && volume != volume_row.level) {
        volume_row.set_level(volume);
        save();
    }
}

int SettingsMenu::findControl(int input) {
    const std::vector<MenuRow> all_rows = rows();
    const auto found = std::ranges::find_if(all_rows, [input](const MenuRow& row) { return row.kind == RowKind::CONTROL && row.input == input; });
    return found == all_rows.end() ? -1 : static_cast<int>(found - all_rows.begin());
}

// ---- Where everything is ----

SDL_FRect SettingsMenu::panelRect() const {
    const float width = std::clamp(m_place.width() - 2.0f * PANEL_MARGIN, PANEL_LEAST_WIDTH, PANEL_MOST_WIDTH);
    const float left = std::max((m_place.width() - width) / 2.0f, 0.0f);
    return {left, PANEL_MARGIN, width, SCREEN_HEIGHT - 2.0f * PANEL_MARGIN};
}

SDL_FRect SettingsMenu::railRect() const {
    const SDL_FRect panel = panelRect();
    return {panel.x, panel.y, panel.w * RAIL_PART, panel.h - HINTS_HEIGHT};
}

SDL_FRect SettingsMenu::asideRect() const {
    const SDL_FRect panel = panelRect();
    const float width = panel.w * ASIDE_PART;
    return {panel.x + panel.w - width, panel.y, width, panel.h - HINTS_HEIGHT};
}

SDL_FRect SettingsMenu::contentRect() const {
    const SDL_FRect panel = panelRect();
    const float left = panel.x + railRect().w;
    const float right = m_tab == TAB_CONTROLS ? panel.x + panel.w : asideRect().x;
    return {left, CONTENT_TOP, right - left, CONTENT_BOTTOM - CONTENT_TOP};
}

SDL_FRect SettingsMenu::hintRect() const {
    const SDL_FRect panel = panelRect();
    return {panel.x, panel.y + panel.h - HINTS_HEIGHT, panel.w, HINTS_HEIGHT};
}

SDL_FRect SettingsMenu::tabRect(int tab) const {
    const SDL_FRect rail = railRect();
    return {rail.x, CONTENT_TOP + static_cast<float>(tab) * TAB_HEIGHT, rail.w - 8.0f, TAB_HEIGHT};
}

SDL_FRect SettingsMenu::closeRect() const {
    const SDL_FRect panel = panelRect();
    return {panel.x + panel.w - CLOSE_SIZE, panel.y, CLOSE_SIZE, CLOSE_SIZE};
}

SDL_FRect SettingsMenu::backRect() const {
    const SDL_FRect content = contentRect();
    return {content.x + ROW_MARGIN, CONTENT_BOTTOM - MOD_BACK_HEIGHT, content.w - 2.0f * ROW_MARGIN, MOD_BACK_HEIGHT};
}

SDL_FRect SettingsMenu::playerWindowRect() const {
    const SDL_FRect content = contentRect();
    const float top = CONTENT_TOP + PLAYER_TABS_HEIGHT;
    return {content.x + PLAYER_WINDOW_EDGE, top, content.w - PLAYER_WINDOW_EDGE, CONTENT_BOTTOM - top};
}

const PlayerTabs& SettingsMenu::playerTabs() {
    const float left = playerWindowRect().x;
    m_player_tabs.place({left, CONTENT_TOP, closeRect().x - PLAYER_WINDOW_EDGE - left, PLAYER_TABS_HEIGHT});
    return m_player_tabs;
}

float SettingsMenu::rowsTop() const {
    return m_tab == TAB_CONTROLS ? playerWindowRect().y : CONTENT_TOP + (showsMod() ? MOD_TOP_HEIGHT : 0.0f);
}

float SettingsMenu::rowsBottom() const {
    return showsMod() ? backRect().y - PANEL_GAP : m_tab == TAB_CONTROLS ? CONTENT_BOTTOM - CONTROLS_HELP_HEIGHT : CONTENT_BOTTOM;
}

int SettingsMenu::rowsShown() const { return static_cast<int>((rowsBottom() - rowsTop()) / ROW_HEIGHT); }

SDL_FRect SettingsMenu::rowRect(int row) const {
    const SDL_FRect content = contentRect();
    return {content.x + ROW_MARGIN, rowsTop() + static_cast<float>(row - m_scroll) * ROW_HEIGHT, content.w - 2.0f * ROW_MARGIN, ROW_HEIGHT};
}

SDL_FRect SettingsMenu::scrollBarRect() const {
    const SDL_FRect content = contentRect();
    const float left = content.x + content.w - (ROW_MARGIN + SCROLL_BAR_WIDTH) / 2.0f;
    return {left, rowsTop(), SCROLL_BAR_WIDTH, static_cast<float>(rowsShown()) * ROW_HEIGHT};
}

std::vector<SDL_FRect> SettingsMenu::choiceRectsOf(const MenuRow& row, int index) const {
    const SDL_FRect rect = rowRect(index);
    const SDL_FRect place = {rect.x, rect.y, rect.w - CHOICE_MARGIN, rect.h};
    const float right = place.x + place.w;
    float arrows_width = row.choices.empty() ? ARROWS_MOST_WIDTH : 0.0f;
    for (const std::string& choice : row.choices) {
        arrows_width = std::clamp(textWidth(choice, ROW_TEXT) + 2.0f * ARROW_SIZE + 24.0f, arrows_width, ARROWS_MOST_WIDTH);
    }
    const std::vector<SDL_FRect> all = choiceRects(row.choices, place);
    const float label_right = rect.x + INSET + textWidth(row.label, ROW_TEXT) + CHOICE_GAP + (row.note.empty() ? 0.0f : NOTE_WIDTH);
    // Two always fit; then rather the name goes on in a second line.
    if (all.size() == 2 || (!all.empty() && all[0].x >= std::min(label_right, right - arrows_width))) {
        return all;
    }
    const float top = rect.y + (rect.h - ARROW_SIZE) / 2.0f;
    return {{right - arrows_width, top, ARROW_SIZE, ARROW_SIZE}, {right - ARROW_SIZE, top, ARROW_SIZE, ARROW_SIZE}};
}

SDL_FRect SettingsMenu::volumeRect(int row) const {
    const SDL_FRect rect = rowRect(row);
    return {rect.x + rect.w - CHOICE_MARGIN - VOLUME_WIDTH, rect.y, VOLUME_WIDTH, rect.h};
}

SDL_FRect SettingsMenu::controlRect(int row, int column) const {
    constexpr float EDGE = 4.0f;  // to the rows above and below, and half of it to the other column
    const SDL_FRect rect = rowRect(row);
    const float width = rect.w * CONTROL_COLUMN_PART;
    const float left = rect.x + rect.w - CHOICE_MARGIN - static_cast<float>(COLUMN_COUNT - column) * width;
    return {left + EDGE, rect.y + EDGE, width - EDGE, rect.h - 2.0f * EDGE};
}

// ---- Drawing ----

void SettingsMenu::draw(MenuPainter& painter) {
    const std::vector<MenuRow> all_rows = rows();
    const SDL_FRect hint_place = hintRect();
    painter.box(panelRect(), PLATE);
    painter.box(railRect(), PLATE_DARK);
    if (m_tab != TAB_CONTROLS) {
        painter.box(asideRect(), PLATE_LIGHT);
    }
    painter.box(hint_place, PLATE_DARK);
    drawTabs(painter);

    if (m_tab == TAB_CONTROLS) {
        drawPlayerWindow(painter, all_rows);
    } else {
        drawAside(painter, all_rows);
    }
    if (m_tab == TAB_ABOUT) {
        drawAbout(painter);
    } else if (showsMod()) {
        drawModFrame(painter);
    }
    for (int row = m_scroll; row < static_cast<int>(all_rows.size()) && isShown(row); row++) {
        drawRow(painter, all_rows, row);
    }
    if (const int end = std::max(static_cast<int>(all_rows.size()) - rowsShown(), 0); end > 0) {
        drawScrollBar(painter, end);
    }
    painter.hintLine(hints(all_rows), {hint_place.x + INSET, hint_place.y, hint_place.w - 2.0f * INSET, hint_place.h});
}

// Smaller in a language whose names need more room.
TextStyle SettingsMenu::tabText() const {
    float widest = 0.0f;
    for (const char* const key : TAB_KEYS) {
        widest = std::max(widest, textWidth(langText(key), TAB_TEXT));
    }
    TextStyle style = TAB_TEXT;
    const float size = std::min((tabRect(0).w - INSET - TAB_SLANT - 16.0f) / widest, 1.0f);
    style.height *= size;
    style.thickness *= size;
    return style;
}

void SettingsMenu::drawTabs(MenuPainter& painter) {
    TextStyle style = tabText();
    for (int tab = 0; tab < TAB_COUNT; tab++) {
        const SDL_FRect rect = tabRect(tab);
        const bool is_open = tab == m_tab;
        const bool is_lit = pointsAtTab(tab) || (is_open && m_row == ON_TABS && isSelectedLit());
        if (is_open) {
            painter.sign(rect, TAB_SLANT, RED);
        } else if (is_lit) {
            painter.box(rect, ROW_IN_USE);
        }
        if (is_lit) {
            painter.box({rect.x, rect.y, 8.0f, rect.h}, CREAM);
        }
        style.color = is_open || is_lit ? CREAM : DIM;
        painter.text(langText(TAB_KEYS[tab]), rect.x + INSET, rect.y + (rect.h - style.height) / 2.0f, style);
    }
    const bool points_at_close = m_pointed == Pointed::CLOSE;
    if (points_at_close) {
        painter.box(closeRect(), RED);
    }
    TextStyle cross = TAB_TEXT;
    cross.color = points_at_close ? CREAM : DIM;
    painter.textCentered("X", closeRect(), cross);
}

std::string SettingsMenu::helpText(const std::vector<MenuRow>& all_rows) const {
    if (m_listening == Listening::DEVICE) {
        return langText("settings.controls.find_device.press");
    }
    if (m_listening == Listening::INPUT) {
        return langText(m_column == COLUMN_KEY ? "settings.controls.press_key" : "settings.controls.press_button");
    }
    if (m_listening == Listening::TEXT) {
        return langText("settings.online.type");
    }
    if (litPlayerSpot().part != PlayerTabs::Part::NOTHING) {
        return langText("settings.controls.players.help");
    }
    if (!isSelectedLit()) {
        return "";
    }
    return m_row == ON_TABS ? langText("settings.tabs.help") : all_rows[m_row].help;
}

void SettingsMenu::drawAside(MenuPainter& painter, const std::vector<MenuRow>& all_rows) {
    constexpr float GAP = 18.0f;
    const SDL_FRect aside = asideRect();
    const float left = aside.x + INSET;
    const float width = aside.w - 2.0f * INSET;
    float top = ASIDE_TOP;
    const std::string name = m_pointed == Pointed::TAB ? langText(TAB_KEYS[m_pointed_number])
                             : !isSelectedLit()        ? ""
                             : m_row == ON_TABS        ? langText(TAB_KEYS[m_tab])
                                                       : all_rows[m_row].label;
    TextStyle name_style = NAME_TEXT;
    for (const std::string& line : linesOf(name, NAME_TEXT, width)) {
        name_style = styleThatFits(line, width, name_style);  // a long word
    }
    top += painter.lines(name, left, top, width, HELP_LINE_HEIGHT, name_style) + GAP;
    top += painter.lines(helpText(all_rows), left, top, width, HELP_LINE_HEIGHT, HELP_TEXT) + GAP;
    painter.lines(m_message, left, top, width, HELP_LINE_HEIGHT, MESSAGE_TEXT);
}

// A message stands where the help is, for lack of room.
void SettingsMenu::drawPlayerWindow(MenuPainter& painter, const std::vector<MenuRow>& all_rows) {
    const SDL_FRect window = playerWindowRect();
    painter.box(window, PLATE_LIGHT);
    playerTabs().draw(painter, m_player, litPlayerSpot());
    const bool has_message = !m_message.empty();
    const SDL_FRect row = rowRect(0);
    painter.lines(has_message ? m_message : helpText(all_rows), row.x + INSET, rowsBottom() + 10.0f, row.w - 2.0f * INSET, HELP_LINE_HEIGHT,
                  has_message ? MESSAGE_TEXT : HELP_TEXT);
}

// What Enter, a click or A does with what is in use now; null: nothing.
const char* SettingsMenu::confirmText(const std::vector<MenuRow>& all_rows) const {
    switch (m_pointed) {
    case Pointed::NOTHING: break;
    case Pointed::TAB: return m_pointed_number != m_tab ? "settings.hints.open" : nullptr;
    case Pointed::PLAYER: return m_pointed_number != m_player ? "settings.hints.open" : nullptr;
    case Pointed::CROSS: return "settings.hints.remove";
    case Pointed::ADD: return "settings.hints.add";
    case Pointed::CLOSE:
    case Pointed::BACK: return "settings.hints.back";
    default: return nullptr;
    }
    if (m_row == ON_TABS) {
        return !all_rows.empty() ? "settings.hints.open" : nullptr;
    }
    if (isOnPlayers()) {
        return m_adds_player ? "settings.hints.add" : "settings.hints.open";
    }
    if (all_rows[m_row].use && m_pointed_choice < 0) {
        return "settings.hints.open";
    }
    switch (all_rows[m_row].kind) {
    case RowKind::ACTION: return "settings.hints.choose";
    case RowKind::UNUSABLE: return nullptr;
    default: return "settings.hints.change";
    }
}

std::vector<Hint> SettingsMenu::hints(const std::vector<MenuRow>& all_rows) const {
    if (m_listening == Listening::TEXT) {
        return {{{langText("keys.return")}, langText("settings.hints.typed")}};
    }
    if (isListening()) {
        return {{{langText("keys.escape")}, langText("settings.hints.cancel")}};
    }
    const bool has_gamepad = m_input.deviceInUse() != KEYS_AND_MOUSE;
    std::vector<Hint> hints;
    if (const char* const text_key = confirmText(all_rows)) {
        hints.push_back({{has_gamepad ? padLabel({SDL_GAMEPAD_BUTTON_SOUTH}) : langText("settings.hints.click")}, langText(text_key)});
    }
    hints.push_back({{has_gamepad ? padLabel({SDL_GAMEPAD_BUTTON_EAST}) : langText("settings.hints.right_click")}, langText("settings.hints.back")});
    hints.push_back({has_gamepad ? std::vector{shoulderLabel(false), shoulderLabel(true)} : std::vector<std::string>{"Q", "E"},
                     langText("settings.hints.section")});
    if (litPlayerSpot().player > 0) {
        hints.push_back({{has_gamepad ? padLabel({SDL_GAMEPAD_BUTTON_WEST}) : langText("keys.delete")}, langText("settings.hints.remove")});
    }
    return hints;
}

void SettingsMenu::drawScrollBar(MenuPainter& painter, int scroll_end) {
    const SDL_FRect bar = scrollBarRect();
    const int shown = rowsShown();
    const float row_height = bar.h / static_cast<float>(scroll_end + shown);
    painter.box(bar, BUTTON);
    painter.box({bar.x, bar.y + static_cast<float>(m_scroll) * row_height, bar.w, static_cast<float>(shown) * row_height},
                m_pointed == Pointed::SCROLL_BAR ? CREAM : RED);
}

void SettingsMenu::drawAbout(MenuPainter& painter) {
    const SDL_FRect content = contentRect();
    const float left = content.x + ROW_MARGIN + INSET;
    const float width = content.w - 2.0f * (ROW_MARGIN + INSET);
    float top = content.y + ABOUT_GAP;
    painter.text("Open Road 64", left, top, ABOUT_NAME);
    top += ABOUT_NAME.height + ABOUT_GAP;
    painter.text(langText("launcher.version", {{"version", OR64_VERSION}}), left, top, ABOUT_VERSION);
    top += ABOUT_VERSION.height + ABOUT_GAP * 2;
    for (const std::string& text : {langText("settings.about.what"), langText("settings.about.unofficial"),
                                    langText("settings.about.made_by", {{"name", "MistakenMuffins"}}),
                                    langText("settings.about.made_with")}) {
        top += painter.lines(text, left, top, width, ABOUT_LINE_HEIGHT, ABOUT_TEXT) + ABOUT_GAP;
    }
}

void SettingsMenu::drawModFrame(MenuPainter& painter) {
    const SDL_FRect content = contentRect();
    const SDL_FRect name = {content.x + ROW_MARGIN, CONTENT_TOP, content.w - 2.0f * ROW_MARGIN, MOD_NAME_TEXT.height + 12.0f};
    painter.textInside(m_mod_pages->title(), name, MOD_NAME_TEXT, false);
    painter.textInside(m_mod_pages->about(), {name.x + 2.0f, name.y + name.h + 10.0f, name.w - 4.0f, 30.0f}, MOD_ABOUT_TEXT, false);
    painter.choiceButton(langText("settings.mods.back"), backRect(), m_pointed == Pointed::BACK ? ButtonLook::CHOSEN : ButtonLook::POINTED);
}

// The top of a panel.
void SettingsMenu::drawHeading(MenuPainter& painter, const std::vector<MenuRow>& all_rows, int index) {
    const SDL_FRect rect = rowRect(index);
    const SDL_FRect band = {rect.x, rect.y + PANEL_GAP, rect.w, rect.h - PANEL_GAP};
    painter.box(band, PANEL_HEADING);
    const bool has_columns = isAboveControls(all_rows, index);
    const float right = has_columns ? controlRect(index, COLUMN_KEY).x : rect.x + rect.w;
    painter.textInside(all_rows[index].label, {rect.x + INSET, band.y, right - rect.x - 2.0f * INSET, band.h}, HEADING_TEXT, false);
    for (int column = 0; has_columns && column < COLUMN_COUNT; column++) {
        const SDL_FRect place = controlRect(index, column);
        painter.textCentered(langText(COLUMN_KEYS[column]), {place.x, band.y, place.w, band.h}, HEADING_TEXT);
    }
}

void SettingsMenu::drawRow(MenuPainter& painter, const std::vector<MenuRow>& all_rows, int index) {
    const MenuRow& row = all_rows[index];
    if (row.kind == RowKind::HEADING) {
        drawHeading(painter, all_rows, index);
        return;
    }
    const SDL_FRect rect = rowRect(index);
    painter.box(rect, (index - headingOf(all_rows, index)) % 2 != 0 ? ROW_DARK : ROW_LIGHT);
    const bool is_selected = index == m_row && isSelectedLit();
    if (is_selected) {
        painter.box(rect, ROW_IN_USE);
        painter.box({rect.x, rect.y, 6.0f, rect.h}, RED);
    }
    TextStyle style = ROW_TEXT;
    style.color = row.kind == RowKind::UNUSABLE ? UNUSABLE : is_selected ? CREAM : DIM;
    const float text_top = rect.y + (rect.h - style.height) / 2.0f;
    float label_right = rect.x + rect.w - CHOICE_MARGIN;
    if (row.kind == RowKind::CHOICE) {
        drawChoices(painter, row, index);
        label_right = choiceRectsOf(row, index)[0].x - (row.note.empty() ? 0.0f : NOTE_WIDTH);
    } else if (row.kind == RowKind::VOLUME) {
        drawVolume(painter, row, index);
        label_right = volumeRect(index).x;
    } else if (row.kind == RowKind::CONTROL) {
        drawControl(painter, row, index);
        label_right = controlRect(index, COLUMN_KEY).x;
    } else if (row.kind == RowKind::TEXT) {
        const SDL_FRect field = {label_right - ARROWS_MOST_WIDTH, rect.y + 4.0f, ARROWS_MOST_WIDTH, rect.h - 8.0f};
        const bool is_typing = is_selected && m_listening == Listening::TEXT;
        painter.choiceButton(is_typing ? m_typed + "_" : row.value.empty() ? langText("settings.online.no_name") : row.value, field,
                             is_typing ? ButtonLook::WAITING : is_selected ? ButtonLook::POINTED : ButtonLook::PLAIN);
        label_right = field.x;
    } else if (!row.value.empty()) {
        painter.textRight(row.value, label_right - 14.0f, text_top, style);
        label_right -= 14.0f + textWidth(row.value, style);
    }
    painter.textInside(row.label, {rect.x + INSET, rect.y, label_right - CHOICE_GAP / 2.0f - rect.x - INSET, rect.h}, style, false);
}

void SettingsMenu::drawChoices(MenuPainter& painter, const MenuRow& row, int index) {
    const std::vector<SDL_FRect> buttons = choiceRectsOf(row, index);
    const int pointed = index == m_row && isSelectedLit() ? m_pointed_choice : -1;
    const bool shows_all = buttons.size() == row.choices.size();
    for (int i = 0; i < static_cast<int>(buttons.size()); i++) {
        const bool is_chosen = shows_all && i == row.chosen;
        const std::string& label = shows_all ? row.choices[i] : i == 0 ? "<" : ">";
        painter.choiceButton(label, buttons[i], is_chosen ? ButtonLook::CHOSEN : i == pointed ? ButtonLook::POINTED : ButtonLook::PLAIN);
    }
    if (!shows_all) {
        TextStyle style = ROW_TEXT;
        style.color = CREAM;
        const SDL_FRect between = {buttons[0].x + buttons[0].w, buttons[0].y, buttons[1].x - buttons[0].x - buttons[0].w, buttons[0].h};
        painter.textInside(row.value, {between.x + 8.0f, between.y, between.w - 16.0f, between.h}, style, true);
    }
    if (!row.note.empty()) {
        painter.textRight(row.note, buttons[0].x - 16.0f, buttons[0].y + (buttons[0].h - NOTE_TEXT.height) / 2.0f, NOTE_TEXT);
    }
}

// Ten bars, taller to the right.
void SettingsMenu::drawVolume(MenuPainter& painter, const MenuRow& row, int index) {
    constexpr float BAR_WIDTH = 28.0f;
    const SDL_FRect area = volumeRect(index);
    const float bottom = area.y + area.h / 2.0f + 17.0f;
    for (int i = 0; i < VOLUME_MAX; i++) {
        const float height = 12.0f + 22.0f * (i + 1) / VOLUME_MAX;
        const float left = area.x + (i + 2) * VOLUME_STEP - BAR_WIDTH;
        painter.box({left, bottom - height, BAR_WIDTH, height}, i < row.level ? CREAM : BUTTON_POINTED);
    }
}

void SettingsMenu::drawControl(MenuPainter& painter, const MenuRow& row, int index) {
    const std::string* const labels[COLUMN_COUNT] = {&row.value, &row.right};
    for (int column = 0; column < COLUMN_COUNT; column++) {
        const bool is_selected = index == m_row && isSelectedLit() && column == m_column;
        const bool is_waiting = is_selected && m_listening == Listening::INPUT;
        painter.choiceButton(is_waiting ? langText("settings.controls.press") : *labels[column], controlRect(index, column),
                             is_waiting ? ButtonLook::WAITING : is_selected ? ButtonLook::CHOSEN : ButtonLook::PLAIN);
    }
}
