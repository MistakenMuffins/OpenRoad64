// The page before a race: which track, how many laps, who rides what with which controls. Also where one hosts or joins
// a race, and waits for the others. It is drawn over the launcher's scene, like the settings.
#pragma once

#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "game/world.hpp"
#include "menu_input.hpp"
#include "menu_list.hpp"
#include "menu_painter.hpp"
#include "online_game.hpp"
#include "race_choices.hpp"
#include "settings.hpp"

class RacePage {
public:
    // Has the settings, because it remembers names and addresses there.
    RacePage(MenuPlace& place, Settings& settings, std::string settings_path)
        : m_place(place), m_settings(settings), m_settings_path(std::move(settings_path)) {}

    // Reads the tracks and bikes from the ROM the first time. False if that can't be done.
    bool open(const std::string& rom_path);
    void close();
    bool isOpen() const { return m_is_open; }
    bool takeStart() { return std::exchange(m_wants_start, false); }  // the player wants to ride now
    const RaceChoices& choices() const { return m_choices; }

    // Every picture: hears what the others in an online game say.
    void update(Uint64 now_ns);
    OnlineGame* online() { return m_online.get(); }  // null while the players are on their own
    // The race's picture has been left.
    void raceLeft();
    void leaveOnline();

    void handleEvent(const SDL_Event& event);
    void draw(MenuPainter& painter);
    void showMessage(const std::string& message) { m_message = message; }

    // For the test. Rectangles are in layout units.
    std::vector<MenuRow> rows();
    int selectedRow() const { return m_list.selected(); }
    SDL_FRect rowRect(int row) { placeList(); return m_list.rowRect(row); }
    SDL_FRect valueRect(int row) { placeList(); return m_list.valueRect(row); }
    SDL_FRect closeRect() const;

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

    enum class Play { HERE, HOST, JOIN };

    void addRaceRows(std::vector<MenuRow>& rows);
    void addPlayerRows(std::vector<MenuRow>& rows);
    void addOnlineRows(std::vector<MenuRow>& rows);
    MenuRow textRow(const char* key, const char* help, std::string& text, const std::string& shown);
    void goOnline();
    bool typeInto(std::string& text, const SDL_Event& event);
    void paste(std::string& text);
    void textChanged();
    void goBack();
    void listenForText(const MenuRow& row);
    std::string statusText() const;

    PlayerChoice& player() { return m_choices.players[m_player]; }
    const TrackChoice& track() const { return m_tracks[m_track]; }
    void chooseTrack(int track);
    void placeList();

    MenuPlace& m_place;
    Settings& m_settings;
    std::string m_settings_path;
    std::unique_ptr<OnlineGame> m_online;
    Play m_play = Play::HERE;
    std::string m_port;               // as it is typed
    std::string* m_typed = nullptr;   // the text of the selected row, or null
    std::string m_rom_path;  // of the lists
    std::vector<TrackChoice> m_tracks;
    std::vector<BikeChoice> m_bikes;
    RaceChoices m_choices;
    int m_track = 0;
    int m_player = 0;  // whose bike, rider and controls are shown
    MenuList m_list;
    MenuInput m_input;
    bool m_is_open = false;
    bool m_wants_start = false;
    bool m_points_at_close = false;
    std::string m_message;
};
