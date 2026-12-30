// The main game's menus, as the program sees them: what is chosen there for the next race, and the online game. The pages
// themselves are in mods/base/menus, which get at all of this with setup.*, online.* and settings.*.
#pragma once

#include <array>
#include <filesystem>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "assets/ride_tuning.hpp"
#include "big_game_page.hpp"
#include "game/world.hpp"
#include "menu/game_ui.hpp"
#include "menu/menu_art.hpp"
#include "menu/menu_painter.hpp"
#include "menu/script_menu.hpp"
#include "net/game_search.hpp"
#include "online/online_game.hpp"
#include "replay/replay_file.hpp"
#include "settings/race_choices.hpp"
#include "settings/settings.hpp"
#include "worlds/world_file.hpp"

class RacePage {
public:
    // Before `ui` loads its scripts. Has the settings, because it remembers names and addresses there.
    // The choices are also the settings menu's, which shows and changes the players and their devices, too.
    RacePage(MenuPlace& place, GameUi& ui, MenuArt& art, Settings& settings, std::string settings_path, RaceChoices& choices);

    // Reads the tracks and bikes from the ROM the first time. False if that can't be done.
    bool open(const std::string& rom_path);
    // Mods have other worlds now, so there are other tracks.
    void worldHasChanged(const Content& content);
    void modsHaveChanged();  // the player has switched some on or off
    void showIntro();  // over the main menu: the title, and before it the logos unless the player skips them
    void close();
    bool isOpen() const { return m_menu.isOpen(); }
    // The page that covers the loading of a race. It stays until the player goes on, or has had the time to read it.
    void beginLoading();
    void endLoading() { m_is_loading = false; }
    bool isLoadingShown() const;
    void closeLoading();
    bool takeStart() { return std::exchange(m_wants_start, false); }  // the player wants to ride now

    // Every race is kept until the next one, to be watched again on the page for that, and to be saved there.
    void keepReplay(std::shared_ptr<const Replay> replay);
    struct WantedReplay {
        std::shared_ptr<const Replay> replay;
        bool is_only_crashes = false;
    };
    // One that the player wants to watch now; without a replay there is none.
    WantedReplay takeReplay() { return std::exchange(m_wanted_replay, {}); }
    bool wantsReplay() const { return m_wanted_replay.replay != nullptr; }

    // Every picture: hears what the others in an online game say. `is_seen`: the page isn't behind the settings.
    void update(Uint64 now_ns, bool is_seen = true);
    OnlineGame* online() { return m_online.get(); }  // null while the players are on their own
    // The race's picture has been left. `player`: the first one here as he was then, or null if there was no race.
    // `has_ended`: the race was over, and the player hasn't left it before.
    void raceLeft(const Rider* player, bool has_ended = false, bool has_given_up = false);  // given up: quit after the start
    void leaveOnline();

    void handleEvent(const SDL_Event& event);
    void draw(MenuPainter& painter, const std::function<void()>& draw_behind) { m_menu.draw(painter, draw_behind); }
    void showMessage(const std::string& message) { m_menu.showMessage(message); }

    // For the test. Rectangles are in layout units.
    std::vector<MenuRow> rows() { return m_menu.rows(); }
    int selectedRow() { return m_menu.selectedRow(); }
    SDL_FRect rowRect(int row) { return m_menu.rowRect(row); }
    SDL_FRect valueRect(int row) { return m_menu.valueRect(row); }
    SDL_FRect closeRect() const { return m_menu.closeRect(); }
    std::optional<SDL_FRect> hintRect(bool is_back) { return m_menu.hintRect(is_back); }
    std::string openId() { return m_menu.openId(); }  // of the menu that is shown
    std::string selectedKey() const { return m_ui.scripts().openMenus().empty() ? "" : m_ui.scripts().openMenus().back().selected; }  // its row

private:
    struct TrackChoice {
        TextId id;
        std::string name_key;
        bool is_circuit = false;
        float length = 0;  // in metres; of a circuit one lap
        TextId map;        // of a mod; nothing: the original's
        std::optional<WorldRace> own_race = {};  // one that somebody has made in the World Editor
    };
    struct MapChoice {
        TextId id;  // its picture has the same
        std::string name;
        bool has_picture = false;
    };
    struct BikeChoice {
        TextId id;
        std::string name_key;
        bool is_cruiser = false;
        BikeStats stats;
    };

    void addSetupFunctions();
    void addPlayerFunctions();
    void addOnlineFunctions();
    void addSettingFunctions();
    void addTitleFunctions();
    void addReplayFunctions();
    std::string watchReplay(const UiArgs& args, bool is_only_crashes);  // the problem, if there is one
    void startDemo();
    void demoLeft(bool has_ended);
    void openPagesAfterRace(const Rider* player, bool has_ended, bool has_given_up);
    void add(const char* module, const char* name, UiUse use, std::function<UiValue(const UiArgs&)> run);
    void savePlayers();                     // how many they are, and their devices
    PlayerChoice& playerOf(const UiArgs& args);  // the first argument, which counts from 1

    std::string goOnline(bool as_host, const std::string& address);  // the problem, if there is one
    void searchGames(Uint64 now_ns);  // while the page for that is open
    void openPagesOfGame();           // and closes those that no longer fit what goes on in the online game
    void takeHostsRace();
    const TrackChoice& track() const { return m_tracks[m_track]; }
    bool readLists(const std::string& rom_path);  // tracks, bikes and pictures
    void takeTracks(const Content& content);
    // The maps of mods, whose pictures go into `assets`. Before the worlds of mods are in there.
    void readMaps(Assets& assets);
    void chooseTrack(std::size_t track);
    void useOwnRace(const WorldRace& race);
    // Also the bikes: where players are the police they ride theirs, and afterwards those from before.
    void chooseMode(GameMode mode);
    bool isOffered(const BikeChoice& bike) const;
    void giveBikes(RaceLevel level);

    GameUi& m_ui;
    MenuArt& m_art;
    Settings& m_settings;
    std::string m_settings_path;
    std::unique_ptr<OnlineGame> m_online;
    std::unique_ptr<GameSearch> m_search;
    bool m_is_searching = false;
    bool m_has_hosts_mods = false;  // in m_ui
    std::string m_rom_path;         // of the lists
    std::vector<TrackChoice> m_tracks;
    std::vector<MapChoice> m_maps;
    std::vector<TrackChoice> m_map_tracks;  // of all maps; they are at the end of m_tracks too
    std::vector<BikeChoice> m_bikes;  // of these isOffered() says which fit the mode
    std::array<TextId, MAX_SCREEN_PLAYERS> m_usual_bikes;  // while they are the police
    RaceChoices& m_choices;
    std::optional<RaceChoices> m_before_own_race;  // while a track with its own settings is chosen
    std::size_t m_track = 0;
    std::vector<CreditLine> m_credits;
    std::optional<RaceChoices> m_usual_choices;  // while a demo is on
    int m_demos = 0;
    ScriptMenu m_menu;
    BigGamePage m_big_game;
    bool m_wants_start = false;
    bool m_is_loading = false;
    std::filesystem::path m_replay_folder;
    std::vector<ReplayInfo> m_replays;  // the saved ones
    std::shared_ptr<const Replay> m_last_race;
    std::string m_last_race_name;  // as a file, once it is saved
    WantedReplay m_wanted_replay;
    bool m_is_unsaved = false;  // the players couldn't be saved, which nobody has been told yet
};
