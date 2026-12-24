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
enum Column : int { COLUMN_KEYBOARD, COLUMN_GAMEPAD, COLUMN_COUNT };

constexpr const char* TAB_KEYS[TAB_COUNT] = {"settings.tabs.gameplay", "settings.tabs.graphics",
                                             "settings.tabs.controls", "settings.tabs.audio", "settings.tabs.mods"};

// The panel fits a 4:3 screen, and is centred on wider ones. All x below are from its left side.
constexpr float PANEL_WIDTH = 1248.0f;
constexpr float TABS_TOP = 44.0f;
constexpr float TABS_HEIGHT = 74.0f;
constexpr float TAB_WIDTH = 234.0f;
constexpr float TEXT_INSET = 34.0f;
constexpr float VALUE_LEFT = 640.0f;
constexpr float VALUE_WIDTH = PANEL_WIDTH - VALUE_LEFT;
constexpr float ARROW_WIDTH = 50.0f;  // the < and > at both ends of a value
constexpr float HELP_TOP = 992.0f;

constexpr float ROWS_TOP = 156.0f;
constexpr float ROW_HEIGHT = 70.0f;
constexpr TextStyle ROW_TEXT = {27.0f, 4.4f};

// Controls has far more rows, so they are smaller, and columns with names above them.
constexpr float CONTROL_ROWS_TOP = 190.0f;
constexpr float CONTROL_ROW_HEIGHT = 39.0f;
constexpr TextStyle CONTROL_TEXT = {19.0f, 3.1f};
constexpr float COLUMN_NAMES_TOP = 150.0f;
constexpr float COLUMN_LEFT[COLUMN_COUNT] = {410.0f, 790.0f};
constexpr float COLUMN_WIDTH[COLUMN_COUNT] = {360.0f, PANEL_WIDTH - 790.0f};

constexpr float VOLUME_LEFT = VALUE_LEFT + ARROW_WIDTH;
constexpr float VOLUME_STEP = 40.0f;

const std::vector<SDL_Point> WINDOW_SIZES = {{1024, 768},  {1280, 720},  {1280, 960},  {1600, 900},
                                             {1920, 1080}, {2560, 1080}, {2560, 1440}, {3440, 1440}, {3840, 2160}};

std::string sizeLabel(int width, int height) {
    return std::to_string(width) + " x " + std::to_string(height);
}

std::string onOff(bool on) {
    return langText(on ? "settings.on" : "settings.off");
}

// Cuts text that is too long, such as a sound device's name.
std::string fitText(std::string text, float width, const TextStyle& style) {
    if (textWidth(text, style) <= width) {
        return text;
    }
    while (!text.empty() && textWidth(text + "...", style) > width) {
        const char* end = text.c_str() + text.size();
        SDL_StepBackUTF8(text.c_str(), &end);  // a letter can be several bytes
        text.resize(end - text.c_str());
    }
    return text + "...";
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

SettingsMenu::SettingsMenu(SDL_Window* window, SDL_Renderer* renderer, Settings& settings, std::string settings_path)
    : m_window(window), m_renderer(renderer), m_settings(settings), m_settings_path(std::move(settings_path)) {}

void SettingsMenu::applyAll() {
    applyBackgroundInput();
    applyWindowSize();
    SDL_SetRenderVSync(m_renderer, m_settings.vsync ? 1 : 0);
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
}

void SettingsMenu::save() {
    if (!saveSettings(m_settings_path, m_settings)) {
        m_message = langText("settings.not_saved");
    }
}

// ---- What is on each tab ----

std::vector<SettingsRow> SettingsMenu::rows() {
    switch (m_tab) {
    case TAB_GAMEPLAY:
        return gameplayRows();
    case TAB_GRAPHICS:
        return graphicsRows();
    case TAB_CONTROLS:
        return controlsRows();
    case TAB_AUDIO:
        return audioRows();
    default:
        return {{RowKind::UNUSABLE, langText("settings.mods.none_yet"), "", langText("settings.mods.none_yet.help"),
                 {}}};
    }
}

SettingsRow SettingsMenu::onOffRow(const char* label_key, bool Settings::*setting, const char* help_key) {
    return {RowKind::CHOICE, langText(label_key), onOff(m_settings.*setting), langText(help_key),
            [this, setting](int) { m_settings.*setting = !(m_settings.*setting); }};
}

SettingsRow SettingsMenu::choiceRow(const char* label_key, int Settings::*setting,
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

std::vector<SettingsRow> SettingsMenu::gameplayRows() {
    SettingsRow slots = {RowKind::CHOICE, langText("settings.gameplay.save_slots"),
                         std::to_string(m_settings.save_slots), langText("settings.gameplay.save_slots.help"),
                         [this](int direction) {
                             const int slot = m_settings.save_slots - 1 + direction + SAVE_SLOTS_MAX;
                             m_settings.save_slots = slot % SAVE_SLOTS_MAX + 1;
                         }};
    return {
        onOffRow("settings.gameplay.open_launcher", &Settings::open_launcher, "settings.gameplay.open_launcher.help"),
        onOffRow("settings.gameplay.background_input", &Settings::background_input,
                 "settings.gameplay.background_input.help"),
        onOffRow("settings.gameplay.keep_bugs", &Settings::keep_bugs, "settings.gameplay.keep_bugs.help"),
        std::move(slots),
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
SettingsRow SettingsMenu::languageRow() {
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

std::vector<SettingsRow> SettingsMenu::graphicsRows() {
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
SettingsRow SettingsMenu::windowSizeRow() {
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

std::vector<SettingsRow> SettingsMenu::controlsRows() {
    std::vector<SettingsRow> rows;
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

std::vector<SettingsRow> SettingsMenu::audioRows() {
    return {
        {RowKind::VOLUME, langText("settings.audio.volume"), "", langText("settings.audio.volume.help"),
         [this](int direction) { m_settings.volume = std::clamp(m_settings.volume + direction, 0, VOLUME_MAX); }},
        speakersRow(),
        onOffRow("settings.audio.background_sound", &Settings::background_sound,
                 "settings.audio.background_sound.help"),
    };
}

SettingsRow SettingsMenu::speakersRow() {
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
    if (SDL_SetRenderVSync(m_renderer, vsync ? 1 : 0)) {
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
    m_row = 0;
    m_column = COLUMN_KEYBOARD;
    m_message.clear();
}

// Up from the first row is the tab bar, and up from there the last row.
void SettingsMenu::moveRow(int direction) {
    const std::vector<SettingsRow> all_rows = rows();
    const int places = static_cast<int>(all_rows.size()) + 1;
    do {
        m_row = (m_row + 1 + direction + places) % places - 1;
    } while (m_row != ON_TABS && all_rows[m_row].kind == RowKind::HEADING);
    m_message.clear();
}

void SettingsMenu::confirm() {
    if (m_row == ON_TABS) {
        moveRow(1);
        return;
    }
    const SettingsRow row = rows()[m_row];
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
    const SettingsRow row = rows()[m_row];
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
        } else if (m_column == COLUMN_KEYBOARD && *SDL_GetScancodeName(event.key.scancode) != '\0') {
            bindKey(m_settings.controls, m_row, event.key.scancode);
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
        if (m_column == COLUMN_KEYBOARD) {
            goBack();
            return true;
        }
        pad.button = static_cast<SDL_GamepadButton>(event.gbutton.button);
        break;
    case SDL_EVENT_GAMEPAD_AXIS_MOTION:
        if (m_column == COLUMN_KEYBOARD || std::abs(static_cast<int>(event.gaxis.value)) <= STICK_PUSHED) {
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
        const SDL_FPoint mouse = mouseToLayout(m_window, event.motion.x, event.motion.y);
        m_dragging_volume = m_dragging_volume && (event.motion.state & SDL_BUTTON_LMASK) != 0;
        if (m_dragging_volume) {
            setVolumeWithMouse(mouse);
        } else {
            pointAt(mouse);
        }
    } else if (event.type == SDL_EVENT_MOUSE_BUTTON_DOWN && event.button.button == SDL_BUTTON_LEFT) {
        click(mouseToLayout(m_window, event.button.x, event.button.y));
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
    const std::vector<SettingsRow> all_rows = rows();
    for (int row = 0; row < static_cast<int>(all_rows.size()); row++) {
        const SDL_FRect rect = rowRect(row);
        if (all_rows[row].kind == RowKind::HEADING || !SDL_PointInRectFloat(&mouse, &rect)) {
            continue;
        }
        if (row != m_row) {
            m_row = row;
            m_message.clear();
        }
        if (all_rows[row].kind == RowKind::CONTROL) {
            m_column = mouse.x < controlRect(row, COLUMN_GAMEPAD).x ? COLUMN_KEYBOARD : COLUMN_GAMEPAD;
        }
        return true;
    }
    return false;
}

void SettingsMenu::click(SDL_FPoint mouse) {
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
        } else if (kind == RowKind::CHOICE && mouse.x >= value_left && mouse.x < value_left + ARROW_WIDTH) {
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
    int width = 0;
    int height = 0;
    SDL_GetWindowSize(m_window, &width, &height);
    return height > 0 ? std::max((width * SCREEN_HEIGHT / height - PANEL_WIDTH) / 2.0f, 0.0f) : 0.0f;
}

SDL_FRect SettingsMenu::tabRect(int tab) const {
    return {panelLeft() + tab * TAB_WIDTH, TABS_TOP, TAB_WIDTH, TABS_HEIGHT};
}

SDL_FRect SettingsMenu::closeRect() const {
    const float left = int(TAB_COUNT) * TAB_WIDTH;
    return {panelLeft() + left, TABS_TOP, PANEL_WIDTH - left, TABS_HEIGHT};
}

SDL_FRect SettingsMenu::rowRect(int row) const {
    if (m_tab == TAB_CONTROLS) {
        return {panelLeft(), CONTROL_ROWS_TOP + row * CONTROL_ROW_HEIGHT, PANEL_WIDTH, CONTROL_ROW_HEIGHT};
    }
    return {panelLeft(), ROWS_TOP + row * ROW_HEIGHT, PANEL_WIDTH, ROW_HEIGHT};
}

SDL_FRect SettingsMenu::valueRect(int row) const {
    const SDL_FRect rect = rowRect(row);
    if (m_tab == TAB_CONTROLS) {
        // Under the keyboard column, with the text lined up.
        const float left = COLUMN_LEFT[COLUMN_KEYBOARD] + TEXT_INSET - ARROW_WIDTH;
        return {rect.x + left, rect.y, COLUMN_WIDTH[COLUMN_KEYBOARD], rect.h};
    }
    return {rect.x + VALUE_LEFT, rect.y, VALUE_WIDTH, rect.h};
}

SDL_FRect SettingsMenu::controlRect(int input, int column) const {
    const SDL_FRect row = rowRect(input);
    return {row.x + COLUMN_LEFT[column], row.y, COLUMN_WIDTH[column], row.h};
}

int SettingsMenu::findRow(const std::string& label) {
    const std::vector<SettingsRow> all_rows = rows();
    for (int row = 0; row < static_cast<int>(all_rows.size()); row++) {
        if (all_rows[row].label == label) {
            return row;
        }
    }
    return -1;
}

void SettingsMenu::draw(float width, float scale) {
    fillRect(m_renderer, {0.0f, 0.0f, width, SCREEN_HEIGHT}, {0.03f, 0.015f, 0.015f, 0.80f}, scale);
    drawTabs(scale);

    const float left = panelLeft();
    if (m_tab == TAB_CONTROLS) {
        TextStyle style = CONTROL_TEXT;
        style.color = RED;
        drawMenuText(m_renderer, "N64", left + TEXT_INSET, COLUMN_NAMES_TOP, style, scale);
        drawMenuText(m_renderer, langText("settings.controls.keyboard"),
                     left + COLUMN_LEFT[COLUMN_KEYBOARD] + TEXT_INSET, COLUMN_NAMES_TOP, style, scale);
        drawMenuText(m_renderer, langText("settings.controls.gamepad"),
                     left + COLUMN_LEFT[COLUMN_GAMEPAD] + TEXT_INSET, COLUMN_NAMES_TOP, style, scale);
    }
    const std::vector<SettingsRow> all_rows = rows();
    for (int row = 0; row < static_cast<int>(all_rows.size()); row++) {
        drawRow(all_rows[row], row, scale);
    }

    std::string help = m_row == ON_TABS ? langText("settings.tabs.help") : all_rows[m_row].help;
    if (m_listening) {
        help = langText(m_column == COLUMN_KEYBOARD ? "settings.controls.press_key" : "settings.controls.press_button");
    }
    const bool has_message = !m_message.empty();
    drawMenuText(m_renderer, has_message ? m_message : help, left + TEXT_INSET, HELP_TOP,
                 {19.0f, 2.8f, 0.0f, has_message ? CREAM : DIM}, scale);
}

void SettingsMenu::drawTabs(float scale) {
    const float left = panelLeft();
    fillRect(m_renderer, {left, TABS_TOP + TABS_HEIGHT - 2.0f, PANEL_WIDTH, 2.0f}, {DIM.r, DIM.g, DIM.b, 0.5f}, scale);
    for (int tab = 0; tab <= TAB_COUNT; tab++) {
        const bool is_close = tab == TAB_COUNT;
        const SDL_FRect rect = is_close ? closeRect() : tabRect(tab);
        const bool is_open = tab == m_tab;
        if (is_open && m_row == ON_TABS) {
            fillRect(m_renderer, rect, {RED.r, RED.g, RED.b, 0.5f}, scale);
        } else if (tab == m_pointed_tab) {
            fillRect(m_renderer, rect, {RED.r, RED.g, RED.b, 0.24f}, scale);
        }
        if (is_open) {
            fillRect(m_renderer, {rect.x, rect.y + rect.h - 6.0f, rect.w, 6.0f}, RED, scale);
        }
        const std::string label = is_close ? "X" : langText(TAB_KEYS[tab]);
        const TextStyle style = {25.0f, 4.4f, 0.0f, is_open || tab == m_pointed_tab ? CREAM : DIM};
        drawMenuText(m_renderer, label, rect.x + (rect.w - textWidth(label, style)) / 2.0f,
                     rect.y + (rect.h - style.height) / 2.0f, style, scale);
    }
}

void SettingsMenu::drawRow(const SettingsRow& row, int index, float scale) {
    const SDL_FRect rect = rowRect(index);
    const bool selected = index == m_row;
    if (selected) {
        drawHighlight(m_renderer, rect, scale);
    }
    TextStyle style = m_tab == TAB_CONTROLS ? CONTROL_TEXT : ROW_TEXT;
    style.color = selected ? CREAM : DIM;
    if (row.kind == RowKind::UNUSABLE) {
        style.color = UNUSABLE;
    } else if (row.kind == RowKind::HEADING) {
        style.color = RED;
    }
    const float text_top = rect.y + (rect.h - style.height) / 2.0f;
    drawMenuText(m_renderer, row.label, rect.x + TEXT_INSET, text_top, style, scale);

    const SDL_FRect value = valueRect(index);
    const float value_width = value.w - ARROW_WIDTH * 2.0f;
    const std::string text = fitText(row.value, value_width, style);
    drawMenuText(m_renderer, text, value.x + ARROW_WIDTH, text_top, style, scale);
    if (selected && row.kind == RowKind::CHOICE) {
        drawMenuText(m_renderer, "<", value.x + 14.0f, text_top, style, scale);
        drawMenuText(m_renderer, ">", value.x + ARROW_WIDTH + textWidth(text, style) + 22.0f, text_top, style, scale);
    }
    if (row.kind == RowKind::VOLUME) {
        drawVolume(rect, style.color, scale);
    } else if (row.kind == RowKind::CONTROL) {
        drawControl(index, COLUMN_KEYBOARD, style, scale);
        drawControl(index, COLUMN_GAMEPAD, style, scale);
    }
}

// Ten bars, taller to the right.
void SettingsMenu::drawVolume(const SDL_FRect& area, SDL_FColor color, float scale) {
    constexpr float BAR_WIDTH = 28.0f;
    constexpr float EDGE = 3.0f;
    const float bottom = area.y + area.h / 2.0f + 17.0f;
    for (int i = 0; i < VOLUME_MAX; i++) {
        const float height = 12.0f + 22.0f * (i + 1) / VOLUME_MAX;
        const SDL_FRect bar = {area.x + VOLUME_LEFT + i * VOLUME_STEP, bottom - height, BAR_WIDTH, height};
        fillRect(m_renderer, {bar.x - EDGE, bar.y - EDGE, bar.w + EDGE * 2.0f, bar.h + EDGE * 2.0f}, OUTLINE, scale);
        const SDL_FColor empty = {color.r * 0.3f, color.g * 0.3f, color.b * 0.3f, 1.0f};
        fillRect(m_renderer, bar, i < m_settings.volume ? color : empty, scale);
    }
}

void SettingsMenu::drawControl(int input, int column, TextStyle style, float scale) {
    const SDL_FRect rect = controlRect(input, column);
    const bool selected = input == m_row && column == m_column;
    if (selected) {
        fillRect(m_renderer, rect, {RED.r, RED.g, RED.b, m_listening ? 0.9f : 0.5f}, scale);
    } else {
        style.color = DIM;
    }
    std::string label = column == COLUMN_KEYBOARD ? keyLabel(m_settings.controls.keys[input])
                                                  : padLabel(m_settings.controls.pad[input]);
    if (selected && m_listening) {
        label = langText("settings.controls.press");
    }
    drawMenuText(m_renderer, label, rect.x + TEXT_INSET, rect.y + (rect.h - style.height) / 2.0f, style, scale);
}
