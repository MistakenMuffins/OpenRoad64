// The section "Mods" of the settings: the list of all mods, and behind each a page with its options and its buttons. They are
// made from what the mods say in their mod.json. SettingsMenu shows the rows and reads mouse, keyboard and gamepad.
#pragma once

#include <functional>
#include <string>
#include <vector>

#include "menu_list.hpp"
#include "settings/race_choices.hpp"
#include "settings/settings.hpp"

class GameUi;

class ModPages {
public:
    // All have to stay.
    ModPages(GameUi& ui, Settings& settings, const RaceChoices& choices);

    // `is_in_race`: which mods there are and what changes a race only counts from the next one on.
    void open(bool is_in_race);
    void close();  // the game goes on with what was chosen

    std::vector<MenuRow> rows();
    bool isOnMod() const { return mod() != nullptr; }  // on the page of one, not on the list
    std::string title() const;  // of that page
    std::string about() const;  // the line below it
    bool goBack();  // to the list; false if that is shown already
    // The row to select on the page that was opened just now, or -1 if none was.
    int takeRowToSelect();
    std::string takeMessage() { return std::exchange(m_message, {}); }

    // For a row that is a CONTROL. They return false if the player has to press another one.
    bool takeKey(const MenuRow& row, SDL_Scancode key);
    bool takePad(const MenuRow& row, PadInput pad);

private:
    const Mod* mod() const;  // whose page it is; null on the list, or if it is gone
    bool isOfHost(const Mod& mod) const;  // not in the player's own folder
    std::vector<Mod> usedMods() const;    // all whose buttons count
    bool canSwitch(const Mod& mod) const { return !m_is_in_race && !isOfHost(mod); }
    void show(std::string mod, std::string selected);
    std::vector<MenuRow> listRows();
    std::vector<MenuRow> modRows(const Mod& mod);
    MenuRow switchRow(const Mod& mod, const std::string& label);
    MenuRow orderRow(const Mod& mod);
    void addOptions(std::vector<MenuRow>& rows, const Mod& mod);
    void addButtons(std::vector<MenuRow>& rows, const Mod& mod);
    MenuRow optionRow(const Mod& mod, const ModOption& option);
    MenuRow door(const std::string& key, const std::string& label, const std::string& help, std::function<void()> open);
    std::string problemOf(const Mod& mod) const;
    std::string replacedText(const Mod& mod) const;
    std::string kindText(const Mod& mod) const;
    std::string whoElseUses(const std::string& name, SDL_Scancode key, const PadInput& pad) const;  // "" if nobody
    void move(const std::string& id, int direction);
    void pack(const Mod& mod);

    GameUi& m_ui;
    Settings& m_settings;
    const RaceChoices& m_choices;
    bool m_is_in_race = false;
    std::vector<Mod> m_host_mods;  // that he doesn't have himself
    std::string m_mod;       // the ID of the one whose page it is, or empty on the list
    int m_player = 0;        // whose buttons are shown
    std::string m_selected;  // the key of the row to select, once
    std::string m_message;
};
