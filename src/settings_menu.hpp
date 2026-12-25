#pragma once
#include <SDL3/SDL.h>

#include <string>
#include <vector>

#include "menu_input.hpp"
#include "menu_list.hpp"
#include "menu_painter.hpp"
#include "settings.hpp"

enum SettingsTab : int { TAB_GAMEPLAY, TAB_GRAPHICS, TAB_CONTROLS, TAB_BUGS, TAB_AUDIO, TAB_MODS, TAB_ABOUT, TAB_COUNT };

// The settings, on tabs along the top. It draws over whatever is behind it, so the
// launcher and a race can both open it. The caller keeps the Settings, and
// while isOpen() passes every event to handleEvent() and calls draw() last.
class SettingsMenu {
public:
    SettingsMenu(MenuPlace& place, Settings& settings, std::string settings_path);

    void applyAll();  // once, at the start
    void open();
    void close();
    bool isOpen() const { return m_open; }
    bool wantsQuit() const { return m_wants_quit; }

    void handleEvent(const SDL_Event& event);
    void draw(MenuPainter& painter);
    void toggleFullscreen();

    // For the test. Rectangles are in layout units.
    int tab() const { return m_tab; }
    int selectedRow() const { return m_row; }
    bool listening() const { return m_listening; }
    int findRow(const std::string& label);
    MenuRow row(int index) { return rows()[index]; }
    void scrollTo(int row);  // so that it can be seen
    SDL_FRect scrollBarRect() const;
    SDL_FRect tabRect(int tab) const;
    SDL_FRect closeRect() const;
    SDL_FRect rowRect(int row) const;
    SDL_FRect valueRect(int row) const;
    SDL_FRect controlRect(int input, int column) const;

private:
    std::vector<MenuRow> rows();
    std::vector<MenuRow> gameplayRows();
    std::vector<MenuRow> graphicsRows();
    std::vector<MenuRow> controlsRows();
    std::vector<MenuRow> bugRows();
    std::vector<MenuRow> audioRows();

    struct Choice {
        int value;
        std::string label;
    };
    MenuRow onOffRow(const char* label_key, bool Settings::*setting, const char* help_key);
    MenuRow choiceRow(const char* label_key, int Settings::*setting, const std::vector<Choice>& choices,
                          const char* help_key);
    MenuRow languageRow();
    MenuRow windowSizeRow();
    MenuRow speakersRow();

    void openTab(int tab);
    void moveRow(int direction);
    void confirm();
    void change(int direction, bool repeat);
    void goBack();
    bool listen(const SDL_Event& event);
    bool pointAt(SDL_FPoint mouse);
    void click(SDL_FPoint mouse);
    void setVolumeWithMouse(SDL_FPoint mouse);
    void scroll(int rows);
    void scrollWithMouse(SDL_FPoint mouse);
    void save();

    void setFullscreen(bool fullscreen);
    void setVsync(bool vsync);
    void applyWindowSize();
    void applyBackgroundInput();
    void buzz();

    float panelLeft() const;
    TextStyle tabText() const;
    bool isShown(int row) const;  // not scrolled away
    int scrollEnd() const;        // the farthest that the rows scroll
    void drawTabs(MenuPainter& painter);
    void drawAbout(MenuPainter& painter);
    void drawRow(MenuPainter& painter, const MenuRow& row, int index);
    void drawVolume(MenuPainter& painter, const SDL_FRect& area, SDL_FColor color);
    void drawControl(MenuPainter& painter, int input, int column, TextStyle style);
    void drawScrollBar(MenuPainter& painter);

    MenuPlace& m_place;
    SDL_Window* m_window;
    Settings& m_settings;
    std::string m_settings_path;
    MenuInput m_input;
    bool m_open = false;
    bool m_wants_quit = false;
    int m_tab = TAB_GAMEPLAY;
    int m_row = 0;             // ON_TABS: the tab bar itself is selected
    int m_column = 0;          // on Controls: the keys of one player or the other, or the gamepad
    int m_scroll = 0;          // so many rows are above the ones that are shown
    int m_pointed_tab = -1;    // under the mouse; TAB_COUNT is the close cross
    bool m_listening = false;  // for the selected control's new key or button
    bool m_dragging_volume = false;
    bool m_dragging_scroll_bar = false;
    std::string m_message;
};
