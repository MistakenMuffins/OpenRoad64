// The page before a race: which track, how many laps, who rides what with which controls. It is drawn over the
// launcher's scene, like the settings.
#pragma once

#include <string>
#include <utility>
#include <vector>

#include "game/world.hpp"
#include "menu_input.hpp"
#include "menu_list.hpp"
#include "menu_painter.hpp"
#include "race_choices.hpp"

class RacePage {
public:
    explicit RacePage(MenuPlace& place) : m_place(place) {}

    // Reads the tracks and bikes from the ROM the first time. False if that can't be done.
    bool open(const std::string& rom_path);
    void close() { m_is_open = false; }
    bool isOpen() const { return m_is_open; }
    bool takeStart() { return std::exchange(m_wants_start, false); }  // the player wants to ride now
    const RaceChoices& choices() const { return m_choices; }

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

    PlayerChoice& player() { return m_choices.players[m_player]; }
    const TrackChoice& track() const { return m_tracks[m_track]; }
    void chooseTrack(int track);
    void placeList();

    MenuPlace& m_place;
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
