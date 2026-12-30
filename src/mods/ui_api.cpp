#include "mods/ui_api.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <numbers>

#include "core/lang.hpp"

template <>
struct EnumNames<RowType> {
    static constexpr const char* NAME = "Row";
    static constexpr int COUNT = ROW_TYPE_COUNT;
    static constexpr std::pair<const char*, RowType> VALUES[] = {{"ACTION", RowType::ACTION}, {"CHOICE", RowType::CHOICE}, {"SLIDER", RowType::SLIDER},
                                                                 {"TEXT", RowType::TEXT},     {"HEADING", RowType::HEADING}, {"INFO", RowType::INFO},
                                                                 {"SPACE", RowType::SPACE}};
};

template <>
struct EnumNames<MenuLook> {
    static constexpr const char* NAME = "Look";
    static constexpr int COUNT = MENU_LOOK_COUNT;
    static constexpr std::pair<const char*, MenuLook> VALUES[] = {{"PAGE", MenuLook::PAGE}, {"PANEL", MenuLook::PANEL}, {"BOTTOM", MenuLook::BOTTOM}, {"GAME", MenuLook::GAME}};
};

template <>
struct EnumNames<DrawFont> {
    static constexpr const char* NAME = "Font";
    static constexpr int COUNT = DRAW_FONT_COUNT;
    static constexpr std::pair<const char*, DrawFont> VALUES[] = {{"SHARP", DrawFont::SHARP},
                                                                  {"GAME", DrawFont::GAME},
                                                                  {"ORIGINAL", DrawFont::ORIGINAL},
                                                                  {"ORIGINAL_SMALL", DrawFont::ORIGINAL_SMALL},
                                                                  {"ORIGINAL_MEDIUM", DrawFont::ORIGINAL_MEDIUM},
                                                                  {"ORIGINAL_LARGE", DrawFont::ORIGINAL_LARGE}};
};

enum class TextAlign { LEFT, CENTER, RIGHT };
template <>
struct EnumNames<TextAlign> {
    static constexpr const char* NAME = "Align";
    static constexpr int COUNT = 3;
    static constexpr std::pair<const char*, TextAlign> VALUES[] = {{"LEFT", TextAlign::LEFT}, {"CENTER", TextAlign::CENTER}, {"RIGHT", TextAlign::RIGHT}};
};

namespace {

constexpr std::size_t MAX_DRAWN = 100'000;  // things in one view, or a script could fill the memory with them
constexpr int MAX_VALUE_DEPTH = 8;          // tables in tables that the program's functions get

UiState& uiOf(ScriptState& state) { return static_cast<UiState&>(state); }

// --- Colours ---

// A script gets a colour as one number, as making a table for each would be slow. The upper half tells it from others.
constexpr std::int64_t COLOR_MARK = 0x0C0102;

std::int64_t packColor(const DrawColor& color) {
    std::int64_t packed = COLOR_MARK;
    for (const float part : {color.red, color.green, color.blue, color.alpha}) {
        packed = packed << 8 | std::lround(std::clamp(part, 0.0f, 1.0f) * 255);
    }
    return packed;
}

int makeColor(ScriptState&, const Args& args) {
    if (args.count() != 3 && args.count() != 4) {
        fail("color takes red, green, blue and maybe how solid it is, each from 0 to 1, got {} values", args.count());
    }
    const auto part = [&args](int number) { return toFloat(args.call(), "numbers from 0 to 1", args[number]); };
    return giveBack(args, packColor({part(0), part(1), part(2), args.count() == 4 ? part(3) : 1}));
}

// The launcher's own, so that a mod's menus and HUD can fit in.
constexpr std::pair<const char*, DrawColor> COLORS[] = {{"WHITE", {1, 1, 1, 1}},
                                                        {"BLACK", {0, 0, 0, 1}},
                                                        {"CREAM", {0.96f, 0.91f, 0.82f, 1}},
                                                        {"RED", {0.86f, 0.16f, 0.10f, 1}},
                                                        {"DIM", {0.66f, 0.60f, 0.55f, 1}},
                                                        {"EDGE", {0.06f, 0.025f, 0.02f, 1}},
                                                        {"PANEL", {0.03f, 0.015f, 0.015f, 0.80f}}};

// --- draw ---

void add(UiState& state, const CallName& call, DrawList::value_type drawn) {
    if (state.drawing == nullptr) {
        fail("{} only works in a function given to hud.add, or in the draw of a menu", call.text());
    }
    if (state.drawing->size() >= MAX_DRAWN) {
        fail("{}: more than {} things in one picture", call.text(), MAX_DRAWN);
    }
    state.drawing->push_back(std::move(drawn));
}

void expectCount(const Args& args, int least, int most) {
    if (args.count() < least || args.count() > most) {
        fail("{} takes {} to {} values, got {}", args.call().text(), least, most, args.count());
    }
}

float numberAt(const Args& args, int number, const char* what) { return toFloat(args.call(), what, args[number]); }

DrawRect rectAt(const Args& args, int number) {
    return {numberAt(args, number, "a number for x"), numberAt(args, number + 1, "a number for y"), numberAt(args, number + 2, "a width"),
            numberAt(args, number + 3, "a height")};
}

struct TextOptions {
    TextLook look;
    TextAlign align = TextAlign::LEFT;
};

TextOptions textOptions(const Args& args, int number) {
    TextOptions result;
    if (args.count() <= number) {
        return result;
    }
    const Options options(args, number, {"size", "color", "align", "font", "shadow"});
    options.readPositive("size", result.look.size);
    if (options.has("color")) {
        result.look.color = toColor(options.placeOf("color"), options.get("color"));
    }
    if (options.has("align")) {
        result.align = toEnum<TextAlign>(options.placeOf("align"), options.get("align"));
    }
    if (options.has("font")) {
        result.look.font = toEnum<DrawFont>(options.placeOf("font"), options.get("font"));
    }
    if (options.has("shadow")) {
        result.look.has_shadow = toBool(options.placeOf("shadow"), "true or false", options.get("shadow"));
    }
    return result;
}

// Numbers too, as they are what a HUD shows most.
std::string shownText(const Args& args) {
    const sol::object value = args[0];
    if (value.get_type() != sol::type::string && value.get_type() != sol::type::number) {
        fail("{} needs a text, got {}", args.call().text(), describe(value));
    }
    value.push();
    std::string text = luaToText(args.lua(), -1);
    lua_pop(args.lua(), 1);
    return text;
}

int drawText(ScriptState& state, const Args& args) {
    expectCount(args, 3, 4);
    const TextOptions options = textOptions(args, 3);
    DrawnText drawn = {shownText(args), numberAt(args, 1, "a number for x"), numberAt(args, 2, "a number for y"), options.look};
    if (options.align != TextAlign::LEFT) {
        const float width = uiOf(state).knowledge->textWidth(drawn.text, drawn.look);
        drawn.x -= options.align == TextAlign::RIGHT ? width : width / 2;
    }
    add(uiOf(state), args.call(), std::move(drawn));
    return 0;
}

int drawTextWidth(ScriptState& state, const Args& args) {
    expectCount(args, 1, 2);
    const TextOptions options = textOptions(args, 1);
    return giveBack(args, uiOf(state).knowledge->textWidth(shownText(args), options.look));
}

int drawFontSize(ScriptState& state, const Args& args) {
    const DrawFont font = toEnum<DrawFont>(args.call(), args.only());
    return giveBack(args, uiOf(state).knowledge->fontSize(font));
}

int drawBox(ScriptState& state, const Args& args) {
    args.expectCount(5);
    add(uiOf(state), args.call(), DrawnBox{rectAt(args, 0), toColor(args.call(), args[4])});
    return 0;
}

int drawHasPictures(ScriptState& state, const Args& args) {
    args.expectCount(0);
    return giveBack(args, uiOf(state).knowledge->hasPictures());
}

int drawHasPicture(ScriptState& state, const Args& args) {
    const TextId picture = args.id("a picture's ID");
    const DrawKnowledge& knowledge = *uiOf(state).knowledge;
    return giveBack(args, knowledge.hasPictures() && knowledge.pictureSize(picture).has_value());
}

int drawPictureSize(ScriptState& state, const Args& args) {
    const DrawKnowledge::Size size = sizeOf(uiOf(state), args.call(), args.id("a picture's ID"));
    giveNumber(args, size.width);
    giveNumber(args, size.height);
    return 2;
}

int drawPicture(ScriptState& state, const Args& args) {
    constexpr int MOST_RIDERS = 20;  // setup.riderCount()
    expectCount(args, 3, 4);
    DrawnPicture drawn;
    drawn.picture = toId(args.call(), "a picture's ID", args[0]);
    const DrawKnowledge::Size size = sizeOf(uiOf(state), args.call(), drawn.picture);
    if (args.count() == 4) {
        const Options options(args, 3, {"width", "height", "turn", "color", "left", "top", "right", "bottom", "mirror", "rider"});
        const auto read = [&options](const char* name, float& value) {
            if (options.has(name)) {
                value = toFloat(options.placeOf(name), "a number", options.get(name));
            }
        };
        read("left", drawn.left);
        read("top", drawn.top);
        read("right", drawn.right);
        read("bottom", drawn.bottom);
        drawn.rect.width = size.width * std::abs(drawn.right - drawn.left);
        drawn.rect.height = size.height * std::abs(drawn.bottom - drawn.top);
        read("width", drawn.rect.width);
        read("height", drawn.rect.height);
        read("turn", drawn.turn);
        drawn.turn *= std::numbers::pi_v<float> / 180;
        if (options.has("color")) {
            drawn.color = toColor(options.placeOf("color"), options.get("color"));
        }
        if (options.has("mirror") && toBool(options.placeOf("mirror"), "true or false", options.get("mirror"))) {
            std::swap(drawn.left, drawn.right);
        }
        if (options.has("rider")) {
            const float rider = toFloat(options.placeOf("rider"), "a rider's number", options.get("rider"));
            if (rider < 1 || rider > MOST_RIDERS || rider != std::floor(rider)) {
                fail("{}: needs a whole number from 1 to {}", options.placeOf("rider").text(), MOST_RIDERS);
            }
            drawn.rider = static_cast<int>(rider);
        }
    } else {
        drawn.rect.width = size.width;
        drawn.rect.height = size.height;
    }
    drawn.rect.x = numberAt(args, 1, "a number for x");
    drawn.rect.y = numberAt(args, 2, "a number for y");
    add(uiOf(state), args.call(), drawn);
    return 0;
}

DrawnCorner toCorner(const CallName& call, const sol::object& given, const DrawColor& color) {
    if (given.get_type() != sol::type::table) {
        fail("{} needs corners such as {{ 10, 20 }}, got {}", call.text(), describe(given));
    }
    const sol::table table = given.as<sol::table>();
    const auto number = [&](const auto& key, const char* what, bool is_needed) {
        const sol::object value = table.raw_get<sol::object>(key);
        return !is_needed && value.get_type() == sol::type::lua_nil ? 0 : toFloat(call, what, value);
    };
    DrawnCorner corner = {number(1, "corners such as { x, y }", true), number(2, "corners such as { x, y }", true), number("u", "a number for u", false),
                          number("v", "a number for v", false), color};
    if (const sol::object own = table.raw_get<sol::object>("color"); own.get_type() != sol::type::lua_nil) {
        corner.color = toColor(call, own);
    }
    return corner;
}

int drawTriangles(ScriptState& state, const Args& args) {
    if (uiOf(state).world_drawing != nullptr) {
        return drawWorldTriangles(uiOf(state), args);
    }
    expectCount(args, 1, 2);
    if (args[0].get_type() != sol::type::table) {
        fail("{} needs a list of corners, got {}", args.call().text(), describe(args[0]));
    }
    DrawnTriangles drawn;
    DrawColor color;
    if (args.count() == 2) {
        const Options options(args, 1, {"color", "picture"});
        if (options.has("color")) {
            color = toColor(options.placeOf("color"), options.get("color"));
        }
        if (options.has("picture")) {
            drawn.picture = toId(options.placeOf("picture"), "a picture's ID", options.get("picture"));
            sizeOf(uiOf(state), args.call(), *drawn.picture);
        }
    }
    const sol::table corners = args[0].as<sol::table>();
    const std::size_t count = corners.size();
    if (count % 3 != 0 || count > MAX_DRAWN) {
        fail("{} needs three corners for each triangle, got {}", args.call().text(), count);
    }
    state.sandbox.useSteps(static_cast<std::int64_t>(count));
    for (std::size_t i = 1; i <= count; i++) {
        drawn.corners.push_back(toCorner(args.call(), corners.raw_get<sol::object>(i), color));
    }
    add(uiOf(state), args.call(), std::move(drawn));
    return 0;
}

DrawRect inBoth(const DrawRect& a, const DrawRect& b) {
    const float x = std::max(a.x, b.x);
    const float y = std::max(a.y, b.y);
    return {x, y, std::max(std::min(a.x + a.width, b.x + b.width) - x, 0.0f), std::max(std::min(a.y + a.height, b.y + b.height) - y, 0.0f)};
}

int drawClip(ScriptState& state, const Args& args) {
    args.expectCount(5);
    UiState& ui = uiOf(state);
    const DrawRect rect = rectAt(args, 0);
    expectFunction(args.call(), args[4]);
    const std::optional<DrawRect> before = ui.clip;
    const DrawRect inside = before ? inBoth(*before, rect) : rect;
    add(ui, args.call(), DrawnClip{inside});
    // Lua's errors are C++ exceptions, so this also runs when the function fails.
    struct Restore {
        UiState& ui;
        const std::optional<DrawRect>& before;
        ~Restore() {
            ui.clip = before;
            ui.drawing->push_back(DrawnClip{before});
        }
    } restore{ui, before};
    ui.clip = inside;
    args[4].push(args.lua());
    lua_call(args.lua(), 0, 0);
    return 0;
}

// --- hud ---

HudPiece& pieceAt(UiState& state, const Args& args) {
    const std::string id = toText(args.call(), "the ID of a piece", args[0]);
    const auto found = std::ranges::find(state.hud, id, &HudPiece::id);
    if (found == state.hud.end()) {
        fail("{}: there is no '{}'; if it is another mod's, name that mod in \"needs\"", args.call().text(), id);
    }
    return *found;
}

void readPiece(const Args& args, int number, HudPiece& piece) {
    if (args.count() <= number) {
        return;
    }
    const Options options(args, number, {"order", "whole_window"});
    if (options.has("order")) {
        piece.order = toFloat(options.placeOf("order"), "a number", options.get("order"));
    }
    if (options.has("whole_window")) {
        piece.is_for_window = toBool(options.placeOf("whole_window"), "true or false", options.get("whole_window"));
    }
}

void sortHud(UiState& state) { std::ranges::stable_sort(state.hud, {}, &HudPiece::order); }

int hudAdd(ScriptState& state, const Args& args) {
    expectSetUp(state, args.call());
    expectCount(args, 2, 3);
    UiState& ui = uiOf(state);
    HudPiece piece;
    piece.id = newId(state, args);
    if (std::ranges::find(ui.hud, piece.id, &HudPiece::id) != ui.hud.end()) {
        fail("{}: '{}' is there already", args.call().text(), piece.id);
    }
    expectFunction(args.call(), args[1]);
    piece.mod = state.mod;
    piece.function = args[1];
    readPiece(args, 2, piece);
    ui.hud.push_back(std::move(piece));
    sortHud(ui);
    return 0;
}

int hudReplace(ScriptState& state, const Args& args) {
    expectSetUp(state, args.call());
    expectCount(args, 2, 3);
    HudPiece& piece = pieceAt(uiOf(state), args);
    expectFunction(args.call(), args[1]);
    HudPiece changed = piece;
    readPiece(args, 2, changed);
    changed.mod = state.mod;
    changed.function = args[1];
    changed.costly_errors = 0;
    changed.is_off = false;
    piece = std::move(changed);
    sortHud(uiOf(state));
    return 0;
}

int hudMove(ScriptState& state, const Args& args) {
    expectSetUp(state, args.call());
    args.expectCount(3);
    HudPiece& piece = pieceAt(uiOf(state), args);
    piece.x += numberAt(args, 1, "how far to the right");
    piece.y += numberAt(args, 2, "how far down");
    return 0;
}

int hudRemove(ScriptState& state, const Args& args) {
    expectSetUp(state, args.call());
    args.expectCount(1);
    UiState& ui = uiOf(state);
    ui.hud.erase(ui.hud.begin() + (&pieceAt(ui, args) - ui.hud.data()));
    return 0;
}

int hudNames(ScriptState& state, const Args& args) {
    args.expectCount(0);
    sol::table names = state.sandbox.lua().create_table();
    for (const HudPiece& piece : uiOf(state).hud) {
        names.add(piece.id);
    }
    return giveBack(args, names);
}

// --- menu ---

void expectInput(const ScriptState& state, const CallName& call) {
    if (state.moment != Moment::INPUT) {
        fail("{} only works when the player does something in a menu, such as in on_use", call.text());
    }
}

std::string menuId(const UiState& state, const Args& args) {
    const std::string id = toText(args.call(), "a menu's ID", args[0]);
    if (!state.menus.contains(id)) {
        fail("{}: there is no menu '{}'; if it is another mod's, name that mod in \"needs\"", args.call().text(), id);
    }
    return id;
}

MenuEntry menuEntry(const ScriptState& state, const Args& args) {
    const Options options(args, 1, {"title", "title_key", "status", "help", "help_key", "rows", "look", "width", "value_left", "top", "wait", "on_back", "on_wheel", "on_click", "draw",
                                    "background", "left", "bottom", "size", "row_height", "confirm_key", "back_key", "has_confirm", "has_back", "has_hints", "lasts", "on_end",
                                    "first_key", "on_letters", "on_erase", "on_start", "on_shoulder"});
    for (const char* const name : {"rows", "on_back", "on_wheel", "on_click", "on_end", "on_letters", "on_erase", "on_start", "on_shoulder", "draw"}) {
        if (options.has(name)) {
            expectFunction(options.placeOf(name), options.get(name));
        }
    }
    if (!options.has("rows") && !options.has("draw")) {
        fail("{} needs rows or draw, or there is nothing to see", args.call().text());
    }
    return {state.mod, args[1].as<sol::table>()};
}

int menuAdd(ScriptState& state, const Args& args) {
    expectSetUp(state, args.call());
    args.expectCount(2);
    const std::string id = newId(state, args);
    if (uiOf(state).menus.contains(id)) {
        fail("{}: '{}' is there already", args.call().text(), id);
    }
    uiOf(state).menus.emplace(id, menuEntry(state, args));
    return 0;
}

int menuReplace(ScriptState& state, const Args& args) {
    expectSetUp(state, args.call());
    args.expectCount(2);
    const std::string id = menuId(uiOf(state), args);
    uiOf(state).menus[id] = menuEntry(state, args);
    return 0;
}

int menuAddRow(ScriptState& state, const Args& args) {
    expectSetUp(state, args.call());
    expectCount(args, 2, 3);
    RowChange change;
    change.menu = menuId(uiOf(state), args);
    change.mod = state.mod;
    expectFunction(args.call(), args[1]);
    change.make = args[1];
    if (args.count() == 3) {
        const Options options(args, 2, {"before", "after"});
        change.is_before = options.has("before");
        if (change.is_before || options.has("after")) {
            change.key = options.text(change.is_before ? "before" : "after");
        }
    }
    uiOf(state).row_changes.push_back(std::move(change));
    return 0;
}

int menuRemoveRow(ScriptState& state, const Args& args) {
    expectSetUp(state, args.call());
    args.expectCount(2);
    uiOf(state).row_changes.push_back({menuId(uiOf(state), args), state.mod, {}, toText(args.call(), "a row's key", args[1])});
    return 0;
}

int menuOpen(ScriptState& state, const Args& args) {
    expectInput(state, args.call());
    args.expectCount(1);
    openMenu(uiOf(state), menuId(uiOf(state), args));
    return 0;
}

int menuClose(ScriptState& state, const Args& args) {
    expectInput(state, args.call());
    args.expectCount(0);
    if (!uiOf(state).open.empty()) {
        uiOf(state).open.pop_back();
    }
    return 0;
}

int menuIsOpen(ScriptState& state, const Args& args) {
    const std::string id = toText(args.call(), "a menu's ID", args.only());
    return giveBack(args, std::ranges::find(uiOf(state).open, id, &UiScripts::OpenMenu::id) != uiOf(state).open.end());
}

int menuSelect(ScriptState& state, const Args& args) {
    expectInput(state, args.call());
    const std::string key = toText(args.call(), "a row's key", args.only());
    if (!uiOf(state).open.empty()) {
        uiOf(state).open.back().select = key;
    }
    return 0;
}

int menuSelected(ScriptState& state, const Args& args) {
    args.expectCount(0);
    const UiState& ui = uiOf(state);
    return ui.open.empty() || ui.open.back().selected.empty() ? giveBack(args, sol::lua_nil) : giveBack(args, ui.open.back().selected);
}

int menuShowMessage(ScriptState& state, const Args& args) {
    expectInput(state, args.call());
    uiOf(state).message = toText(args.call(), "a text", args.only());
    return 0;
}

constexpr GameFunction UI_FUNCTIONS[] = {
    {"hud", "add", hudAdd},
    {"hud", "replace", hudReplace},
    {"hud", "move", hudMove},
    {"hud", "remove", hudRemove},
    {"hud", "names", hudNames},
    {"draw", "text", drawText},
    {"draw", "textWidth", drawTextWidth},
    {"draw", "fontSize", drawFontSize},
    {"draw", "box", drawBox},
    {"draw", "picture", drawPicture},
    {"draw", "hasPicture", drawHasPicture},
    {"draw", "pictureSize", drawPictureSize},
    {"draw", "hasPictures", drawHasPictures},
    {"draw", "triangles", drawTriangles},
    {"draw", "clip", drawClip},
    {"menu", "add", menuAdd},
    {"menu", "replace", menuReplace},
    {"menu", "addRow", menuAddRow},
    {"menu", "removeRow", menuRemoveRow},
    {"menu", "open", menuOpen},
    {"menu", "close", menuClose},
    {"menu", "isOpen", menuIsOpen},
    {"menu", "select", menuSelect},
    {"menu", "selected", menuSelected},
    {"menu", "showMessage", menuShowMessage},
    {"", "color", makeColor},
};

// --- The program's own functions ---

UiValue fromLua(ScriptState& state, const sol::object& value, int depth = 0) {
    switch (value.get_type()) {
    case sol::type::boolean: return value.as<bool>();
    case sol::type::number: return value.as<double>();
    case sol::type::string: return value.as<std::string>();
    case sol::type::table: break;
    default: return {};
    }
    if (depth == MAX_VALUE_DEPTH) {
        throw ScriptProblem("too many tables inside of each other");
    }
    const sol::table table = value.as<sol::table>();
    const std::size_t length = table.size();
    if (length > 0) {
        UiValue::List list;
        for (std::size_t i = 1; i <= length; i++) {
            state.sandbox.useSteps(10);
            list.push_back(fromLua(state, table.raw_get<sol::object>(i), depth + 1));
        }
        return list;
    }
    UiValue::Fields fields;
    for (const auto& [name, entry] : table) {
        state.sandbox.useSteps(10);
        if (name.get_type() == sol::type::string) {
            fields[name.as<std::string>()] = fromLua(state, entry, depth + 1);
        }
    }
    return fields;
}

int callProgramFunction(lua_State* lua) {
    return runForLua(lua, [lua] {
        UiState& state = *static_cast<UiState*>(lua_touserdata(lua, lua_upvalueindex(1)));
        const UiFunction& function = *static_cast<const UiFunction*>(lua_touserdata(lua, lua_upvalueindex(2)));
        const Args args(lua, function.module.c_str(), function.name.c_str());
        if (function.use == UiUse::COMMAND) {
            expectInput(state, args.call());
        }
        std::vector<UiValue> values;
        for (int i = 0; i < args.count(); i++) {
            values.push_back(fromLua(state, args[i]));
        }
        const UiValue result = function.run(UiArgs(args.call().text(), std::move(values)));
        return giveBack(args, toLua(state.sandbox.lua(), result));
    });
}

void addProgramFunctions(UiState& state, ScriptMod& mod) {
    sol::state_view lua = state.sandbox.lua();
    lua_State* const raw = lua.lua_state();
    std::map<std::string, sol::table> modules;
    for (const UiFunction& function : *state.functions) {
        const auto [module, is_new] = modules.try_emplace(function.module);
        if (is_new) {
            module->second = lua.create_table();
        }
        lua_pushlightuserdata(raw, &state);
        lua_pushlightuserdata(raw, const_cast<UiFunction*>(&function));
        lua_pushcclosure(raw, callProgramFunction, 2);
        module->second.raw_set(function.name, sol::object(raw, -1));
        lua_pop(raw, 1);
    }
    for (const auto& [name, functions] : modules) {
        mod.globals.raw_set(name, strictTable(lua, name, functions));
    }
}

// A function of a script's that somebody outside keeps. The members go in the reverse order: the function before the state
// that it is in, which `call` may be the last to have.
struct ScriptCall {
    CallScript call;
    ScriptMod* mod;
    sol::object function;
    void operator()(const std::vector<UiValue>& values) const { call(*mod, function, values); }
};

// A text of the script's own, or the words for a key.
std::string rowText(const Options& options, const char* name, const char* key_name = nullptr) {
    if (key_name != nullptr && options.has(key_name)) {
        return langText(options.text(key_name));
    }
    const sol::object value = options.get(name);
    if (value.get_type() == sol::type::lua_nil) {
        return {};
    }
    if (value.get_type() == sol::type::number) {
        value.push();
        std::string text = luaToText(value.lua_state(), -1);
        lua_pop(value.lua_state(), 1);
        return text;
    }
    return options.text(name);
}

}  // namespace

sol::object toLua(sol::state_view lua, const UiValue& value) {
    if (const auto* const boolean = value.get<bool>()) {
        return sol::make_object(lua, *boolean);
    }
    if (const auto* const number = value.get<double>()) {
        const bool is_whole = *number == std::floor(*number) && std::abs(*number) < 1e15;
        return is_whole ? sol::make_object(lua, static_cast<lua_Integer>(*number)) : sol::make_object(lua, *number);
    }
    if (const auto* const text = value.get<std::string>()) {
        return sol::make_object(lua, *text);
    }
    if (const auto* const list = value.get<UiValue::List>()) {
        sol::table table = lua.create_table(static_cast<int>(list->size()));
        int number = 0;
        for (const UiValue& entry : *list) {
            table.raw_set(++number, toLua(lua, entry));
        }
        return table;
    }
    if (const auto* const fields = value.get<UiValue::Fields>()) {
        sol::table table = lua.create_table();
        for (const auto& [name, entry] : *fields) {
            table.raw_set(name, toLua(lua, entry));
        }
        return table;
    }
    return sol::make_object(lua, sol::lua_nil);
}

// --- What the program's functions were given ---

void UiArgs::fail(const std::string& problem) const { throw ScriptProblem(m_function + ": " + problem); }

void UiArgs::failNeeds(const std::string& what, std::size_t number) const {
    std::string given = "nil";
    if (number < m_values.size()) {
        const UiValue& value = m_values[number];
        const auto* const text = value.get<std::string>();
        const auto* const amount = value.get<double>();
        const auto* const boolean = value.get<bool>();
        given = text != nullptr      ? "'" + text->substr(0, 60) + "'"
                : amount != nullptr  ? std::format("number {}", *amount)
                : boolean != nullptr ? (*boolean ? "true" : "false")
                : value.isNil()      ? "nil"
                                     : "table";
    }
    throw ScriptProblem(std::format("{} needs {}, got {}", m_function, what, given));
}

std::string UiArgs::text(std::size_t number) const {
    const auto* const text = number < m_values.size() ? m_values[number].get<std::string>() : nullptr;
    if (text == nullptr) {
        failNeeds("a text", number);
    }
    return *text;
}

bool UiArgs::boolean(std::size_t number) const {
    const auto* const value = number < m_values.size() ? m_values[number].get<bool>() : nullptr;
    if (value == nullptr) {
        failNeeds("true or false", number);
    }
    return *value;
}

double UiArgs::number(std::size_t number) const {
    const auto* const value = number < m_values.size() ? m_values[number].get<double>() : nullptr;
    if (value == nullptr || !std::isfinite(*value)) {
        failNeeds("a number", number);
    }
    return *value;
}

int UiArgs::whole(std::size_t number, int least, int most) const {
    const auto* const value = number < m_values.size() ? m_values[number].get<double>() : nullptr;
    if (value == nullptr || *value != std::floor(*value) || *value < least || *value > most) {
        failNeeds(std::format("a whole number from {} to {}", least, most), number);
    }
    return static_cast<int>(*value);
}

UiArgs UiArgs::fields(std::size_t number, const std::vector<std::string>& known) const {
    const auto* const fields = number < m_values.size() ? m_values[number].get<UiValue::Fields>() : nullptr;
    if (fields == nullptr) {
        failNeeds("its options as { name = value }", number);
    }
    for (const auto& [name, value] : *fields) {
        if (std::ranges::find(known, name) == known.end()) {
            throw ScriptProblem(std::format("{} has no option '{}'", m_function, name));
        }
    }
    return {m_function, {*fields}};
}

UiArgs UiArgs::field(const std::string& name) const {
    const auto* const fields = m_values.empty() ? nullptr : m_values[0].get<UiValue::Fields>();
    const auto found = fields != nullptr ? fields->find(name) : UiValue::Fields::const_iterator{};
    return {m_function + ": " + name, {fields != nullptr && found != fields->end() ? found->second : UiValue()}};
}

// --- For ui_drawing.cpp ---

DrawColor toColor(const CallName& call, const sol::object& value) {
    value.push();
    const std::int64_t packed = lua_isinteger(value.lua_state(), -1) ? lua_tointeger(value.lua_state(), -1) : 0;
    lua_pop(value.lua_state(), 1);
    if (packed >> 32 != COLOR_MARK) {
        fail("{} needs a colour such as color(1, 0.5, 0), got {}", call.text(), describe(value));
    }
    const auto part = [packed](int shift) { return static_cast<float>(packed >> shift & 0xFF) / 255; };
    return {part(24), part(16), part(8), part(0)};
}

DrawKnowledge::Size sizeOf(const UiState& state, const CallName& call, const TextId& picture) {
    if (!state.knowledge->hasPictures()) {
        fail("{}: the pictures come from the ROM and aren't ready yet; ask draw.hasPictures() first", call.text());
    }
    const std::optional<DrawKnowledge::Size> size = state.knowledge->pictureSize(picture);
    if (!size) {
        fail("{}: there is no picture '{}'", call.text(), picture.text());
    }
    return *size;
}

void expectSetUp(const ScriptState& state, const CallName& call) {
    if (state.moment != Moment::LOADING && state.moment != Moment::INPUT) {
        fail("{} only works while ui.lua loads, or when the player does something in a menu", call.text());
    }
}

std::string newId(const ScriptState& state, const Args& args) {
    const TextId id = toId(args.call(), "an ID", args[0]);
    if (id.mod() != state.mod->id) {
        fail("{}: the ID must begin with this mod's own, '{}:', got '{}'", args.call().text(), state.mod->id, id.text());
    }
    return id.text();
}

// --- For ui_scripts.cpp ---

void addUiFunctions(UiState& state, ScriptMod& mod) {
    sol::state_view lua = state.sandbox.lua();
    addModules(state, mod, {UI_FUNCTIONS, worldDrawingFunctions()});
    addProgramFunctions(state, mod);
    addEnum<RowType>(lua, mod.globals);
    addEnum<MenuLook>(lua, mod.globals);
    addEnum<DrawFont>(lua, mod.globals);
    addEnum<TextAlign>(lua, mod.globals);
    addEnum<HudStyle>(lua, mod.globals);
    sol::table colors = lua.create_table();
    for (const auto& [name, color] : COLORS) {
        colors.raw_set(name, packColor(color));
    }
    mod.globals.raw_set("Color", strictTable(lua, "Color", colors));
}

sol::table viewForLua(UiState& state, const ScriptMod& mod, const UiView& view) {
    sol::state_view lua = state.sandbox.lua();
    auto [found, is_new] = state.views.try_emplace(&mod);
    UiState::ViewTable& table = found->second;
    if (is_new) {
        table.values = lua.create_table();
        const sol::object missing = sol::make_object(lua, sol::as_function([](const sol::object& values, const sol::object& key) -> sol::object {
            if (key.get_type() == sol::type::string && key.as<std::string>() == "rider") {
                return sol::make_object(values.lua_state(), sol::lua_nil);  // the whole window of several players
            }
            fail("view has no {}", describe(key));
        }));
        table.shown = strictTable(lua, "view", table.values, missing);
        table.values.raw_set("height", static_cast<int>(VIEW_HEIGHT));
        table.values.raw_set("race", mod.globals.raw_get<sol::object>("race"));
    }
    table.values.raw_set("width", view.width);
    table.values.raw_set("pixel", view.pixel);
    table.values.raw_set("players", view.players);
    table.values.raw_set("column", view.column + 1);
    table.values.raw_set("row", view.row + 1);
    table.values.raw_set("seconds", view.seconds);
    const bool is_there = state.world != nullptr && state.world->riders.find(view.rider) != nullptr;
    table.values.raw_set("rider", riderForLua(state, is_there ? view.rider : RiderId()));
    return table.shown;
}

void openMenu(UiState& state, const std::string& id) {
    const auto found = std::ranges::find(state.open, id, &UiScripts::OpenMenu::id);
    if (found != state.open.end()) {
        state.open.erase(found + 1, state.open.end());  // back to it
        return;
    }
    state.open.push_back({id, ++state.opened, {}, {}});
}

UiRow readRow(ScriptMod& mod, const sol::object& given, const CallScript& call) {
    const CallName name = {"", "a menu's row"};
    const Options options(name, given,
                          {"kind", "key", "label", "label_key", "value", "value_key", "right", "note", "note_key", "help", "help_key", "is_enabled", "color", "on_use",
                           "on_change", "on_text", "min", "max", "step", "shown", "text", "max_length", "has_left", "has_right", "size", "indent", "gap",
                           "x", "y", "width", "height", "has_brackets", "on_up_down"});
    UiRow row;
    row.type = toEnum<RowType>(options.placeOf("kind"), options.get("kind"));
    row.label = rowText(options, "label", "label_key");
    row.right = rowText(options, "right");
    row.note = rowText(options, "note", "note_key");
    row.help = rowText(options, "help", "help_key");
    row.key = options.has("key") ? options.text("key") : options.has("label_key") ? options.text("label_key") : row.label;
    if (options.has("is_enabled")) {
        row.is_enabled = toBool(options.placeOf("is_enabled"), "true or false", options.get("is_enabled"));
    }
    if (options.has("color")) {
        row.color = toColor(options.placeOf("color"), options.get("color"));
    }
    const auto readBool = [&options](const char* name, bool& value) {
        if (options.has(name)) {
            value = toBool(options.placeOf(name), "true or false", options.get(name));
        }
    };
    const auto readNumber = [&options](const char* name, float& value) {
        if (options.has(name)) {
            value = toFloat(options.placeOf(name), "a number", options.get(name));
        }
    };
    readBool("has_left", row.has_left);
    readBool("has_right", row.has_right);
    readNumber("indent", row.indent);
    readNumber("gap", row.gap);
    if (options.has("size")) {
        options.readPositive("size", row.size.emplace());
    }
    if (options.has("x") != options.has("y")) {
        fail("{} needs both x and y, or neither", name.text());
    }
    if (options.has("x")) {
        readNumber("x", row.x.emplace());
        readNumber("y", row.y.emplace());
        if (options.has("width")) {
            options.readPositive("width", row.width.emplace());
        }
        if (options.has("height")) {
            options.readPositive("height", row.height.emplace());
        }
    }
    readBool("has_brackets", row.has_brackets);
    // Without its function a row can be chosen, but does nothing.
    const auto function = [&](const char* option) -> std::optional<ScriptCall> {
        if (!options.has(option) || !row.is_enabled) {
            return std::nullopt;
        }
        expectFunction(options.placeOf(option), options.get(option));
        return ScriptCall{call, &mod, options.get(option)};
    };
    if (const auto use = function("on_use")) {
        row.use = [run = *use] { run({}); };
    }
    if (row.type == RowType::SLIDER) {
        row.number = toFloat(options.placeOf("value"), "a number", options.get("value"));
        row.least = toFloat(options.placeOf("min"), "a number", options.get("min"));
        row.most = toFloat(options.placeOf("max"), "a number", options.get("max"));
        float step = (row.most - row.least) / 10;
        options.readPositive("step", step);
        if (row.most <= row.least) {
            fail("{} must be more than min", options.placeOf("max").text());
        }
        row.value = rowText(options, options.has("shown") ? "shown" : "value");
        if (const auto change = function("on_change")) {
            const auto slide = [run = *change, least = row.least, most = row.most, step](float number) {
                // On one of its steps, counted from the lower end.
                const float wanted = std::clamp(least + std::round((number - least) / step) * step, least, most);
                run({wanted});
            };
            row.slide = slide;
            row.change = [slide, number = row.number, step](int direction) { slide(number + static_cast<float>(direction) * step); };
        }
        return row;
    }
    row.value = rowText(options, "value", "value_key");
    if (row.type == RowType::CHOICE) {
        if (const auto change = function("on_change")) {
            row.change = [run = *change](int direction) { run({direction}); };
        }
        if (const auto up_down = function("on_up_down")) {
            row.up_down = [run = *up_down](int direction) { run({direction}); };
        }
    }
    if (row.type == RowType::TEXT) {
        constexpr float MAX_LENGTH = 4096;
        float max_length = 64;
        options.readPositive("max_length", max_length);
        row.max_length = static_cast<int>(std::min(max_length, MAX_LENGTH));
        row.text = options.has("text") ? options.text("text") : "";
        row.value = options.has("value") || options.has("value_key") ? row.value : row.text;
        if (const auto type_text = function("on_text")) {
            row.type_text = [run = *type_text](const std::string& text) { run({text}); };
        }
    }
    return row;
}

UiMenu readMenu(const std::string& id, const MenuEntry& entry, const std::function<std::string(const sol::object&)>& callForText) {
    const auto get = [&entry](const char* name) { return entry.options.raw_get<sol::object>(name); };
    const auto has = [&get](const char* name) { return get(name).get_type() != sol::type::lua_nil; };
    const auto place = [&id](const char* name) { return CallName{"", id.c_str(), name}; };
    const auto text = [&](const char* name) {
        const sol::object value = get(name);
        return value.get_type() == sol::type::function ? callForText(value) : toText(place(name), "a text", value);
    };
    UiMenu menu;
    if (has("look")) {
        menu.look = toEnum<MenuLook>(place("look"), get("look"));
    }
    if (has("title_key") || has("title")) {
        menu.title = has("title_key") ? langText(text("title_key")) : text("title");
    }
    if (has("status")) {
        menu.status = text("status");
    }
    if (has("help_key") || has("help")) {
        menu.help = has("help_key") ? langText(text("help_key")) : text("help");
    }
    const auto readNumber = [&](const char* name, std::optional<float>& value) {
        if (has(name)) {
            value = toFloat(place(name), "a number", get(name));
        }
    };
    readNumber("width", menu.width);
    readNumber("value_left", menu.value_left);
    readNumber("top", menu.top);
    readNumber("left", menu.left);
    readNumber("bottom", menu.bottom);
    readNumber("size", menu.size);
    readNumber("row_height", menu.row_height);
    if (has("background")) {
        const std::string picture = text("background");
        if (!TextId::parse(picture)) {
            fail("{}: '{}' is no picture's ID", place("background").text(), picture);
        }
        menu.background = picture;
    }
    if (has("confirm_key")) {
        menu.confirm = langText(text("confirm_key"));
    }
    if (has("back_key")) {
        menu.back = langText(text("back_key"));
    }
    if (has("has_confirm")) {
        menu.has_confirm = toBool(place("has_confirm"), "true or false", get("has_confirm"));
    }
    if (has("has_back")) {
        menu.has_back = toBool(place("has_back"), "true or false", get("has_back"));
    }
    if (has("has_hints")) {
        menu.has_hints = toBool(place("has_hints"), "true or false", get("has_hints"));
    }
    readNumber("lasts", menu.lasts);
    if (has("wait")) {
        menu.wait = toFloat(place("wait"), "a number of seconds", get("wait"));
    }
    if (has("first_key")) {
        menu.first = text("first_key");
    }
    menu.has_letters = has("on_letters");
    menu.has_start = has("on_start");
    menu.has_shoulders = has("on_shoulder");
    menu.has_wheel = has("on_wheel");
    menu.has_click = has("on_click");
    return menu;
}
