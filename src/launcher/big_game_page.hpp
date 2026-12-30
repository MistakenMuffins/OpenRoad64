// The Big Game for the pages in mods/base/menus/big_game.lua: big_game.*. It holds the game being played, gives its races to the race
// screen and settles them afterwards.
#pragma once

#include <filesystem>
#include <functional>
#include <map>
#include <optional>
#include <set>
#include <span>
#include <string>
#include <vector>

#include "big_game/big_game_rules.hpp"
#include "big_game/big_game_save.hpp"
#include "big_game/big_game_settings.hpp"
#include "game/world.hpp"
#include "menu/game_ui.hpp"
#include "settings/race_choices.hpp"
#include "worlds/added_world.hpp"

class BigGamePage {
public:
    // Before `ui` loads its scripts. `start` begins the race that is in the choices then.
    BigGamePage(GameUi& ui, RaceChoices& choices, std::filesystem::path save_folder, std::function<void()> start);

    // Which bikes and roads there are.
    void take(const Content& content);
    // Those that somebody has made in the World Editor: some of them are races of the Big Game too.
    void takeOwnRaces(std::span<const CustomRace> races);
    // Reads the settings again. Nobody plays afterwards.
    void open();
    void close() { m_game.reset(); }
    // Pays and counts what the player did in the race, and opens the page that says so. The choices are those from before again.
    // `rider`: null if there was no race. Does nothing after other races.
    void raceLeft(const Rider* rider, bool has_given_up);  // see outcomeOf()

private:
    void addQuestions();
    void addCommands();
    void addForMods();
    void add(const char* name, UiUse use, std::function<UiValue(const UiArgs&)> run);
    BigGame& game(const UiArgs& args);  // an error in the script if there is none
    void startRace(const UiArgs& args);
    void readSaves();
    void addOwnRaces();

    GameUi& m_ui;
    RaceChoices& m_choices;
    const std::filesystem::path m_save_folder;
    const std::function<void()> m_start;
    BigGameSettings m_settings;
    std::map<TextId, bool> m_bikes;  // whether they are cruisers
    std::set<TextId> m_roads;
    std::vector<CustomRace> m_own_races;
    std::vector<SavedGame> m_saves;
    std::optional<BigGame> m_game;
    std::optional<RaceResult> m_result;  // of the last race
    std::optional<RaceChoices> m_usual_choices;  // while a race of the Big Game is on
    Random m_random;
};
