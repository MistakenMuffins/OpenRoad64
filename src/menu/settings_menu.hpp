#pragma once
#include <SDL3/SDL.h>

#include <optional>
#include <string>
#include <vector>

#include "audio/music.hpp"
#include "import_pages.hpp"
#include "menu_input.hpp"
#include "menu_list.hpp"
#include "menu_painter.hpp"
#include "mod_pages.hpp"
#include "player_tabs.hpp"
#include "settings/race_choices.hpp"
#include "settings/settings.hpp"

enum SettingsTab : int { TAB_GAMEPLAY, TAB_GRAPHICS, TAB_CONTROLS, TAB_BUGS, TAB_AUDIO, TAB_ONLINE, TAB_MODS, TAB_IMPORTERS, TAB_DEV, TAB_ABOUT, TAB_COUNT };

// The settings: their sections on the left, the rows of one in the middle, and help for the row in use on the right. The
// Controls need more room and have their help below: there each player has a tab, with his rows in the window under it.
//
// It draws over whatever is behind it, so the launcher and a race can both open it. The caller keeps the Settings and the
// RaceChoices, of which the players and their devices are shown here, too. While isOpen() he passes every event to
// handleEvent() and calls draw() last. What opensSettings() closes it, but he opens it with that himself.
class SettingsMenu {
public:
    SettingsMenu(MenuPlace& place, Settings& settings, std::string settings_path, RaceChoices& choices);

    // Shows a page of the web in the player's browser. Returns what to tell the player if that fails.
    std::string openPage(const char* address) const;
    void setOpenPage(std::function<bool(const char* address)> open) { m_open_page = std::move(open); }  // for the test
    void setMods(GameUi& ui) { m_ui = &ui, m_mod_pages.emplace(ui, m_settings, m_choices); }  // it has to stay; without it there is no page for them
    void setMusicPlayer(MusicPlayer player) { m_music_player = std::move(player); }  // without it there is no row for the song
    void setImporters(GameUi& ui) { m_import_pages.emplace(ui, m_window); }  // the same; without it one can't import here
    void update();    // with each picture, also while it is closed
    void applyAll();  // once, at the start
    // With the device that opened it, see MenuInput. During a race, players are added and removed for the next one.
    void open(SDL_JoystickID device, bool is_in_race = false);
    void close();
    bool isOpen() const { return m_open; }
    bool wantsQuit() const { return m_wants_quit; }
    bool isListening() const { return m_listening != Listening::NOTHING; }  // for a new key, button, device or text

    // While its sound is being chosen, the music has to be heard even where there is none now: of a race or of the menus, if the
    // row for that one is selected, else as loud as it would be `here`.
    std::optional<MusicLevel> musicToHear(MusicLevel here);

    void handleEvent(const SDL_Event& event);
    void draw(MenuPainter& painter);
    void toggleFullscreen();

    // For a panel of its own that shows some of these rows: all of TAB_GAMEPLAY, TAB_GRAPHICS, TAB_BUGS or TAB_AUDIO.
    std::vector<MenuRow> rowsOf(SettingsTab tab);
    void change(const MenuRow& row, int direction);  // and saves it

    // For the test. Rectangles are in layout units.
    ImportPages& importPages() { return *m_import_pages; }
    int tab() const { return m_tab; }
    int selectedRow() const { return m_row; }  // -1: the sections, -2: the players' tabs
    int shownPlayer() const { return m_player; }
    const PlayerTabs& playerTabs();
    int findRow(const std::string& label) { return ::findRow(rows(), label); }
    int findControl(int input);
    MenuRow row(int index) { return rows()[index]; }
    void scrollTo(int row);  // so that it can be seen
    SDL_FRect panelRect() const;
    SDL_FRect scrollBarRect() const;
    SDL_FRect tabRect(int tab) const;
    SDL_FRect closeRect() const;
    SDL_FRect backRect() const;  // from a mod's page to the list
    SDL_FRect rowRect(int row) const;
    // The buttons of all its choices, or just the two arrows.
    std::vector<SDL_FRect> choiceRectsOf(const MenuRow& row, int index) const;
    SDL_FRect volumeRect(int row) const;
    SDL_FRect controlRect(int row, int column) const;

private:
    enum class Listening { NOTHING, INPUT, DEVICE, TEXT };
    // What the mouse is on, if that is something else than what is selected. Only one thing is highlighted at a time: this,
    // or if it is NOTHING, what is selected. BESIDE: the mouse has left one of the others for where there is nothing.
    enum class Pointed { NOTHING, TAB, CLOSE, BACK, PLAYER, CROSS, ADD, SCROLL_BAR, BESIDE };

    std::vector<MenuRow> rows();
    std::vector<MenuRow> gameplayRows();
    std::vector<MenuRow> graphicsRows();
    std::vector<MenuRow> playerRows();
    std::vector<MenuRow> bugRows();
    std::vector<MenuRow> audioRows();
    std::vector<MenuRow> onlineRows();
    std::vector<MenuRow> importerRows();
    std::vector<MenuRow> devRows();
    MenuRow folderRow(const char* label_key, const char* folder, const char* help_key = "settings.dev.folder.help");

    struct Choice {
        int value;
        std::string label;
    };
    MenuRow headingRow(const char* label_key) const;
    MenuRow onOffRow(const char* label_key, bool is_on, const char* help_key, std::function<void(bool is_on)> set);
    MenuRow onOffRow(const char* label_key, bool& setting, const char* help_key);
    MenuRow choiceRow(const char* label_key, int& setting, const std::vector<Choice>& choices, const char* help_key);
    MenuRow languageRow();
    MenuRow windowSizeRow();
    MenuRow volumeRow(const char* label_key, int& setting, const char* help_key);
    MenuRow speakersRow();
    MenuRow deviceRow();
    // Whoever chooses it can type. Only digits, or anything.
    MenuRow textRow(const std::string& label, const std::string& value, bool is_number, const char* help_key, std::function<void(const std::string& text)> set);
    MenuRow controlRow(int input, const PlayerDevices& devices);

    void openTab(int tab);
    void showPlayer(int player);  // and his tab is selected
    void selectPlayers(bool adds = false);  // the tab of the one that is shown, or the one that adds another
    void enterRows();            // from the sections, to where one was
    void leaveRows();            // to the sections
    void moveRow(int direction);
    void moveAcross(int direction, bool repeat);
    void confirm();
    void goBack();
    void addPlayer();
    void removePlayer(int player);
    void usePointed();
    bool goOnFromMouse(const MenuPress& press);

    bool listen(const SDL_Event& event);
    void listenForInput(const SDL_Event& event);
    void listenForDevice(const SDL_Event& event);
    bool type(const SDL_Event& event);
    void setTyped(std::string text);
    void startTyping(const std::string& text);
    void endTyping();
    void takeKey(SDL_Scancode key);
    void modButtonTaken(bool is_done);
    void afterModPage();
    void takePad(PadInput pad);
    void takeDevice(int device);

    bool pointAt(SDL_FPoint mouse);
    void act(const MenuPress& press);
    void handleMouse(const SDL_Event& event);
    bool isRemoval(const SDL_Event& event) const;
    void click(SDL_FPoint mouse);
    Pointed pointedAt(SDL_FPoint mouse);
    void clickRow(SDL_FPoint mouse);
    void setVolumeWithMouse(SDL_FPoint mouse);
    void scroll(int rows);
    void scrollWithMouse(SDL_FPoint mouse);
    void save();

    void setFullscreen(bool fullscreen);
    void setVsync(bool vsync);
    void applyWindowSize();
    void applyBackgroundInput();
    void buzz();  // the shown player's gamepad, so that he feels what he chose

    bool isSelectedLit() const { return m_pointed == Pointed::NOTHING; }
    bool pointsAtTab(int tab) const { return m_pointed == Pointed::TAB && m_pointed_number == tab; }
    bool isOnPlayers() const { return m_row == ON_PLAYERS; }
    PlayerTabs::Spot litPlayerSpot() const;  // selected or under the mouse
    PlayerControls& shownControls() { return m_settings.controls.players[static_cast<std::size_t>(m_player)]; }
    PlayerDevices devicesOf(int player) const;
    std::string playerName(int player) const;
    std::string helpText(const std::vector<MenuRow>& all_rows) const;
    std::vector<Hint> hints(const std::vector<MenuRow>& all_rows) const;
    const char* confirmText(const std::vector<MenuRow>& all_rows) const;

    SDL_FRect railRect() const;
    SDL_FRect contentRect() const;  // beside the sections; the help is part of it only on the Controls
    SDL_FRect asideRect() const;    // the help
    SDL_FRect hintRect() const;
    bool showsMod() const { return m_tab == TAB_MODS && m_mod_pages && m_mod_pages->isOnMod(); }
    float rowsTop() const;
    float rowsBottom() const;
    int rowsShown() const;
    bool isShown(int row) const;  // not scrolled away
    int scrollEnd();              // the farthest that the rows scroll
    SDL_FRect playerWindowRect() const;  // what is under the players' tabs
    TextStyle tabText() const;
    void drawTabs(MenuPainter& painter);
    void drawAside(MenuPainter& painter, const std::vector<MenuRow>& all_rows);
    void drawPlayerWindow(MenuPainter& painter, const std::vector<MenuRow>& all_rows);
    void drawAbout(MenuPainter& painter);
    void drawModFrame(MenuPainter& painter);  // the mod's name above the rows, and the way back below them
    void drawRow(MenuPainter& painter, const std::vector<MenuRow>& all_rows, int index);
    void drawHeading(MenuPainter& painter, const std::vector<MenuRow>& all_rows, int index);
    void drawChoices(MenuPainter& painter, const MenuRow& row, int index);
    void drawVolume(MenuPainter& painter, const MenuRow& row, int index);
    void drawControl(MenuPainter& painter, const MenuRow& row, int index);
    void drawScrollBar(MenuPainter& painter, int scroll_end);

    MenuPlace& m_place;
    SDL_Window* m_window;
    Settings& m_settings;
    std::string m_settings_path;
    RaceChoices& m_choices;
    PlayerTabs m_player_tabs;
    GameUi* m_ui = nullptr;
    std::optional<ModPages> m_mod_pages;
    std::optional<ImportPages> m_import_pages;
    MenuInput m_input;
    bool m_open = false;
    bool m_is_in_race = false;
    bool m_wants_quit = false;
    int m_tab = TAB_GAMEPLAY;
    static constexpr int ON_TABS = -1;
    static constexpr int ON_PLAYERS = -2;
    int m_row = 0;             // ON_TABS: the sections themselves are selected; ON_PLAYERS: on Controls, the players' tabs
    int m_row_left = ON_TABS;  // where one was before going to the sections, or ON_TABS
    int m_player = 0;          // on Controls: whose rows these are
    bool m_adds_player = false;  // ON_PLAYERS: rather the tab that adds one is selected
    int m_column = 0;          // of a CONTROL: the key or the gamepad button
    int m_scroll = 0;          // so many rows are above the ones that are shown
    Pointed m_pointed = Pointed::NOTHING;
    int m_pointed_number = 0;  // of the TAB, or the PLAYER, also of a CROSS
    int m_pointed_choice = -1; // under the mouse, in the selected row
    Listening m_listening = Listening::NOTHING;
    std::string m_typed;
    bool m_dragging_volume = false;
    bool m_dragging_scroll_bar = false;
    std::string m_message;
    std::function<bool(const char* address)> m_open_page = SDL_OpenURL;
    MusicPlayer m_music_player;
};
