// The page before a race, as the program sees it: what is chosen there, and the online game. How it looks and which rows it
// has is in mods/base/menus/race.lua, which gets at all of this with setup.* and online.*. It is drawn over the launcher's
// scene, like the settings.
#pragma once

#include <functional>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "game/world.hpp"
#include "menu/game_ui.hpp"
#include "menu/menu_painter.hpp"
#include "menu/script_menu.hpp"
#include "online/online_game.hpp"
#include "settings/race_choices.hpp"
#include "settings/settings.hpp"

class RacePage {
public:
    // Before `ui` loads its scripts. Has the settings, because it remembers names and addresses there.
    // The choices are also the settings menu's, which shows and changes the players and their devices, too.
    RacePage(MenuPlace& place, GameUi& ui, Settings& settings, std::string settings_path, RaceChoices& choices);

    // Reads the tracks and bikes from the ROM the first time. False if that can't be done.
    bool open(const std::string& rom_path);
    void close();
    bool isOpen() const { return m_menu.isOpen(); }
    bool takeStart() { return std::exchange(m_wants_start, false); }  // the player wants to ride now

    // Every picture: hears what the others in an online game say.
    void update(Uint64 now_ns);
    OnlineGame* online() { return m_online.get(); }  // null while the players are on their own
    // The race's picture has been left.
    void raceLeft();
    void leaveOnline();

    void handleEvent(const SDL_Event& event);
    void draw(MenuPainter& painter) { m_menu.draw(painter); }
    void showMessage(const std::string& message) { m_menu.showMessage(message); }

    // For the test. Rectangles are in layout units.
    std::vector<MenuRow> rows() { return m_menu.rows(); }
    int selectedRow() { return m_menu.selectedRow(); }
    SDL_FRect rowRect(int row) { return m_menu.rowRect(row); }
    SDL_FRect valueRect(int row) { return m_menu.valueRect(row); }
    SDL_FRect closeRect() const { return m_menu.closeRect(); }

private:
    struct TrackChoice {
        TextId id;
        std::string name_key;
        bool is_circuit = false;
        float length = 0;  // in metres; of a circuit one lap
    };
    struct BikeChoice {
        TextId id;
        std::string name_key;
        bool is_cruiser = false;
    };

    void addSetupFunctions();
    void addPlayerFunctions();
    void addOnlineFunctions();
    void add(const char* module, const char* name, UiUse use, std::function<UiValue(const UiArgs&)> run);
    void savePlayers();                     // how many they are, and their devices
    PlayerChoice& playerOf(const UiArgs& args);  // the first argument, which counts from 1

    std::string goOnline(bool as_host);  // the problem, if there is one
    const TrackChoice& track() const { return m_tracks[m_track]; }
    void chooseTrack(std::size_t track);

    GameUi& m_ui;
    Settings& m_settings;
    std::string m_settings_path;
    std::unique_ptr<OnlineGame> m_online;
    bool m_has_hosts_mods = false;  // in m_ui
    std::string m_rom_path;         // of the lists
    std::vector<TrackChoice> m_tracks;
    std::vector<BikeChoice> m_bikes;
    RaceChoices& m_choices;
    std::size_t m_track = 0;
    ScriptMenu m_menu;
    bool m_wants_start = false;
    bool m_is_unsaved = false;  // the players couldn't be saved, which nobody has been told yet
};
