// What ui.lua has besides the functions in lua_api.hpp: hud, view, draw, menu, color, world, particles, and the ones the program adds.
// Only for the .cpp files in this folder, as sol2 compiles slowly.
#pragma once

#include <deque>
#include <map>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <vector>

#include "mods/lua_api.hpp"
#include "mods/lua_enum.hpp"
#include "mods/ui_scripts.hpp"
#include "mods/world_draw_list.hpp"

template <>
struct EnumNames<HudStyle> {
    static constexpr const char* NAME = "HudStyle";
    static constexpr int COUNT = HUD_STYLE_COUNT;
    static constexpr std::pair<const char*, HudStyle> VALUES[] = {{"N64", HudStyle::N64}, {"PLAIN", HudStyle::PLAIN}};
};

struct HudPiece {
    std::string id;
    ScriptMod* mod = nullptr;
    sol::object function;
    double order = 0;
    bool is_for_window = false;  // drawn once for the whole window, not for each player
    float x = 0, y = 0;          // moved so far by hud.move
    int costly_errors = 0;
    bool is_off = false;
};

struct MenuEntry {
    ScriptMod* mod = nullptr;
    sol::table options;
};

// menu.addRow and menu.removeRow, in the order in which they came.
struct RowChange {
    std::string menu;
    ScriptMod* mod = nullptr;
    sol::object make;  // the new row; nothing: takes one away
    std::string key;   // the one it takes away, or beside which the new one is; empty: at the end
    bool is_before = false;
};

struct UiState : ScriptState {
    std::vector<HudPiece> hud;  // as they are drawn
    std::vector<HudPiece> world_pieces;  // the same of world.addDrawing
    std::vector<NewParticle> particles;  // for the next picture
    std::map<std::string, MenuEntry> menus;
    std::vector<RowChange> row_changes;
    std::vector<UiScripts::OpenMenu> open;
    int opened = 0;  // how many so far
    std::string message;
    const DrawKnowledge* knowledge = nullptr;
    std::shared_ptr<const std::deque<UiFunction>> functions;

    // One mod's `view`: the table it sees, and the values in it.
    struct ViewTable {
        sol::table shown;
        sol::table values;
    };
    std::map<const ScriptMod*, ViewTable> views;

    // While something is drawn:
    DrawList* drawing = nullptr;
    std::optional<DrawRect> clip;
    // While something is drawn into the world:
    WorldDrawList* world_drawing = nullptr;
    mutable std::size_t things_drawn = 0;  // in it
    WorldEye* eye = nullptr;  // of the view's camera, which a script may change
    const PicturePlaces* places = nullptr;
};

void addUiFunctions(UiState& state, ScriptMod& mod);

// ui_drawing.cpp
std::span<const GameFunction> worldDrawingFunctions();
int drawWorldTriangles(UiState& state, const Args& args);  // draw.triangles in a world.addDrawing

// For both files with functions.
DrawColor toColor(const CallName& call, const sol::object& value);
DrawKnowledge::Size sizeOf(const UiState& state, const CallName& call, const TextId& picture);  // an error if there is none
void expectSetUp(const ScriptState& state, const CallName& call);
// The ID of something new, which has to begin with the mod's own.
std::string newId(const ScriptState& state, const Args& args);

sol::table viewForLua(UiState& state, const ScriptMod& mod, const UiView& view);
void openMenu(UiState& state, const std::string& id);

// One row as a script describes it. `call` runs a function of the script's when the player does something.
using CallScript = std::function<void(ScriptMod& mod, const sol::object& function, const std::vector<UiValue>& values)>;
UiRow readRow(ScriptMod& mod, const sol::object& given, const CallScript& call);
UiMenu readMenu(const std::string& id, const MenuEntry& entry, const std::function<std::string(const sol::object&)>& callForText);

sol::object toLua(sol::state_view lua, const UiValue& value);
