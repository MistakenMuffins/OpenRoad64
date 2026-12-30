#include "mods/ui_scripts.hpp"

#include <algorithm>
#include <format>
#include <utility>

#include "core/lang.hpp"
#include "debug/log.hpp"
#include "mods/lua_talk.hpp"
#include "mods/ui_api.hpp"

namespace {

constexpr const char* UI_FILE = "ui.lua";
constexpr int MAX_COSTLY_ERRORS = 3;  // then a piece of the HUD is switched off, or every picture would be slow
// Of one piece, or one function of a menu's. The time is only for what counts as few steps, so it is long: a busy PC may
// take a while to get to it.
constexpr TimeLimit PIECE_LIMIT = {1'000'000, std::chrono::milliseconds(250)};

// Nothing to draw on, so that the scripts always have something to ask.
class NoKnowledge final : public DrawKnowledge {
public:
    float textWidth(const std::string& text, const TextLook& look) const override { return static_cast<float>(text.size()) * look.size; }
    float fontSize(DrawFont) const override { return 0; }
    bool hasPictures() const override { return false; }
    std::optional<Size> pictureSize(const TextId&) const override { return std::nullopt; }
};
const NoKnowledge NO_KNOWLEDGE;

// Sets what runs now, and forgets it again.
class Turn {
public:
    Turn(UiState& state, ScriptMod& mod, Moment moment) : m_state(state) {
        m_state.mod = &mod;
        m_state.moment = moment;
    }
    ~Turn() {
        m_state.mod = nullptr;
        m_state.moment = Moment::NOTHING;
    }
    Turn(const Turn&) = delete;
    Turn& operator=(const Turn&) = delete;

private:
    UiState& m_state;
};

// A script's function called the program, which called a script again. The sandbox can't do that.
bool isBusy(const UiState& state) {
    if (state.mod != nullptr) {
        LOG_ERROR("lua", "{} was still running when ui.lua was needed again", state.mod->id);
    }
    return state.mod != nullptr;
}

// The function and its arguments are on Lua's stack, as many results come back there. False if it failed, which is logged.
bool runScript(UiState& state, ScriptMod& mod, Moment moment, int arguments, int results, bool* is_costly = nullptr) {
    const Turn turn(state, mod, moment);
    const std::optional<ScriptError> error = state.sandbox.call(*mod.memory, arguments, results, moment == Moment::INPUT ? EVENT_LIMIT : PIECE_LIMIT);
    if (error && std::exchange(state.stopped_in, nullptr) == nullptr) {  // else it was another mod, which is in the log already
        logScriptError(state, mod, *error);
        if (is_costly != nullptr) {
            *is_costly = error->is_costly;
        }
    }
    return !error;
}

// For what is wrong with something that a function gave back: it says where that function begins.
void logWrongResult(UiState& state, const ScriptMod& mod, const sol::object& function, const std::string& problem) {
    lua_State* const lua = state.sandbox.lua().lua_state();
    lua_Debug place;
    function.push(lua);
    lua_getinfo(lua, ">S", &place);
    ScriptError error;
    error.file = place.short_src;
    error.line = std::max(place.linedefined, 1);
    error.text = std::format("{}:{}: the function that starts here gave back something wrong: {}", error.file, error.line, problem);
    logScriptError(state, mod, error);
}

void runInput(UiState& state, ScriptMod& mod, const sol::object& function, const std::vector<UiValue>& values) {
    if (isBusy(state)) {
        return;
    }
    function.push();
    for (const UiValue& value : values) {
        toLua(state.sandbox.lua(), value).push();
    }
    if (!runScript(state, mod, Moment::INPUT, static_cast<int>(values.size()), 0)) {
        state.message = langText("ui.failed", {{"mod", mod.id}});
    }
}

class LuaUiScripts final : public UiScripts {
public:
    LuaUiScripts() { m_state = makeState(); }

    void addFunction(UiFunction function) override { m_functions->push_back(std::move(function)); }

    std::vector<std::string> functionNames() const override {
        std::vector<std::string> names;
        for (const UiFunction& function : *m_functions) {
            names.push_back(function.module + "." + function.name);
        }
        return names;
    }

    void setSound(std::function<bool(const std::string& name)> play_page, std::function<std::string()> song, std::function<void()> next_song) override {
        m_sound = {std::move(play_page), std::move(song), std::move(next_song)};
        m_state->program_sound = m_sound;
    }

    const Cues& cues() const override { return m_state->own_cues; }
    Cues takeCues() override {
        // What has a place in a race goes with it.
        std::erase_if(m_state->own_cues.all, [world = m_state->world](const Cue& cue) {
            return world == nullptr ? cue.has_place || cue.rider || cue.vehicle || cue.object : cue.rider && world->riders.find(cue.rider) == nullptr;
        });
        Cues cues = m_state->own_cues;
        std::erase_if(m_state->own_cues.all, [](const Cue& cue) { return !cue.lasts; });
        m_state->own_cues.stopped.clear();
        return cues;
    }

    void setKnowledge(const DrawKnowledge* knowledge) override {
        m_knowledge = knowledge;
        m_state->knowledge = knowledge;
    }

    void load(const std::vector<Mod>& mods, std::vector<std::string>& problems) override {
        const std::shared_ptr<UiState> old = std::exchange(m_state, makeState());
        m_state->world = old->world;
        m_state->own_riders = old->own_riders;
        m_state->own_cues.last_number = old->own_cues.last_number;
        takeOptions(*m_state, mods);
        for (const Mod& mod : mods) {
            if (mod.files.contains(UI_FILE)) {
                loadMod(mod, problems);
            }
        }
        // What is open stays open.
        m_state->open = std::move(old->open);
        m_state->opened = old->opened;
        std::erase_if(m_state->open, [this](const OpenMenu& menu) { return !hasMenu(menu.id); });
    }

    void setRace(const World* world, std::span<const RiderId> own_riders) override {
        constexpr std::size_t SPARE_RIDERS = 16;
        constexpr std::size_t SPARE_THINGS = 200;
        m_state->world = world;
        m_state->own_riders.assign(own_riders.begin(), own_riders.end());
        if (world != nullptr && (m_state->riders.size() > world->riders.size() + SPARE_RIDERS || m_state->people.tables.size() > world->people.size() + SPARE_THINGS ||
                                 m_state->vehicles.tables.size() > world->vehicles.size() + SPARE_THINGS || m_state->objects.tables.size() > world->objects.size() + SPARE_THINGS)) {
            forgetOldRiders(*m_state);
        }
    }

    void raceStarted() override {
        m_state->particles.clear();
        std::erase_if(m_state->own_cues.all, [](const Cue& cue) { return cue.has_place || cue.rider || cue.vehicle || cue.object; });
        sendToAll(RaceEvent::RACE_START, [] { return 0; });
    }

    void raceEnded() override {
        sendToAll(RaceEvent::RACE_END, [] { return 0; });
    }

    void sendRideEvents(std::span<const RideEvent> events) override {
        for (const RideEvent& event : events) {
            sendToAll(RaceEvent::RIDE, [this, &event] {
                rideEventForLua(*m_state, event).push();
                return 1;
            });
        }
    }

    // --- HUD ---

    DrawList drawHud(const UiView& view, bool is_whole_window) override {
        DrawList all;
        if (isBusy(*m_state)) {
            return all;
        }
        for (HudPiece& piece : m_state->hud) {
            if (piece.is_for_window != is_whole_window || piece.is_off) {
                continue;
            }
            bool is_costly = false;
            DrawList drawn = draw(*piece.mod, piece.function, view, &is_costly);
            noteCost(piece, is_costly);
            move(drawn, piece.x, piece.y);
            all.insert(all.end(), std::make_move_iterator(drawn.begin()), std::make_move_iterator(drawn.end()));
        }
        return all;
    }

    std::vector<std::string> hudNames() const override {
        std::vector<std::string> names;
        for (const HudPiece& piece : m_state->hud) {
            names.push_back(piece.id);
        }
        return names;
    }

    // --- In the world ---

    bool hasWorldDrawings() const override { return !m_state->world_pieces.empty(); }

    WorldDrawList drawWorld(const UiView& view, WorldEye& eye, const PicturePlaces& places) override {
        WorldDrawList all;
        if (isBusy(*m_state)) {
            return all;
        }
        m_state->places = &places;
        for (HudPiece& piece : m_state->world_pieces) {
            if (piece.is_off) {
                continue;
            }
            WorldDrawList drawn;
            WorldEye wanted = eye;
            m_state->world_drawing = &drawn;
            m_state->things_drawn = 0;
            m_state->eye = &wanted;
            bool is_costly = false;
            piece.function.push();
            viewForLua(*m_state, *piece.mod, view).push();
            const bool is_fine = runScript(*m_state, *piece.mod, Moment::SHOWING, 1, 0, &is_costly);
            m_state->world_drawing = nullptr;
            m_state->eye = nullptr;
            noteCost(piece, is_costly);
            if (is_fine) {
                eye = wanted;
                append(all.sprites, drawn.sprites);
                append(all.models, drawn.models);
                append(all.lines, drawn.lines);
                append(all.triangles, drawn.triangles);
            }
        }
        m_state->places = nullptr;
        return all;
    }

    std::vector<NewParticle> takeParticles() override { return std::exchange(m_state->particles, {}); }

    void changeOptions(const std::map<TextId, OptionValue>& values) override {
        for (auto& [name, option] : m_state->options) {
            const auto found = values.find(name);
            option.value = found != values.end() ? found->second : option.value;
        }
    }

    // --- Menus ---

    std::vector<OpenMenu>& openMenus() override { return m_state->open; }
    void open(const std::string& id) override { openMenu(*m_state, id); }
    void closeMenus() override { m_state->open.clear(); }
    bool hasMenu(const std::string& id) const override { return m_state->menus.contains(id); }

    std::optional<UiMenu> menu(const std::string& id) override {
        const std::optional<MenuEntry> entry = entryOf(id);
        if (!entry) {
            return std::nullopt;
        }
        bool has_failed = false;
        const auto callForText = [&](const sol::object& function) {
            function.push();
            if (!runScript(*m_state, *entry->mod, Moment::SHOWING, 0, 1)) {
                has_failed = true;
                return std::string();
            }
            const sol::object text = sol::stack::pop<sol::object>(m_state->sandbox.lua().lua_state());
            return text.get_type() == sol::type::string ? text.as<std::string>() : std::string();
        };
        try {
            UiMenu menu = readMenu(id, *entry, callForText);
            return has_failed ? std::nullopt : std::optional(std::move(menu));
        } catch (const ScriptProblem& problem) {
            ScriptError error;
            error.file = entry->mod->id + "/" + UI_FILE;
            error.text = problem.what();
            logScriptError(*m_state, *entry->mod, error);
            return std::nullopt;
        }
    }

    std::optional<std::vector<UiRow>> rows(const std::string& id) override {
        const std::optional<MenuEntry> entry = entryOf(id);
        std::vector<UiRow> rows;
        if (!entry) {
            return std::nullopt;
        }
        if (const sol::object make = entry->options.raw_get<sol::object>("rows"); make.get_type() == sol::type::function) {
            const std::optional<sol::object> list = ask(*entry->mod, make);
            if (!list || !readRows(*entry->mod, make, *list, rows)) {
                return std::nullopt;
            }
        }
        for (const RowChange& change : m_state->row_changes) {
            if (change.menu == id) {
                applyChange(change, rows);
            }
        }
        return rows;
    }

    DrawList drawMenu(const std::string& id, const UiView& view) override {
        const std::optional<MenuEntry> entry = entryOf(id);
        const sol::object function = entry ? entry->options.raw_get<sol::object>("draw") : sol::object();
        return function.valid() && function.get_type() == sol::type::function ? draw(*entry->mod, function, view) : DrawList();
    }

    void goBack(const std::string& id) override {
        const std::shared_ptr<UiState> state = m_state;
        const std::optional<MenuEntry> entry = entryOf(id);
        const sol::object function = entry ? entry->options.raw_get<sol::object>("on_back") : sol::object();
        if (function.valid() && function.get_type() == sol::type::function) {
            function.push();
            if (runScript(*state, *entry->mod, Moment::INPUT, 0, 0)) {
                return;
            }
        }
        if (!state->open.empty() && state->mod == nullptr) {
            state->open.pop_back();
        }
    }

    void end(const std::string& id) override { input(id, "on_end", {}); }
    void turnWheel(const std::string& id, int direction) override { input(id, "on_wheel", {direction}); }
    void click(const std::string& id, float x, float y) override { input(id, "on_click", {x, y}); }
    void typeLetters(const std::string& id, const std::string& letters) override { input(id, "on_letters", {letters}); }
    void eraseLetter(const std::string& id) override { input(id, "on_erase", {}); }
    void pressStart(const std::string& id) override { input(id, "on_start", {}); }
    void pressShoulder(const std::string& id, int direction) override { input(id, "on_shoulder", {direction}); }

    std::string takeMessage() override { return std::exchange(m_state->message, {}); }

private:
    static void noteCost(HudPiece& piece, bool is_costly) {
        if (is_costly && ++piece.costly_errors == MAX_COSTLY_ERRORS) {
            piece.is_off = true;
            LOG_ERROR("lua", "{} used too much time or memory {} times: it is off until the mods are loaded again", piece.id, MAX_COSTLY_ERRORS);
        }
    }

    template <typename T>
    static void append(std::vector<T>& all, std::vector<T>& more) {
        all.insert(all.end(), std::make_move_iterator(more.begin()), std::make_move_iterator(more.end()));
    }

    // `pushArguments` puts them on Lua's stack, anew for each mod so that none sees what another did to them.
    template <typename Push>
    void sendToAll(RaceEvent event, const Push& pushArguments) {
        const std::vector<EventHandler>& handlers = m_state->handlers[static_cast<std::size_t>(event)];
        if (handlers.empty() || isBusy(*m_state)) {
            return;
        }
        for (const EventHandler& handler : handlers) {
            if (handler.mod->is_off) {
                continue;
            }
            bool is_costly = false;
            handler.function.push();
            runScript(*m_state, *handler.mod, Moment::SHOWING, pushArguments(), 0, &is_costly);
            if (is_costly && ++handler.mod->costly_errors == MAX_COSTLY_ERRORS) {
                handler.mod->is_off = true;
                LOG_ERROR("lua", "{}: its events in ui.lua used too much time or memory {} times: they are off until the mods are loaded again", handler.mod->id, MAX_COSTLY_ERRORS);
            }
        }
    }

    std::shared_ptr<UiState> makeState() const {
        auto state = std::make_shared<UiState>();
        state->is_ui = true;
        state->knowledge = m_knowledge;
        state->functions = m_functions;
        state->program_sound = m_sound;
        return state;
    }

    // All or nothing: a broken mod leaves the others' HUD and menus as they were.
    void loadMod(const Mod& source, std::vector<std::string>& problems) {
        UiState& state = *m_state;
        ScriptMod& mod = addScriptMod(state, source.info.id, source.info.kind);
        addUiFunctions(state, mod);
        const auto hud = state.hud;
        const auto world_pieces = state.world_pieces;
        const auto menus = state.menus;
        const auto row_changes = state.row_changes;
        const auto handlers = state.handlers;
        const Turn turn(state, mod, Moment::LOADING);
        if (const std::optional<ScriptError> error = loadScripts(state, mod, source, UI_FILE)) {
            logScriptError(state, mod, *error);
            problems.push_back(error->text);
            state.hud = hud;
            state.world_pieces = world_pieces;
            state.menus = menus;
            state.row_changes = row_changes;
            state.handlers = handlers;
            mod.is_off = true;  // so what it offers does nothing; it stays, as others may have it already
        }
    }

    // A copy, as the function it is for may replace the menu.
    std::optional<MenuEntry> entryOf(const std::string& id) const {
        const auto found = m_state->menus.find(id);
        return found == m_state->menus.end() || isBusy(*m_state) ? std::nullopt : std::optional(found->second);
    }

    // What the function draws, or nothing if it fails.
    DrawList draw(ScriptMod& mod, const sol::object& function, const UiView& view, bool* is_costly = nullptr) {
        DrawList drawn;
        m_state->drawing = &drawn;
        m_state->clip.reset();
        function.push();
        viewForLua(*m_state, mod, view).push();
        const bool is_fine = runScript(*m_state, mod, Moment::SHOWING, 1, 0, is_costly);
        m_state->drawing = nullptr;
        return is_fine ? std::move(drawn) : DrawList();
    }

    static void move(DrawList& list, float x, float y) {
        if (x == 0 && y == 0) {
            return;
        }
        const auto moveRect = [x, y](DrawRect& rect) {
            rect.x += x;
            rect.y += y;
        };
        for (auto& entry : list) {
            if (auto* const box = std::get_if<DrawnBox>(&entry)) {
                moveRect(box->rect);
            } else if (auto* const text = std::get_if<DrawnText>(&entry)) {
                text->x += x;
                text->y += y;
            } else if (auto* const picture = std::get_if<DrawnPicture>(&entry)) {
                moveRect(picture->rect);
            } else if (auto* const triangles = std::get_if<DrawnTriangles>(&entry)) {
                for (DrawnCorner& corner : triangles->corners) {
                    corner.x += x;
                    corner.y += y;
                }
            } else if (auto* const clip = std::get_if<DrawnClip>(&entry); clip->rect) {
                moveRect(*clip->rect);
            }
        }
    }

    // What the function gives back; nothing if it fails.
    std::optional<sol::object> ask(ScriptMod& mod, const sol::object& function) {
        function.push();
        if (!runScript(*m_state, mod, Moment::SHOWING, 0, 1)) {
            return std::nullopt;
        }
        return sol::stack::pop<sol::object>(m_state->sandbox.lua().lua_state());
    }

    CallScript caller() const {
        return [state = m_state](ScriptMod& mod, const sol::object& function, const std::vector<UiValue>& values) { runInput(*state, mod, function, values); };
    }

    // `false` in the list is no row, so that a script can write: can_restart and { ... }
    bool readRows(ScriptMod& mod, const sol::object& function, const sol::object& given, std::vector<UiRow>& rows) {
        if (given.get_type() != sol::type::table) {
            logWrongResult(*m_state, mod, function, "a menu needs a list of rows, got " + describe(given));
            return false;
        }
        const sol::table list = given.as<sol::table>();
        for (std::size_t i = 1, count = list.size(); i <= count; i++) {
            const sol::object row = list.raw_get<sol::object>(i);
            if (row.get_type() == sol::type::boolean && !row.as<bool>()) {
                continue;
            }
            try {
                rows.push_back(readRow(mod, row, caller()));
            } catch (const ScriptProblem& problem) {
                logWrongResult(*m_state, mod, function, std::format("row {}: {}", i, problem.what()));
                return false;
            }
        }
        return true;
    }

    // What another mod does to the rows. If that fails, the menu stays as it is.
    void applyChange(const RowChange& change, std::vector<UiRow>& rows) {
        const auto place = std::ranges::find(rows, change.key, &UiRow::key);
        if (!change.make.valid()) {
            if (place != rows.end()) {
                rows.erase(place);
            }
            return;
        }
        const std::optional<sol::object> given = ask(*change.mod, change.make);
        if (!given || given->get_type() == sol::type::lua_nil || (given->get_type() == sol::type::boolean && !given->as<bool>())) {
            return;
        }
        try {
            UiRow row = readRow(*change.mod, *given, caller());
            const bool is_at_end = change.key.empty() || place == rows.end();
            rows.insert(is_at_end || change.is_before ? place : place + 1, std::move(row));
        } catch (const ScriptProblem& problem) {
            logWrongResult(*m_state, *change.mod, change.make, problem.what());
        }
    }

    void input(const std::string& id, const char* name, const std::vector<UiValue>& values) {
        const std::optional<MenuEntry> entry = entryOf(id);
        const sol::object function = entry ? entry->options.raw_get<sol::object>(name) : sol::object();
        if (function.valid() && function.get_type() == sol::type::function) {
            runInput(*m_state, *entry->mod, function, values);
        }
    }

    std::shared_ptr<std::deque<UiFunction>> m_functions = std::make_shared<std::deque<UiFunction>>();
    const DrawKnowledge* m_knowledge = &NO_KNOWLEDGE;
    ProgramSound m_sound;
    std::shared_ptr<UiState> m_state;
};

}  // namespace

template <typename Enum>
std::string scriptText(Enum value) {
    return enumToText(value);
}
template <typename Enum>
std::optional<Enum> enumFromScript(const std::string& text) {
    return enumFromText<Enum>(text);
}
template std::string scriptText(HudStyle);
template std::string scriptText(GameMode);
template std::string scriptText(RaceLevel);
template std::string scriptText(Handling);
template std::optional<GameMode> enumFromScript(const std::string&);
template std::optional<RaceLevel> enumFromScript(const std::string&);
template std::optional<Handling> enumFromScript(const std::string&);

std::unique_ptr<UiScripts> makeUiScripts() { return std::make_unique<LuaUiScripts>(); }
