#include "settings_menu.hpp"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <utility>

#include "core/lang.hpp"
#include "languages.hpp"
#include "menu_style.hpp"

namespace {

constexpr int ON_TABS = -1;
// The first two are the numbers of the key sets.
enum Column : int { COLUMN_KEYS_LEFT, COLUMN_KEYS_RIGHT, COLUMN_GAMEPAD, COLUMN_COUNT };

constexpr const char* TAB_KEYS[TAB_COUNT] = {"settings.tabs.gameplay", "settings.tabs.graphics", "settings.tabs.controls",
                                             "settings.tabs.bugs",     "settings.tabs.audio",    "settings.tabs.mods",
                                             "settings.tabs.about"};
constexpr const char* COLUMN_KEYS[COLUMN_COUNT] = {"settings.controls.keys_left", "settings.controls.keys_right",
                                                   "settings.controls.gamepad"};
constexpr const char* BUG_GROUP_KEYS[BUG_GROUP_COUNT] = {"settings.bugs.tires", "settings.bugs.crashes", "settings.bugs.walls",
                                                         "settings.bugs.race",  "settings.bugs.camera",  "settings.bugs.looks"};

// The panel fits a 4:3 screen, and is centred on wider ones. All x below are from its left side.
constexpr float PANEL_WIDTH = 1248.0f;
constexpr float TABS_TOP = 44.0f;
constexpr float TABS_HEIGHT = 74.0f;
constexpr float TABS_WIDTH = 1176.0f;  // of all together; the rest is for the cross
constexpr float TAB_GAP_MIN = 28.0f;   // between two names
constexpr TextStyle TAB_TEXT = {23.0f, 4.0f};
constexpr float TEXT_INSET = 34.0f;
constexpr float VALUE_LEFT = 640.0f;
constexpr float HELP_BOTTOM = 1024.0f;  // the last line ends here, others are above it
constexpr float HELP_LINE_HEIGHT = 32.0f;
constexpr TextStyle HELP_TEXT = {19.0f, 2.8f};

constexpr float ROWS_TOP = 156.0f;
constexpr float ROW_HEIGHT = 70.0f;
constexpr TextStyle ROW_TEXT = {27.0f, 4.4f};

// Controls has far more rows, so they are smaller, and columns with names above them.
constexpr float CONTROL_ROWS_TOP = 186.0f;
constexpr float CONTROL_ROW_HEIGHT = 38.0f;
constexpr TextStyle CONTROL_TEXT = {19.0f, 3.1f};
constexpr float COLUMN_NAMES_TOP = 150.0f;
constexpr float COLUMN_LEFT[COLUMN_COUNT] = {366.0f, 634.0f, 902.0f};
constexpr float COLUMN_WIDTH[COLUMN_COUNT] = {268.0f, 268.0f, PANEL_WIDTH - 902.0f};
constexpr float CONTROL_INSET = 20.0f;

// Bugs has so many rows that they scroll.
constexpr float BUG_ROW_HEIGHT = 48.0f;
constexpr int BUG_ROWS_SHOWN = 16;
constexpr TextStyle BUG_TEXT = {21.0f, 3.4f};
constexpr float SCROLL_BAR_WIDTH = 14.0f;

// About has text instead of rows.
constexpr float ABOUT_TOP = 196.0f;
constexpr float ABOUT_LINE_HEIGHT = 44.0f;
constexpr float ABOUT_GAP = 36.0f;
constexpr TextStyle ABOUT_NAME = {60.0f, 12.0f, 0.16f, CREAM};
constexpr TextStyle ABOUT_VERSION = {27.0f, 4.4f, 0.0f, RED};
constexpr TextStyle ABOUT_TEXT = {25.0f, 3.8f, 0.0f, CREAM};

constexpr float VOLUME_LEFT = VALUE_LEFT + MENU_ARROW_WIDTH;
constexpr float VOLUME_STEP = 40.0f;

const std::vector<SDL_Point> WINDOW_SIZES = {{1024, 768},  {1280, 720},  {1280, 960},  {1600, 900},
                                             {1920, 1080}, {2560, 1080}, {2560, 1440}, {3440, 1440}, {3840, 2160}};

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

}  // namespace

SettingsMenu::SettingsMenu(MenuPlace& place, Settings& settings, std::string settings_path)
    : m_place(place), m_window(place.window()), m_settings(settings), m_settings_path(std::move(settings_path)) {}

void SettingsMenu::applyAll() {
    applyBackgroundInput();
    applyWindowSize();
    m_place.setVsync(m_settings.vsync);
    if (m_settings.fullscreen) {
        SDL_SetWindowFullscreen(m_window, true);
    }
}

void SettingsMenu::open() {
    SDL_InitSubSystem(SDL_INIT_AUDIO);  // to list the speakers; without it there is just the default
    m_open = true;
    openTab(TAB_GAMEPLAY);
}

void SettingsMenu::close() {
    if (m_open) {
        SDL_QuitSubSystem(SDL_INIT_AUDIO);
    }
    m_open = false;
    m_listening = false;
    m_dragging_volume = false;
    m_dragging_scroll_bar = false;
}

void SettingsMenu::save() {
    if (!saveSettings(m_settings_path, m_settings)) {
        m_message = langText("settings.not_saved");
    }
}

// ---- What is on each tab ----

std::vector<MenuRow> SettingsMenu::rows() {
    switch (m_tab) {
    case TAB_GAMEPLAY:
        return gameplayRows();
    case TAB_GRAPHICS:
        return graphicsRows();
    case TAB_CONTROLS:
        return controlsRows();
    case TAB_BUGS:
        return bugRows();
    case TAB_AUDIO:
        return audioRows();
    case TAB_ABOUT:
        return {};
    default:
        return {{RowKind::UNUSABLE, langText("settings.mods.none_yet"), "", langText("settings.mods.none_yet.help"),
                 {}}};
    }
}

MenuRow SettingsMenu::onOffRow(const char* label_key, bool Settings::*setting, const char* help_key) {
    return {RowKind::CHOICE, langText(label_key), onOff(m_settings.*setting), langText(help_key),
            [this, setting](int) { m_settings.*setting = !(m_settings.*setting); }};
}

MenuRow SettingsMenu::choiceRow(const char* label_key, int Settings::*setting,
                                    const std::vector<Choice>& choices, const char* help_key) {
    const int count = static_cast<int>(choices.size());
    int current = 0;
    for (int i = 0; i < count; i++) {
        if (choices[i].value == m_settings.*setting) {
            current = i;
        }
    }
    const auto change = [this, setting, choices, current, count](int direction) {
        m_settings.*setting = choices[(current + direction + count) % count].value;
    };
    return {RowKind::CHOICE, langText(label_key), choices[current].label, langText(help_key), change};
}

std::vector<MenuRow> SettingsMenu::gameplayRows() {
    MenuRow slots = {RowKind::CHOICE, langText("settings.gameplay.save_slots"),
                         std::to_string(m_settings.save_slots), langText("settings.gameplay.save_slots.help"),
                         [this](int direction) {
                             const int slot = m_settings.save_slots - 1 + direction + SAVE_SLOTS_MAX;
                             m_settings.save_slots = slot % SAVE_SLOTS_MAX + 1;
                         }};
    return {
        onOffRow("settings.gameplay.open_launcher", &Settings::open_launcher, "settings.gameplay.open_launcher.help"),
        onOffRow("settings.gameplay.background_input", &Settings::background_input,
                 "settings.gameplay.background_input.help"),
        std::move(slots),
        choiceRow("settings.gameplay.hud", &Settings::hud,
                  {{0, langText("settings.gameplay.hud.n64")}, {1, langText("settings.gameplay.hud.plain")}}, "settings.gameplay.hud.help"),
        onOffRow("settings.gameplay.skip_intro", &Settings::skip_intro, "settings.gameplay.skip_intro.help"),
        languageRow(),
        {RowKind::UNUSABLE, langText("settings.gameplay.updates"), "", langText("settings.gameplay.updates.help"), {}},
        {RowKind::UNUSABLE, langText("settings.gameplay.discord"), "", langText("settings.gameplay.discord.help"), {}},
        {RowKind::UNUSABLE, langText("settings.gameplay.discord_presence"), onOff(false),
         langText("settings.gameplay.discord_presence.help"), {}},
        {RowKind::ACTION, langText("settings.gameplay.quit"), "", langText("settings.gameplay.quit.help"),
         [this](int) { m_wants_quit = true; }},
    };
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
    return {RowKind::CHOICE, label, all[current].name, langText("settings.gameplay.language.help"), change};
}

std::vector<MenuRow> SettingsMenu::graphicsRows() {
    return {
        windowSizeRow(),
        {RowKind::CHOICE, langText("settings.graphics.window_mode"),
         langText(m_settings.fullscreen ? "settings.graphics.window_mode.fullscreen"
                                        : "settings.graphics.window_mode.window"),
         langText("settings.graphics.window_mode.help"), [this](int) { setFullscreen(!m_settings.fullscreen); }},
        choiceRow("settings.graphics.resolution", &Settings::internal_resolution,
                  {{0, langText("settings.graphics.resolution.window")},
                   {1, langText("settings.graphics.resolution.original")},
                   {2, "2x"},
                   {3, "3x"},
                   {4, "4x"},
                   {6, "6x"},
                   {8, "8x"}},
                  "settings.graphics.resolution.help"),
        choiceRow("settings.graphics.anti_aliasing", &Settings::anti_aliasing,
                  {{0, onOff(false)}, {2, "2x"}, {4, "4x"}, {8, "8x"}}, "settings.graphics.anti_aliasing.help"),
        choiceRow("settings.graphics.aspect_ratio", &Settings::aspect_ratio,
                  {{0, langText("settings.graphics.aspect_ratio.original")},
                   {1, langText("settings.graphics.aspect_ratio.fill")}},
                  "settings.graphics.aspect_ratio.help"),
        choiceRow("settings.graphics.texture_filter", &Settings::texture_filter,
                  {{0, langText("settings.graphics.texture_filter.original")},
                   {1, langText("settings.graphics.texture_filter.smooth")},
                   {2, langText("settings.graphics.texture_filter.sharp")}},
                  "settings.graphics.texture_filter.help"),
        {RowKind::CHOICE, langText("settings.graphics.vsync"), onOff(m_settings.vsync),
         langText("settings.graphics.vsync.help"), [this](int) { setVsync(!m_settings.vsync); }},
        onOffRow("settings.graphics.frame_rate", &Settings::show_frame_rate, "settings.graphics.frame_rate.help"),
        {RowKind::HEADING, langText("settings.graphics.game_heading"), "", "", {}},
        choiceRow("settings.graphics.draw_distance", &Settings::draw_distance,
                  {{0, langText("settings.graphics.draw_distance.original")},
                   {1, langText("settings.graphics.draw_distance.further")},
                   {2, langText("settings.graphics.draw_distance.no_limit")}},
                  "settings.graphics.draw_distance.help"),
        choiceRow("settings.graphics.detail", &Settings::detail_distance,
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

std::vector<MenuRow> SettingsMenu::controlsRows() {
    std::vector<MenuRow> rows;
    for (int input = 0; input < N64_INPUT_COUNT; input++) {
        rows.push_back({RowKind::CONTROL, inputLabel(input), "", langText("settings.controls.help"), {}});
    }
    const auto change_rumble = [this](int) {
        m_settings.rumble = !m_settings.rumble;
        if (m_settings.rumble) {
            buzz();
        }
    };
    const auto reset = [this](int) {
        m_settings.controls = Controls();
        m_message = langText("settings.controls.reset.done");
    };
    rows.push_back({RowKind::CHOICE, langText("settings.controls.rumble"), onOff(m_settings.rumble),
                    langText("settings.controls.rumble.help"), change_rumble});
    rows.push_back({RowKind::ACTION, langText("settings.controls.reset"), "", langText("settings.controls.reset.help"),
                    reset});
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
        {RowKind::ACTION, langText("settings.bugs.all_on"), "", langText("settings.bugs.all_on.help"),
         [change_all](int) { change_all(true, "settings.bugs.all_on.done"); }},
        {RowKind::ACTION, langText("settings.bugs.all_off"), "", langText("settings.bugs.all_off.help"),
         [change_all](int) { change_all(false, "settings.bugs.all_off.done"); }},
    };
    for (int group = 0; group < BUG_GROUP_COUNT; group++) {
        rows.push_back({RowKind::HEADING, langText(BUG_GROUP_KEYS[group]), "", "", {}});
        for (const OriginalBugInfo& info : ORIGINAL_BUGS) {
            if (static_cast<int>(info.group) != group) {
                continue;
            }
            const std::string key = "bugs." + settingName(info.bug);
            const bool is_on = m_settings.bugs.has(info.bug);
            MenuRow row = {RowKind::CHOICE, langText(key), onOff(is_on), langText(key + ".help"),
                           [this, bug = info.bug, is_on](int) { m_settings.bugs.set(bug, !is_on); }};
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
    return {
        {RowKind::VOLUME, langText("settings.audio.volume"), "", langText("settings.audio.volume.help"),
         [this](int direction) { m_settings.volume = std::clamp(m_settings.volume + direction, 0, VOLUME_MAX); }},
        speakersRow(),
        onOffRow("settings.audio.background_sound", &Settings::background_sound,
                 "settings.audio.background_sound.help"),
    };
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

// So you can feel that rumble works.
void SettingsMenu::buzz() {
    int count = 0;
    SDL_JoystickID* const gamepads = SDL_GetGamepads(&count);
    for (int i = 0; i < count; i++) {
        SDL_RumbleGamepad(SDL_GetGamepadFromID(gamepads[i]), 0x8000, 0x8000, 300);
    }
    SDL_free(gamepads);
}

// ---- Moving around ----

void SettingsMenu::openTab(int tab) {
    m_tab = (tab + TAB_COUNT) % TAB_COUNT;
    m_row = rows().empty() ? ON_TABS : 0;
    m_column = COLUMN_KEYS_LEFT;
    m_scroll = 0;
    m_message.clear();
}

// Up from the first row is the tab bar, and up from there the last row.
void SettingsMenu::moveRow(int direction) {
    const std::vector<MenuRow> all_rows = rows();
    const int places = static_cast<int>(all_rows.size()) + 1;
    do {
        m_row = (m_row + 1 + direction + places) % places - 1;
    } while (m_row != ON_TABS && all_rows[m_row].kind == RowKind::HEADING);
    scrollTo(m_row);
    m_message.clear();
}

bool SettingsMenu::isShown(int row) const {
    return m_tab != TAB_BUGS || (row >= m_scroll && row < m_scroll + BUG_ROWS_SHOWN);
}

int SettingsMenu::scrollEnd() const {
    constexpr int ACTION_COUNT = 2;
    constexpr int ROW_COUNT = ACTION_COUNT + BUG_GROUP_COUNT + static_cast<int>(std::size(ORIGINAL_BUGS));
    return m_tab == TAB_BUGS ? std::max(ROW_COUNT - BUG_ROWS_SHOWN, 0) : 0;
}

// With the row before it, which can be the group's heading.
void SettingsMenu::scrollTo(int row) {
    m_scroll = std::clamp(m_scroll, row - BUG_ROWS_SHOWN + 1, std::max(row - 1, 0));
    m_scroll = std::clamp(m_scroll, 0, scrollEnd());
}

void SettingsMenu::scroll(int rows) {
    m_scroll = std::clamp(m_scroll + rows, 0, scrollEnd());
}

void SettingsMenu::scrollWithMouse(SDL_FPoint mouse) {
    const SDL_FRect bar = scrollBarRect();
    const float part = (mouse.y - bar.y) / bar.h * static_cast<float>(scrollEnd() + BUG_ROWS_SHOWN) - BUG_ROWS_SHOWN / 2.0f;
    m_scroll = std::clamp(static_cast<int>(std::lround(part)), 0, scrollEnd());
}

void SettingsMenu::confirm() {
    if (m_row == ON_TABS) {
        moveRow(1);
        return;
    }
    const MenuRow row = rows()[m_row];
    m_message.clear();
    if (row.kind == RowKind::CONTROL) {
        m_listening = true;
    } else if (row.change) {
        row.change(1);
        applyBackgroundInput();
        save();
    }
}

void SettingsMenu::change(int direction, bool repeat) {
    if (m_row == ON_TABS) {
        openTab(m_tab + direction);
        m_row = ON_TABS;
        return;
    }
    const MenuRow row = rows()[m_row];
    if (row.kind == RowKind::CONTROL) {
        m_column = std::clamp(m_column + direction, 0, COLUMN_COUNT - 1);
    } else if (row.kind == RowKind::VOLUME || (row.kind == RowKind::CHOICE && !repeat)) {
        m_message.clear();
        row.change(direction);
        applyBackgroundInput();
        save();
    }
}

void SettingsMenu::goBack() {
    m_message.clear();
    if (m_listening) {
        m_listening = false;
    } else {
        close();
    }
}

// While waiting for the new key or button of the selected control. Returns
// whether the event was used up.
bool SettingsMenu::listen(const SDL_Event& event) {
    PadInput pad;
    switch (event.type) {
    case SDL_EVENT_KEY_DOWN:
        if (event.key.repeat) {
            return true;
        }
        if (event.key.scancode == SDL_SCANCODE_ESCAPE) {
            goBack();
        } else if (m_column != COLUMN_GAMEPAD && *SDL_GetScancodeName(event.key.scancode) != '\0') {
            bindKey(m_settings.controls, m_column, m_row, event.key.scancode);
            m_listening = false;
            save();
        }
        return true;
    case SDL_EVENT_MOUSE_BUTTON_DOWN:
        goBack();
        return true;
    case SDL_EVENT_MOUSE_MOTION:
        return true;
    case SDL_EVENT_GAMEPAD_BUTTON_DOWN:
        if (m_column != COLUMN_GAMEPAD) {
            goBack();
            return true;
        }
        pad.button = static_cast<SDL_GamepadButton>(event.gbutton.button);
        break;
    case SDL_EVENT_GAMEPAD_AXIS_MOTION:
        if (m_column != COLUMN_GAMEPAD || std::abs(static_cast<int>(event.gaxis.value)) <= STICK_PUSHED) {
            return false;
        }
        pad.axis = static_cast<SDL_GamepadAxis>(event.gaxis.axis);
        pad.direction = event.gaxis.value < 0 ? -1 : 1;
        m_input.ignorePush(pad.axis);  // it shouldn't also move the highlight
        break;
    default:
        return false;
    }
    bindPad(m_settings.controls, m_row, pad);
    m_listening = false;
    save();
    return true;
}

void SettingsMenu::handleEvent(const SDL_Event& event) {
    if (m_listening && listen(event)) {
        return;
    }
    const MenuPress press = m_input.read(event);
    switch (press.action) {
    case MenuAction::UP:
        moveRow(-1);
        return;
    case MenuAction::DOWN:
        moveRow(1);
        return;
    case MenuAction::LEFT:
        change(-1, press.repeat);
        return;
    case MenuAction::RIGHT:
        change(1, press.repeat);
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

// Highlights what the mouse is on. Returns whether that is a row.
bool SettingsMenu::pointAt(SDL_FPoint mouse) {
    m_pointed_tab = -1;
    for (int tab = 0; tab <= TAB_COUNT; tab++) {
        const SDL_FRect rect = tab == TAB_COUNT ? closeRect() : tabRect(tab);
        if (SDL_PointInRectFloat(&mouse, &rect)) {
            m_pointed_tab = tab;
            return false;
        }
    }
    const std::vector<MenuRow> all_rows = rows();
    for (int row = 0; row < static_cast<int>(all_rows.size()); row++) {
        const SDL_FRect rect = rowRect(row);
        if (!isShown(row) || all_rows[row].kind == RowKind::HEADING || !SDL_PointInRectFloat(&mouse, &rect)) {
            continue;
        }
        if (row != m_row) {
            m_row = row;
            m_message.clear();
        }
        if (all_rows[row].kind == RowKind::CONTROL) {
            m_column = COLUMN_KEYS_LEFT;
            while (m_column + 1 < COLUMN_COUNT && mouse.x >= controlRect(row, m_column + 1).x) {
                m_column++;
            }
        }
        return true;
    }
    return false;
}

void SettingsMenu::click(SDL_FPoint mouse) {
    const SDL_FRect bar = scrollBarRect();
    if (scrollEnd() > 0 && SDL_PointInRectFloat(&mouse, &bar)) {
        m_dragging_scroll_bar = true;
        scrollWithMouse(mouse);
        return;
    }
    const bool on_row = pointAt(mouse);
    if (m_pointed_tab == TAB_COUNT) {
        close();
    } else if (m_pointed_tab >= 0) {
        openTab(m_pointed_tab);
    } else if (on_row) {
        const RowKind kind = rows()[m_row].kind;
        const float value_left = valueRect(m_row).x;
        if (kind == RowKind::VOLUME) {
            if (mouse.x >= value_left) {
                m_dragging_volume = true;
                setVolumeWithMouse(mouse);
            }
        } else if (kind == RowKind::CHOICE && mouse.x >= value_left && mouse.x < value_left + MENU_ARROW_WIDTH) {
            change(-1, false);
        } else {
            confirm();
        }
    }
}

void SettingsMenu::setVolumeWithMouse(SDL_FPoint mouse) {
    const float across = (mouse.x - panelLeft() - VOLUME_LEFT) / VOLUME_STEP;
    const int volume = std::clamp(static_cast<int>(std::ceil(across)), 0, VOLUME_MAX);
    if (volume != m_settings.volume) {
        m_settings.volume = volume;
        save();
    }
}

// ---- Drawing ----

float SettingsMenu::panelLeft() const {
    return std::max((m_place.width() - PANEL_WIDTH) / 2.0f, 0.0f);
}

// Smaller in a language whose names need more room.
TextStyle SettingsMenu::tabText() const {
    float names_width = 0.0f;
    for (const char* const key : TAB_KEYS) {
        names_width += textWidth(langText(key), TAB_TEXT);
    }
    const float size = std::min((TABS_WIDTH - int(TAB_COUNT) * TAB_GAP_MIN) / names_width, 1.0f);
    return {TAB_TEXT.height * size, TAB_TEXT.thickness * size};
}

// Each tab is as wide as its name, with the same gap between all.
SDL_FRect SettingsMenu::tabRect(int tab) const {
    const TextStyle style = tabText();
    float names_width = 0.0f;
    float names_before = 0.0f;
    for (int i = 0; i < TAB_COUNT; i++) {
        names_before = i == tab ? names_width : names_before;
        names_width += textWidth(langText(TAB_KEYS[i]), style);
    }
    const float gap = (TABS_WIDTH - names_width) / int(TAB_COUNT);
    return {panelLeft() + names_before + tab * gap, TABS_TOP, textWidth(langText(TAB_KEYS[tab]), style) + gap, TABS_HEIGHT};
}

SDL_FRect SettingsMenu::closeRect() const {
    return {panelLeft() + TABS_WIDTH, TABS_TOP, PANEL_WIDTH - TABS_WIDTH, TABS_HEIGHT};
}

SDL_FRect SettingsMenu::rowRect(int row) const {
    if (m_tab == TAB_CONTROLS) {
        return {panelLeft(), CONTROL_ROWS_TOP + row * CONTROL_ROW_HEIGHT, PANEL_WIDTH, CONTROL_ROW_HEIGHT};
    }
    if (m_tab == TAB_BUGS) {
        return {panelLeft(), ROWS_TOP + (row - m_scroll) * BUG_ROW_HEIGHT, PANEL_WIDTH - SCROLL_BAR_WIDTH * 2, BUG_ROW_HEIGHT};
    }
    return {panelLeft(), ROWS_TOP + row * ROW_HEIGHT, PANEL_WIDTH, ROW_HEIGHT};
}

SDL_FRect SettingsMenu::scrollBarRect() const {
    return {panelLeft() + PANEL_WIDTH - SCROLL_BAR_WIDTH, ROWS_TOP, SCROLL_BAR_WIDTH, BUG_ROWS_SHOWN * BUG_ROW_HEIGHT};
}

SDL_FRect SettingsMenu::valueRect(int row) const {
    const SDL_FRect rect = rowRect(row);
    if (m_tab == TAB_CONTROLS) {
        // Under the keyboard column, with the text lined up.
        const float left = COLUMN_LEFT[COLUMN_KEYS_LEFT] + CONTROL_INSET - MENU_ARROW_WIDTH;
        return {rect.x + left, rect.y, COLUMN_WIDTH[COLUMN_KEYS_LEFT], rect.h};
    }
    return {rect.x + VALUE_LEFT, rect.y, rect.w - VALUE_LEFT, rect.h};
}

SDL_FRect SettingsMenu::controlRect(int input, int column) const {
    const SDL_FRect row = rowRect(input);
    return {row.x + COLUMN_LEFT[column], row.y, COLUMN_WIDTH[column], row.h};
}

int SettingsMenu::findRow(const std::string& label) {
    return ::findRow(rows(), label);
}

void SettingsMenu::draw(MenuPainter& painter) {
    painter.box({0.0f, 0.0f, m_place.width(), SCREEN_HEIGHT}, {0.03f, 0.015f, 0.015f, 0.80f});
    drawTabs(painter);

    const float left = panelLeft();
    if (m_tab == TAB_CONTROLS) {
        TextStyle style = CONTROL_TEXT;
        style.color = RED;
        painter.text("N64", left + TEXT_INSET, COLUMN_NAMES_TOP, style);
        for (int column = 0; column < COLUMN_COUNT; column++) {
            painter.text(langText(COLUMN_KEYS[column]), left + COLUMN_LEFT[column] + CONTROL_INSET, COLUMN_NAMES_TOP, style);
        }
    }
    if (m_tab == TAB_ABOUT) {
        drawAbout(painter);
    }
    const std::vector<MenuRow> all_rows = rows();
    for (int row = 0; row < static_cast<int>(all_rows.size()); row++) {
        if (isShown(row)) {
            drawRow(painter, all_rows[row], row);
        }
    }
    if (scrollEnd() > 0) {
        drawScrollBar(painter);
    }

    std::string help = m_row == ON_TABS ? langText("settings.tabs.help") : all_rows[m_row].help;
    if (m_listening) {
        help = langText(m_column != COLUMN_GAMEPAD ? "settings.controls.press_key" : "settings.controls.press_button");
    }
    const std::string& text = m_message.empty() ? help : m_message;
    TextStyle style = HELP_TEXT;
    style.color = m_message.empty() ? DIM : CREAM;
    const float width = PANEL_WIDTH - 2 * TEXT_INSET;
    const int line_count = std::max(static_cast<int>(linesOf(text, style, width).size()), 1);
    painter.lines(text, left + TEXT_INSET, HELP_BOTTOM - line_count * HELP_LINE_HEIGHT, width, HELP_LINE_HEIGHT, style);
}

void SettingsMenu::drawScrollBar(MenuPainter& painter) {
    const SDL_FRect bar = scrollBarRect();
    const float row_height = bar.h / static_cast<float>(scrollEnd() + BUG_ROWS_SHOWN);
    painter.box(bar, {DIM.r, DIM.g, DIM.b, 0.25f});
    painter.box({bar.x, bar.y + m_scroll * row_height, bar.w, BUG_ROWS_SHOWN * row_height}, m_dragging_scroll_bar ? CREAM : RED);
}

void SettingsMenu::drawTabs(MenuPainter& painter) {
    const float left = panelLeft();
    painter.box({left, TABS_TOP + TABS_HEIGHT - 2.0f, PANEL_WIDTH, 2.0f}, {DIM.r, DIM.g, DIM.b, 0.5f});
    const TextStyle names = tabText();
    for (int tab = 0; tab <= TAB_COUNT; tab++) {
        const bool is_close = tab == TAB_COUNT;
        const SDL_FRect rect = is_close ? closeRect() : tabRect(tab);
        const bool is_open = tab == m_tab;
        if (is_open && m_row == ON_TABS) {
            painter.box(rect, {RED.r, RED.g, RED.b, 0.5f});
        } else if (tab == m_pointed_tab) {
            painter.box(rect, {RED.r, RED.g, RED.b, 0.24f});
        }
        if (is_open) {
            painter.box({rect.x, rect.y + rect.h - 6.0f, rect.w, 6.0f}, RED);
        }
        TextStyle style = is_close ? TAB_TEXT : names;
        style.color = is_open || tab == m_pointed_tab ? CREAM : DIM;
        painter.textCentered(is_close ? "X" : langText(TAB_KEYS[tab]), rect, style);
    }
}

void SettingsMenu::drawAbout(MenuPainter& painter) {
    const float left = panelLeft() + TEXT_INSET;
    const float width = PANEL_WIDTH - 2 * TEXT_INSET;
    float top = ABOUT_TOP;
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

void SettingsMenu::drawRow(MenuPainter& painter, const MenuRow& row, int index) {
    const SDL_FRect rect = rowRect(index);
    const bool is_selected = index == m_row;
    TextStyle style = m_tab == TAB_CONTROLS ? CONTROL_TEXT : m_tab == TAB_BUGS ? BUG_TEXT : ROW_TEXT;
    drawMenuRow(painter, row, rect, valueRect(index), is_selected, style);
    style.color = is_selected ? CREAM : DIM;
    if (row.kind == RowKind::VOLUME) {
        drawVolume(painter, rect, style.color);
    } else if (row.kind == RowKind::CONTROL) {
        for (int column = 0; column < COLUMN_COUNT; column++) {
            drawControl(painter, index, column, style);
        }
    }
}

// Ten bars, taller to the right.
void SettingsMenu::drawVolume(MenuPainter& painter, const SDL_FRect& area, SDL_FColor color) {
    constexpr float BAR_WIDTH = 28.0f;
    constexpr float EDGE = 3.0f;
    const float bottom = area.y + area.h / 2.0f + 17.0f;
    for (int i = 0; i < VOLUME_MAX; i++) {
        const float height = 12.0f + 22.0f * (i + 1) / VOLUME_MAX;
        const SDL_FRect bar = {area.x + VOLUME_LEFT + i * VOLUME_STEP, bottom - height, BAR_WIDTH, height};
        painter.box({bar.x - EDGE, bar.y - EDGE, bar.w + EDGE * 2.0f, bar.h + EDGE * 2.0f}, OUTLINE);
        const SDL_FColor empty = {color.r * 0.3f, color.g * 0.3f, color.b * 0.3f, 1.0f};
        painter.box(bar, i < m_settings.volume ? color : empty);
    }
}

void SettingsMenu::drawControl(MenuPainter& painter, int input, int column, TextStyle style) {
    const SDL_FRect rect = controlRect(input, column);
    const bool is_selected = input == m_row && column == m_column;
    if (is_selected) {
        painter.box(rect, {RED.r, RED.g, RED.b, m_listening ? 0.9f : 0.5f});
    } else {
        style.color = DIM;
    }
    std::string label = column == COLUMN_GAMEPAD ? padLabel(m_settings.controls.pad[input])
                                                 : keyLabel(m_settings.controls.keys[column][input]);
    if (is_selected && m_listening) {
        label = langText("settings.controls.press");
    }
    painter.text(fitText(label, rect.w - CONTROL_INSET, style), rect.x + CONTROL_INSET, rect.y + (rect.h - style.height) / 2.0f, style);
}
