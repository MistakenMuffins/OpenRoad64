// The HUD and the menus that mods make with Lua, as the program uses them: which mods they are from, and how they are
// drawn. docs/modding.md tells what a script can do, mods/ui_scripts.hpp how it is run.
#pragma once

#include <filesystem>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "menu_painter.hpp"
#include "mods/ui_scripts.hpp"
#include "settings/settings.hpp"

class OnlineGame;

// What game.* and camera.* do in the race that is shown. Everything has to be there.
struct RaceActions {
    std::function<void()> resume, restart, leave, quit, open_settings, open_debug;
    std::function<void()> watch_crashes;  // of the race that is over
    std::function<void(int direction)> tilt_camera, zoom_camera;
    std::function<void()> reset_camera;
    bool can_stop = true;     // the race stands still while a menu is open
    bool can_restart = true;
    bool is_big_game = false;
    bool has_debug_panel = true;
    int player = 1;           // whose menu it is, of those at this PC
};

class GameUi {
public:
    // The mods are in mods/ in `folder`; without one, beside the program. `settings` have to stay.
    explicit GameUi(const Settings& settings, std::filesystem::path folder = {});

    // Loads the mods unless they are.
    void load();
    void readModsAgain();  // after one of them has changed on the disk
    void takeNewMods();    // the same, and tells whoever uses them
    // Those that this player sees now, in their order: online the host's, with his own that are only for him.
    std::vector<Mod> modsInUse() const;
    const std::vector<Mod>& ownMods() const { return m_own_mods; }  // after load(): those that are on
    // For the page with the list of mods, after load(): all that are there, as arrangeMods() has them, and what is wrong with some.
    const std::vector<Mod>& allMods() const { return m_all_mods; }
    std::vector<Mod> modsOnlyOfHost() const;  // of the online game that he is in: he may choose their buttons too
    const std::vector<std::string>& modProblems() const { return m_problems; }
    void noteProblem(const std::string& problem);
    void arrangeAllMods() { m_all_mods = arrangeMods(std::move(m_all_mods), m_settings.mods); }
    // The player has switched some on or off, or changed their order. Does nothing if not. Never while a script runs.
    void useModSettings();
    void usePersonalOptions();  // at once, also during a race
    void setModsHaveChanged(std::function<void()> tell) { m_mods_have_changed = std::move(tell); }
    const std::filesystem::path& folder() const { return m_folder; }
    // Online the race's mods are the host's, so theirs are shown and our other ones not. What only changes the look stays
    // each player's choice. Never while a script runs.
    void useHostMods(std::vector<Mod> mods);
    void useOwnMods();

    UiScripts& scripts() { return *m_scripts; }
    // What scripts can ask about while no race is shown. It has to stay.
    void setLauncherKnowledge(const DrawKnowledge& knowledge);
    const DrawKnowledge& knowledge() const { return *m_knowledge; }  // about whatever is on the screen now

    void drawHud(MenuPainter& painter, UiView view, const SDL_FRect& area, bool is_whole_window);
    // From here on a race is shown, until leaveRace(). The menus that are open now stay so below it.
    void enterRace(const DrawKnowledge& knowledge);
    void leaveRace();
    // Null: game.* and camera.* are errors. They have to stay.
    bool isInRace() const { return m_is_in_race; }
    void setRaceActions(const RaceActions* actions) { m_race_actions = actions; }
    int loadNumber() const { return m_load_number; }  // another one each time that modsInUse() may have changed; 0: not loaded yet
    // What game.openSettings() does without a race.
    void setOpenSettings(std::function<void()> open) { m_open_settings = std::move(open); }
    void setQuit(std::function<void()> quit) { m_quit = std::move(quit); }  // the same for game.quit()
    // And game.openObjectEditor(), game.openWorldEditor() and game.openAnimationMaker().
    void setOpenObjectEditor(std::function<void()> open) { m_open_object_editor = std::move(open); }
    void setOpenWorldEditor(std::function<void()> open) { m_open_world_editor = std::move(open); }
    void setOpenAnimationMaker(std::function<void()> open) { m_open_animation_maker = std::move(open); }
    // Where online.* finds the game that is played online, or null while there is none.
    void setOnlineGame(std::function<OnlineGame*()> game) { m_online_game = std::move(game); }

private:
    struct UsedMod {
        ModInfo info;
        std::map<std::string, std::string> options;
        bool operator==(const UsedMod&) const = default;
    };
    std::vector<Mod> modsInUse(std::vector<std::string>& problems) const;
    static std::vector<UsedMod> usedMods(std::span<const Mod> mods);
    void chooseOwnMods();
    void reload();
    void addRaceFunctions();
    void useKnowledge(const DrawKnowledge& knowledge);

    const Settings& m_settings;
    std::filesystem::path m_folder;
    std::unique_ptr<UiScripts> m_scripts;
    ScreenKnowledge m_own_knowledge;
    const DrawKnowledge* m_launcher_knowledge = &m_own_knowledge;
    std::vector<Mod> m_all_mods, m_own_mods;
    std::vector<std::string> m_read_problems;  // from reading them
    std::vector<std::string> m_problems;       // and all others
    std::function<void()> m_mods_have_changed;
    const DrawKnowledge* m_knowledge = &m_own_knowledge;  // that of the scripts
    std::optional<std::vector<Mod>> m_host_mods;
    std::vector<UsedMod> m_used;
    bool m_is_loaded = false;
    bool m_is_in_race = false;
    const RaceActions* m_race_actions = nullptr;
    std::function<OnlineGame*()> m_online_game;
    std::function<void()> m_open_settings;
    std::function<void()> m_quit;
    std::function<void()> m_open_object_editor;
    std::function<void()> m_open_world_editor;
    std::function<void()> m_open_animation_maker;
    int m_load_number = 0;
    std::vector<UiScripts::OpenMenu> m_menus_before;  // the launcher's, during a race
};
