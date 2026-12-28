#include "race_menu.hpp"

#include <utility>

RaceMenu::RaceMenu(MenuPlace& place, GameUi& ui, Settings& settings, std::string settings_path, RaceChoices& choices, std::map<std::string, std::vector<MenuRow>> fallback)
    : m_menu(ui, place, std::move(fallback)), m_settings_menu(place, settings, std::move(settings_path), choices) {
    m_settings_menu.setMods(ui);
}

void RaceMenu::handleEvent(const SDL_Event& event) {
    m_settings_menu.isOpen() ? m_settings_menu.handleEvent(event) : m_menu.handleEvent(event);
}

void RaceMenu::draw(MenuPainter& painter) { m_settings_menu.isOpen() ? m_settings_menu.draw(painter) : m_menu.draw(painter); }
