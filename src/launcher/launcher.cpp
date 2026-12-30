#include "launcher.hpp"

#include <algorithm>
#include <sstream>
#include <utility>
#include <vector>

#include "core/lang.hpp"
#include "debug/log.hpp"
#include "menu/menu_style.hpp"
#include "picture_scene.hpp"
#include "program/languages.hpp"
#include "road_scene.hpp"
#include "updates/updates.hpp"

namespace {

enum Row : int {
    ROW_START,
    ROW_ROM,
    ROW_SETTINGS,
#if OR64_DEV_TOOLS
    ROW_VIEWER,
#endif
    ROW_DISCORD,
    ROW_UPDATE,
    ROW_EXIT,
    ROW_COUNT,
};

constexpr float MARGIN = 96.0f;
constexpr float TITLE_TOP = 130.0f;
constexpr SDL_FRect TITLE_PICTURE = {MARGIN, 100.0f, 980.0f, 340.0f};  // a title.png is fitted inside this
constexpr float ROWS_TOP = 470.0f;
constexpr float ROW_HEIGHT = 76.0f;
constexpr float ROW_WIDTH = 560.0f;
constexpr float ROW_TEXT_INSET = 34.0f;
constexpr float HELP_GAP = 24.0f;  // below the last row
constexpr float HELP_LINE_HEIGHT = 32.0f;
constexpr float VERSION_MARGIN = 24.0f;

// Above this height the canvas is drawn at window size; below it at twice the
// size and shrunk, which smooths the edges.
constexpr int SMOOTHING_MAX_HEIGHT = 1440;

// The file dialog may answer on another thread, so it hands the path over as an
// event. data1 is an SDL_strdup'd path, or null if the dialog failed.
Uint32 romChosenEvent() {
    static const Uint32 s_type = SDL_RegisterEvents(1);
    return s_type;
}

// The filter names, which have to stay until the dialog has answered.
struct RomDialog {
    std::string roms = langText("rom.picker.roms");
    std::string all_files = langText("rom.picker.all_files");
    SDL_DialogFileFilter filters[2] = {{roms.c_str(), "z64;n64;v64"}, {all_files.c_str(), "*"}};
};

void SDLCALL onRomChosen(void* dialog, const char* const* files, int) {
    delete static_cast<RomDialog*>(dialog);
    if (files != nullptr && files[0] == nullptr) {
        return;  // cancelled
    }
    SDL_Event event = {};
    event.type = romChosenEvent();
    event.user.data1 = files != nullptr ? SDL_strdup(files[0]) : nullptr;
    if (!SDL_PushEvent(&event)) {
        SDL_free(event.user.data1);
    }
}

// Never the ROM's path: logs get shared, and it can hold the player's name.
RomStatus checkAndLogRom(const std::string& path) {
    const RomStatus status = checkRom(path);
    LOG_INFO("rom", "{}", status == RomStatus::READY          ? "the ROM is ready"
                          : status == RomStatus::NOT_THE_GAME ? "the file isn't Road Rash 64, USA v1.0"
                          : path.empty()                      ? "no ROM chosen yet"
                                                              : "the ROM can't be read or isn't there");
    return status;
}

}  // namespace

Launcher::Launcher(SDL_Window* window, SDL_Renderer* renderer, std::string settings_path,
                   const std::string& art_folder)
    : m_window(window),
      m_renderer(renderer),
      m_place(window, renderer),
      m_art_folder(art_folder),
      m_settings_path(std::move(settings_path)),
      m_settings(loadSettings(m_settings_path)),
      m_settings_menu(m_place, m_settings, m_settings_path, m_race_choices),
      m_menu_art(art_folder, m_settings),
      m_ui(m_settings),
      m_race_page(m_place, m_ui, m_menu_art, m_settings, m_settings_path, m_race_choices) {
    m_settings_menu.setMods(m_ui);
    m_settings_menu.setImporters(m_ui);
    m_ui.setModsHaveChanged([this] { m_race_page.modsHaveChanged(); });
    m_menu_art.useRenderer(renderer);
    m_ui.setLauncherKnowledge(m_menu_art);
    m_ui.setOpenSettings([this] { m_settings_menu.open(m_input.deviceInUse()); });
    m_ui.setQuit([this] { m_result = LauncherResult::EXIT; });
    m_ui.setOpenObjectEditor([this] { m_result = LauncherResult::OPEN_OBJECT_EDITOR; });
    m_ui.setOpenWorldEditor([this] { m_result = LauncherResult::OPEN_WORLD_EDITOR; });
    m_ui.setOpenAnimationMaker([this] { m_result = LauncherResult::OPEN_ANIMATION_MAKER; });
    if (m_settings.language != currentLanguage()) {
        useLanguage(m_settings.language);
    }
    takePlayersFrom(m_settings, m_race_choices);
    m_rom_status = checkAndLogRom(m_settings.rom_path);
    if (m_rom_status != RomStatus::READY) {
        takeRomBesideGame();
    }
    m_selected = m_rom_status == RomStatus::READY ? ROW_START : ROW_ROM;
    loadPictures();
    m_settings_menu.applyAll();
    if (!m_settings.open_launcher && m_rom_status == RomStatus::READY) {
        openRacePage();
    }
}

void Launcher::loadPictures() {
    m_scene.background = loadPicture("launcher_background.png");
    m_scene.rocks_1 = loadPicture("launcher_rocks_1.png");
    m_scene.rocks_2 = loadPicture("launcher_rocks_2.png");
    m_scene.pole = loadPicture("launcher_pole.png");
    m_title = loadPicture("title.png");
}

// No such file is fine; a file that can't be used is worth telling.
SDL_Texture* Launcher::loadPicture(const std::string& name) {
    const std::string path = m_art_folder + "/" + name;
    if (!SDL_GetPathInfo(path.c_str(), nullptr)) {
        return nullptr;
    }
    SDL_Surface* loaded = SDL_LoadPNG(path.c_str());
    SDL_Surface* picture = loaded != nullptr ? SDL_ConvertSurface(loaded, SDL_PIXELFORMAT_RGBA32) : nullptr;
    SDL_DestroySurface(loaded);
    SDL_Texture* texture = nullptr;
    // Premultiplied, or the white that Photoshop leaves under see-through parts shows round the edges.
    if (picture != nullptr && SDL_PremultiplySurfaceAlpha(picture, false)) {
        texture = SDL_CreateTextureFromSurface(m_renderer, picture);
        SDL_SetTextureBlendMode(texture, SDL_BLENDMODE_BLEND_PREMULTIPLIED);
    }
    SDL_DestroySurface(picture);
    if (texture == nullptr) {
        LOG_WARNING("launcher", "couldn't use art/{}", name);
        m_message = langText("launcher.bad_picture", {{"file", "art/" + name}});
    }
    return texture;
}

Launcher::~Launcher() { dropRenderer(); }

void Launcher::dropRenderer() {
    for (SDL_Texture* const texture : {m_title, m_scene.pole, m_scene.rocks_2, m_scene.rocks_1, m_scene.background, m_canvas}) {
        SDL_DestroyTexture(texture);
    }
    m_menu_art.dropRenderer();
    m_title = nullptr;
    m_scene = {};
    m_canvas = nullptr;
    m_renderer = nullptr;
    m_place.useRenderer(nullptr);
}

void Launcher::useRenderer(SDL_Renderer* renderer) {
    m_renderer = renderer;
    m_place.useRenderer(renderer);
    m_menu_art.useRenderer(renderer);
    m_place.setVsync(m_settings.vsync);
    loadPictures();
}

SDL_FRect Launcher::rowRect(int place) {
    return {MARGIN, ROWS_TOP + place * ROW_HEIGHT, ROW_WIDTH, ROW_HEIGHT};
}

void Launcher::select(int row) {
    if (row != m_selected) {
        m_selected = row;
        m_message.clear();
    }
}

void Launcher::selectNext(int direction) {
    int row = m_selected;
    do {
        row = (row + direction + ROW_COUNT) % ROW_COUNT;
    } while (!isShown(row));
    select(row);
}

bool Launcher::isShown(int row) const {
#if OR64_DEV_TOOLS
    if (row == ROW_VIEWER) {
        return m_settings.shows_viewer;
    }
#endif
    return row != ROW_UPDATE || !m_newer_version.empty();
}

int Launcher::placeOf(int row) const {
    int place = 0;
    for (int above = 0; above < row; above++) {
        place += isShown(above) ? 1 : 0;
    }
    return place;
}

// Whoever puts the ROM into the game's folder, where the settings are too, doesn't have to choose it.
void Launcher::takeRomBesideGame() {
    const std::string path = findRomIn(m_settings_path.substr(0, m_settings_path.find_last_of("/\\") + 1));
    if (path.empty()) {
        return;
    }
    LOG_INFO("rom", "found the ROM in the game's folder");
    m_rom_status = RomStatus::READY;
    m_settings.rom_path = path;
    if (!saveSettings(m_settings_path, m_settings)) {
        m_message = langText("settings.not_saved");
    }
}

void Launcher::useRom(const std::string& path) {
    m_settings_menu.close();  // the answer shows on the first screen
    m_race_page.close();
    const RomStatus status = checkAndLogRom(path);
    if (status != RomStatus::READY) {
        // Keep the ROM we had, if any.
        m_message = langText(status == RomStatus::MISSING ? "rom.cant_open" : "rom.wrong_game");
        return;
    }
    m_rom_status = status;
    m_settings.rom_path = path;
    select(ROW_START);
    m_message.clear();
    if (!saveSettings(m_settings_path, m_settings)) {
        m_message = langText("settings.not_saved");
    }
}

void Launcher::openRomDialog() {
    RomDialog* const dialog = new RomDialog;  // onRomChosen() deletes it
    SDL_ShowOpenFileDialog(onRomChosen, dialog, m_window, dialog->filters, 2, nullptr, false);
}

void Launcher::activate(int row) {
    m_message.clear();
    switch (row) {
    case ROW_START:
        openRacePage();
        break;
    case ROW_ROM:
        openRomDialog();
        break;
    case ROW_SETTINGS:
        m_settings_menu.open(m_input.deviceInUse());
        break;
#if OR64_DEV_TOOLS
    case ROW_VIEWER:
        openViewer();
        break;
#endif
    case ROW_DISCORD:
        m_message = m_settings_menu.openPage(DISCORD_INVITE);
        break;
    case ROW_UPDATE:
        m_message = m_settings_menu.openPage(RELEASES_PAGE);
        break;
    case ROW_EXIT:
        m_result = LauncherResult::EXIT;
        break;
    }
}

void Launcher::openRacePage() {
    if (m_rom_status != RomStatus::READY) {
        m_message = langText("launcher.start.refused");
    } else if (!m_race_page.open(m_settings.rom_path)) {
        m_message = langText("rom.cant_open");
    } else if (!std::exchange(m_has_shown_intro, true)) {
        m_race_page.showIntro();
    }
}

void Launcher::startIfWanted() {
    if (m_race_page.takeStart() || m_race_page.wantsReplay()) {
        m_result = LauncherResult::START_GAME;
    }
}

void Launcher::showMessage(const std::string& message) {
    m_message = message;
    m_race_page.showMessage(message);
}

#if OR64_DEV_TOOLS
void Launcher::openViewer() {
    if (m_rom_status == RomStatus::READY) {
        m_result = LauncherResult::OPEN_VIEWER;
    } else {
        m_message = langText("launcher.start.refused");
    }
}
#endif

int Launcher::rowAt(float mouse_x, float mouse_y) const {
    const SDL_FPoint mouse = m_place.toLayout(mouse_x, mouse_y);
    for (int row = 0; row < ROW_COUNT; row++) {
        const SDL_FRect rect = rowRect(placeOf(row));
        if (isShown(row) && SDL_PointInRectFloat(&mouse, &rect)) {
            return row;
        }
    }
    return -1;
}

void Launcher::handleEvent(const SDL_Event& event) {
    if (event.type == romChosenEvent()) {
        char* path = static_cast<char*>(event.user.data1);
        if (path != nullptr) {
            useRom(path);
            SDL_free(path);
        } else {
            m_message = langText("rom.picker_failed");
        }
        return;
    }
    switch (event.type) {
    case SDL_EVENT_QUIT:
        m_result = LauncherResult::EXIT;
        return;
    case SDL_EVENT_DROP_FILE:
        useRom(event.drop.data);
        return;
    case SDL_EVENT_GAMEPAD_ADDED:
        SDL_OpenGamepad(event.gdevice.which);
        return;
    case SDL_EVENT_GAMEPAD_REMOVED:
        SDL_CloseGamepad(SDL_GetGamepadFromID(event.gdevice.which));
        return;
    case SDL_EVENT_KEY_DOWN:
        if (event.key.key == SDLK_F11) {
            if (!event.key.repeat) {
                m_settings_menu.toggleFullscreen();
            }
            return;
        }
        break;
    default:
        break;
    }

    if (m_settings_menu.isOpen()) {
        m_settings_menu.handleEvent(event);
        if (m_settings_menu.wantsQuit()) {
            m_result = LauncherResult::EXIT;
        }
    } else if (opensSettings(event)) {
        m_input.noticeDevice(event);
        m_settings_menu.open(m_input.deviceInUse());
    } else if (m_race_page.isOpen()) {
        m_race_page.handleEvent(event);
        startIfWanted();
    } else {
        handleMenuEvent(event);
    }
}

void Launcher::handleMenuEvent(const SDL_Event& event) {
    const MenuPress press = m_input.read(event);
    if (MenuInput::isTremble(event)) {
        return;
    }
    if (!isShown(m_selected)) {  // the settings have just taken it away
        select(ROW_SETTINGS);
    }
    if (press.action == MenuAction::UP) {
        selectNext(-1);
    } else if (press.action == MenuAction::DOWN) {
        selectNext(1);
    } else if (press.action == MenuAction::CONFIRM && !press.repeat) {
        activate(m_selected);
    } else if (press.action == MenuAction::BACK) {
        m_message.clear();
    } else if (event.type == SDL_EVENT_MOUSE_MOTION) {
        const int row = rowAt(event.motion.x, event.motion.y);
        if (row >= 0) {
            select(row);
        }
    } else if (event.type == SDL_EVENT_MOUSE_BUTTON_DOWN && event.button.button == SDL_BUTTON_LEFT) {
        const int row = rowAt(event.button.x, event.button.y);
        if (row >= 0) {
            select(row);
            activate(row);
        }
    }
}

std::string Launcher::rowLabel(int row) const {
    switch (row) {
    case ROW_START:
        return langText("launcher.start");
    case ROW_ROM:
        return langText(m_rom_status == RomStatus::READY ? "launcher.rom.change" : "launcher.rom.choose");
    case ROW_SETTINGS:
        return langText("launcher.settings");
#if OR64_DEV_TOOLS
    case ROW_VIEWER:
        return langText("launcher.viewer");
#endif
    case ROW_DISCORD:
        return langText("launcher.discord");
    case ROW_UPDATE:
        return langText("launcher.update", {{"version", m_newer_version}});
    default:
        return langText("launcher.exit");
    }
}

std::string Launcher::rowHelp(int row) const {
    switch (row) {
    case ROW_START:
        return langText(m_rom_status == RomStatus::READY ? "launcher.start.ready" : "launcher.start.needs_rom");
    case ROW_ROM:
        return langText("launcher.rom.help");
#if OR64_DEV_TOOLS
    case ROW_VIEWER:
        return langText("launcher.viewer.help");
#endif
    case ROW_DISCORD:
        return langText("launcher.discord.help");
    case ROW_UPDATE:
        return langText("launcher.update.help");
    default:
        return "";
    }
}

void Launcher::drawBackground(float width, float scale, float seconds) {
    if (m_scene.background != nullptr) {
        drawPictureScene(m_renderer, m_scene, width, scale, seconds);
    } else {
        drawRoadScene(m_renderer, width, scale, seconds);
    }
}

void Launcher::drawTitle(float scale) {
    if (m_title != nullptr) {
        const float fit = std::min(TITLE_PICTURE.w / m_title->w, TITLE_PICTURE.h / m_title->h) * scale;
        const SDL_FRect place = {TITLE_PICTURE.x * scale, TITLE_PICTURE.y * scale, m_title->w * fit, m_title->h * fit};
        SDL_RenderTexture(m_renderer, m_title, nullptr, &place);
        return;
    }
    // Our lettering: "OPEN ROAD" on two lines, with a big red 64 beside them. It is the game's name,
    // so it is the same in every language.
    const TextStyle title = {118.0f, 27.0f, 0.16f, CREAM};
    const TextStyle number = {272.0f, 46.0f, 0.16f, RED};
    drawText(m_renderer, "Open", MARGIN + 14.0f, TITLE_TOP, title, scale);
    drawText(m_renderer, "Road", MARGIN + 14.0f, TITLE_TOP + 154.0f, title, scale);
    const float words_width = std::max(textWidth("Open", title), textWidth("Road", title));
    drawText(m_renderer, "64", MARGIN + 80.0f + words_width, TITLE_TOP, number, scale);
}

void Launcher::drawMenu(float width, float scale) {
    ScreenPainter painter(m_renderer, scale);
    drawTitle(scale);
    for (int row = 0; row < ROW_COUNT; row++) {
        if (!isShown(row)) {
            continue;
        }
        const SDL_FRect rect = rowRect(placeOf(row));
        const bool selected = row == m_selected;
        const bool needs_rom = row != ROW_ROM && row != ROW_SETTINGS && row != ROW_DISCORD && row != ROW_UPDATE && row != ROW_EXIT;
        const bool usable = !needs_rom || m_rom_status == RomStatus::READY;
        if (selected) {
            painter.highlight(rect);
        }
        const TextStyle style = {34.0f, 5.5f, 0.0f, !usable ? UNUSABLE : selected || row == ROW_UPDATE ? CREAM : DIM};
        painter.text(rowLabel(row), rect.x + ROW_TEXT_INSET, rect.y + (rect.h - style.height) / 2.0f, style);
    }
    const bool has_message = !m_message.empty();
    const TextStyle help = {19.0f, 2.8f, 0.0f, has_message ? CREAM : DIM};
    const float left = MARGIN + ROW_TEXT_INSET;
    painter.lines(has_message ? m_message : rowHelp(m_selected), left, rowRect(placeOf(ROW_COUNT)).y + HELP_GAP, width - left - MARGIN, HELP_LINE_HEIGHT, help);
    const TextStyle version = {17.0f, 2.6f, 0.0f, DIM};
    painter.textRight(langText("launcher.version", {{"version", OR64_VERSION}}), width - VERSION_MARGIN,
                      SCREEN_HEIGHT - VERSION_MARGIN - version.height, version);
}

// Twice a second is often enough to read.
void Launcher::countFrame() {
    m_frames++;
    const Uint64 now = SDL_GetTicks();
    const Uint64 passed = now - m_frames_since;
    if (passed >= 500) {
        m_frame_rate = static_cast<int>((m_frames * 1000 + passed / 2) / passed);
        m_frames = 0;
        m_frames_since = now;
    }
}

void Launcher::drawContents(float width, float scale, float seconds) {
    // A picture may be partly see-through, so start from black.
    SDL_SetRenderDrawColorFloat(m_renderer, 0.0f, 0.0f, 0.0f, 1.0f);
    SDL_RenderClear(m_renderer);
    SDL_SetRenderDrawBlendMode(m_renderer, SDL_BLENDMODE_BLEND);
    const auto draw_background = [&] { drawBackground(width, scale, seconds); };
    ScreenPainter painter(m_renderer, scale, &m_menu_art);
    if (m_settings_menu.isOpen()) {
        draw_background();
        m_settings_menu.draw(painter);
    } else if (m_race_page.isOpen()) {
        m_race_page.draw(painter, draw_background);
    } else {
        draw_background();
        drawMenu(width, scale);
    }
    if (m_settings.show_frame_rate) {
        const std::string text = std::to_string(m_frame_rate);
        const TextStyle style = {19.0f, 3.1f, 0.0f, CREAM};
        painter.textRight(text, width - 16.0f, 14.0f, style);
    }
}

void Launcher::draw(float seconds) {
    int width = 0;
    int height = 0;
    SDL_GetCurrentRenderOutputSize(m_renderer, &width, &height);
    if (width <= 0 || height <= 0) {
        return;
    }
    countFrame();
    m_settings_menu.update();
    m_race_page.update(SDL_GetTicksNS(), !m_settings_menu.isOpen());
    startIfWanted();  // online the host starts it
    const int detail = height <= SMOOTHING_MAX_HEIGHT ? 2 : 1;
    if (m_canvas == nullptr || m_canvas->w != width * detail || m_canvas->h != height * detail) {
        SDL_DestroyTexture(m_canvas);
        m_canvas = SDL_CreateTexture(m_renderer, SDL_PIXELFORMAT_RGBA32, SDL_TEXTUREACCESS_TARGET, width * detail,
                                     height * detail);
    }
    // Without a canvas (out of graphics memory) draw straight to the window.
    const float scale = height / SCREEN_HEIGHT * (m_canvas != nullptr ? detail : 1);
    SDL_Texture* const window_target = SDL_GetRenderTarget(m_renderer);
    if (m_canvas != nullptr) {
        SDL_SetRenderTarget(m_renderer, m_canvas);
    }
    drawContents(width * SCREEN_HEIGHT / height, scale, seconds);
    if (m_canvas != nullptr) {
        SDL_SetRenderTarget(m_renderer, window_target);
        SDL_RenderTexture(m_renderer, m_canvas, nullptr, nullptr);
    }
}
