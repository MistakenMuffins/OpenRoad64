// The section "Importers" of the settings: a row for each importer, see importers/importer.hpp. Choosing one asks for the file
// of the other game. The work goes on while the settings are closed.
#pragma once
#include <SDL3/SDL.h>

#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <vector>

#include "importers/import_job.hpp"
#include "menu_list.hpp"

class GameUi;

class ImportPages {
public:
    // Both have to stay.
    ImportPages(GameUi& ui, SDL_Window* window) : m_ui(ui), m_window(window) {}

    std::vector<MenuRow> rows();
    // With each picture: goes on with a file that was chosen, and gives the game the new mods when they are there.
    void update();
    // As if the player had chosen this file.
    void start(const Importer& importer, const std::string& file);

private:
    // The dialog can answer on another thread, and after all of this is gone.
    struct Answer {
        std::mutex mutex;
        bool is_there = false;
        std::string file;  // empty: none was chosen
        bool has_failed = false;
    };
    void askForFile(const Importer& importer);
    void use(const Importer& importer);
    static void SDLCALL onChosen(void* dialog, const char* const* files, int filter);

    GameUi& m_ui;
    SDL_Window* m_window;
    const Importer* m_asked = nullptr;  // whose dialog is open
    std::shared_ptr<Answer> m_answer;
    std::unique_ptr<ImportJob> m_job;
    const Importer* m_last = nullptr;  // that has ended
    std::string m_result_key;          // how
};
