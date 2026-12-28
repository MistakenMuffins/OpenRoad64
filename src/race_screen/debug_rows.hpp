// The rows of the debug panel that change the race itself: its sky, what is on the road, its riders and its rules. Each
// change counts at once, for everybody. The settings' own rows come from the SettingsMenu.
#pragma once

#include <functional>
#include <string>
#include <vector>

#include "menu/menu_list.hpp"
#include "race_driver.hpp"
#include "settings/race_choices.hpp"
#include "settings/settings.hpp"

class DebugRows {
public:
    // All have to stay. `choices`: of the race that runs. `player`: whose rider is chosen at first.
    DebugRows(RaceDriver& driver, const Settings& settings, const RaceChoices& choices, int player);

    std::vector<MenuRow> skyRows();
    std::vector<MenuRow> roadRows();
    std::vector<MenuRow> riderRows();
    std::vector<MenuRow> raceRows();

    // What goes on in the race, in a few short lines.
    std::vector<std::string> numbers(int frame_rate) const;

private:
    MenuRow slider(const char* label_key, const char* help_key, float value, float least, float most, float step, std::string text, std::function<void(float)> set) const;
    MenuRow choice(const char* label_key, const char* help_key, std::vector<std::string> names, int chosen, std::function<void(int)> set) const;
    MenuRow onOff(const char* label_key, const char* help_key, bool is_on, std::function<void(bool)> set) const;
    MenuRow action(const char* label_key, const char* help_key, std::function<void()> run) const;
    // Whoever may not change the race only sees how it is.
    std::vector<MenuRow> usable(std::vector<MenuRow> rows) const;

    const World& world() const { return m_driver.world(); }
    // For changes of the World alone, and for those that need what a step needs.
    void change(std::function<void(World& world)> edit) { m_driver.edit([edit = std::move(edit)](World& world, const WorldMap&) { edit(world); }); }
    void changeRide(std::function<void(Ride& ride)> edit);
    void changeRider(std::function<void(Rider& rider)> edit);

    RiderId shownRider() const;  // the chosen one, or else the player's
    void chooseRider(int direction);
    bool isOwn(RiderId id) const;
    void restart();

    RaceDriver& m_driver;
    const Settings& m_settings;
    const int m_player;
    RiderId m_rider;
    Weapon m_weapon = Weapon::CHAIN;
    RaceChoices m_next;  // for another start
};
