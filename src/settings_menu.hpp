#pragma once
#include <SDL3/SDL.h>

#include <functional>
#include <string>
#include <vector>

#include "menu_input.hpp"
#include "settings.hpp"
#include "vector_font.hpp"

enum SettingsTab : int { TAB_GAMEPLAY, TAB_GRAPHICS, TAB_CONTROLS, TAB_AUDIO, TAB_MODS, TAB_COUNT };

enum class RowKind {
    HEADING,   // can't be selected
    CHOICE,    // on and off, or one of several
    VOLUME,
    CONTROL,   // an N64 input with its key and gamepad button
    ACTION,
    UNUSABLE,  // shown, but can't be changed; the help says why
};

struct SettingsRow {
    RowKind kind;
    std::string label;
    std::string value;
    std::string help;
    std::function<void(int direction)> change;  // direction: -1 back, 1 on
};

// The settings, on tabs along the top. It draws over whatever is behind it, so the
// launcher and later the game can both open it. The caller keeps the Settings, and
// while isOpen() passes every event to handleEvent() and calls draw() last.
class SettingsMenu {
public:
    SettingsMenu(SDL_Window* window, SDL_Renderer* renderer, Settings& settings, std::string settings_path);

    void applyAll();  // once, at the start
    void open();
    void close();
    bool isOpen() const { return m_open; }
    bool wantsQuit() const { return m_wants_quit; }

    void handleEvent(const SDL_Event& event);
    void draw(float width, float scale);  // width in layout units
    void toggleFullscreen();

    // For the test. Rectangles are in layout units.
    int tab() const { return m_tab; }
    int selectedRow() const { return m_row; }
    bool listening() const { return m_listening; }
    int findRow(const std::string& label);
    SettingsRow row(int index) { return rows()[index]; }
    SDL_FRect tabRect(int tab) const;
    SDL_FRect closeRect() const;
    SDL_FRect rowRect(int row) const;
    SDL_FRect valueRect(int row) const;
    SDL_FRect controlRect(int input, int column) const;

private:
    std::vector<SettingsRow> rows();
    std::vector<SettingsRow> gameplayRows();
    std::vector<SettingsRow> graphicsRows();
    std::vector<SettingsRow> controlsRows();
    std::vector<SettingsRow> audioRows();

    struct Choice {
        int value;
        std::string label;
    };
    SettingsRow onOffRow(const char* label_key, bool Settings::*setting, const char* help_key);
    SettingsRow choiceRow(const char* label_key, int Settings::*setting, const std::vector<Choice>& choices,
                          const char* help_key);
    SettingsRow languageRow();
    SettingsRow windowSizeRow();
    SettingsRow speakersRow();

    void openTab(int tab);
    void moveRow(int direction);
    void confirm();
    void change(int direction, bool repeat);
    void goBack();
    bool listen(const SDL_Event& event);
    bool pointAt(SDL_FPoint mouse);
    void click(SDL_FPoint mouse);
    void setVolumeWithMouse(SDL_FPoint mouse);
    void save();

    void setFullscreen(bool fullscreen);
    void setVsync(bool vsync);
    void applyWindowSize();
    void applyBackgroundInput();
    void buzz();

    float panelLeft() const;
    void drawTabs(float scale);
    void drawRow(const SettingsRow& row, int index, float scale);
    void drawVolume(const SDL_FRect& area, SDL_FColor color, float scale);
    void drawControl(int input, int column, TextStyle style, float scale);

    SDL_Window* m_window;
    SDL_Renderer* m_renderer;
    Settings& m_settings;
    std::string m_settings_path;
    MenuInput m_input;
    bool m_open = false;
    bool m_wants_quit = false;
    int m_tab = TAB_GAMEPLAY;
    int m_row = 0;             // ON_TABS: the tab bar itself is selected
    int m_column = 0;          // on Controls: keyboard or gamepad
    int m_pointed_tab = -1;    // under the mouse; TAB_COUNT is the close cross
    bool m_listening = false;  // for the selected control's new key or button
    bool m_dragging_volume = false;
    std::string m_message;
};
