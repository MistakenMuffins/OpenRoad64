#pragma once
#include <SDL3/SDL.h>

#include <string>

#include "debug/log.hpp"
#include "menu/game_ui.hpp"
#include "menu/menu_art.hpp"
#include "menu/menu_input.hpp"
#include "menu/menu_painter.hpp"
#include "menu/settings_menu.hpp"
#include "picture_scene.hpp"
#include "race_page.hpp"
#include "rom.hpp"
#include "settings/settings.hpp"

enum class LauncherResult {
    OPEN,  // still showing
    START_GAME,
    OPEN_OBJECT_EDITOR,
    OPEN_WORLD_EDITOR,
    OPEN_ANIMATION_MAKER,
#if OR64_DEV_TOOLS
    OPEN_VIEWER,
#endif
    EXIT,
};

// The first screen in the game's own window: start, pick the ROM, settings, exit.
// The caller owns the window and the loop: pass every event to handleEvent(),
// call draw() each frame, and stop once result() isn't OPEN.
//
// A race is shown in the same window. Only one of the two can draw in it, so the launcher's renderer has to go meanwhile.
class Launcher {
public:
    // `art_folder` holds the launcher_*.png pictures; without a background we draw our own road.
    Launcher(SDL_Window* window, SDL_Renderer* renderer, std::string settings_path, const std::string& art_folder);
    ~Launcher();
    Launcher(const Launcher&) = delete;
    Launcher& operator=(const Launcher&) = delete;

    void handleEvent(const SDL_Event& event);
    void draw(float seconds);

    // Forgets everything made with the renderer, before that is destroyed. Nothing may be drawn until there is a new one.
    void dropRenderer();
    void useRenderer(SDL_Renderer* renderer);

    LauncherResult result() const { return m_result; }
    const Settings& settings() const { return m_settings; }
    // With START_GAME: what to ride. A race may change the settings, and who rides in the next one.
    RaceChoices& raceChoices() { return m_race_choices; }
    Settings& settings() { return m_settings; }
    GameUi& ui() { return m_ui; }
    SettingsMenu& settingsMenu() { return m_settings_menu; }
    RacePage& racePage() { return m_race_page; }
    RomStatus romStatus() const { return m_rom_status; }

    // One that can be downloaded: it gets a row of its own. Empty if there is none.
    void setNewerVersion(const std::string& version) { m_newer_version = version; }

    // Shows a line of text under the menu, e.g. after coming back from the game.
    void showMessage(const std::string& message);
#if OR64_DEV_TOOLS
    // OPEN_VIEWER from now on, or a message if there is no ROM.
    void openViewer();
#endif
    // Goes back to the menu after everything but EXIT.
    void reopen() { m_result = LauncherResult::OPEN; }

    // For the test.
    int selectedRow() const { return placeOf(m_selected); }  // of those that are shown
    const std::string& message() const { return m_message; }
    static SDL_FRect rowRect(int place);  // in layout units; from the top, of those that are shown

private:
    void takeRomBesideGame();
    void select(int row);
    void selectNext(int direction);
    bool isShown(int row) const;
    int placeOf(int row) const;
    void activate(int row);
    void openRacePage();
    void startIfWanted();
    void useRom(const std::string& path);
    void openRomDialog();
    int rowAt(float mouse_x, float mouse_y) const;
    void handleMenuEvent(const SDL_Event& event);
    std::string rowLabel(int row) const;
    std::string rowHelp(int row) const;
    void loadPictures();
    SDL_Texture* loadPicture(const std::string& name);
    void countFrame();
    void drawBackground(float width, float scale, float seconds);
    void drawTitle(float scale);
    void drawMenu(float width, float scale);
    void drawContents(float width, float scale, float seconds);

    SDL_Window* m_window;
    SDL_Renderer* m_renderer;
    WindowPlace m_place;
    SDL_Texture* m_canvas = nullptr;
    ScenePictures m_scene;
    SDL_Texture* m_title = nullptr;  // instead of our lettering, or null
    std::string m_art_folder;
    std::string m_settings_path;
    Settings m_settings;
    RaceChoices m_race_choices;
    SettingsMenu m_settings_menu;
    MenuArt m_menu_art;
    GameUi m_ui;
    RacePage m_race_page;
    bool m_has_shown_intro = false;
    MenuInput m_input;
    RomStatus m_rom_status = RomStatus::MISSING;
    LauncherResult m_result = LauncherResult::OPEN;
    int m_selected = 0;
    std::string m_message;
    std::string m_newer_version;
    int m_frame_rate = 0;
    Uint64 m_frames = 0;  // counted since m_frames_since
    Uint64 m_frames_since = 0;
};
