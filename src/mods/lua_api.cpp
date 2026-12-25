#include "mods/lua_api.hpp"

#include <algorithm>
#include <cfloat>
#include <cmath>
#include <format>
#include <initializer_list>
#include <optional>
#include <stdexcept>
#include <variant>

#include "core/lang.hpp"
#include "debug/log.hpp"
#include "game/race/track_path.hpp"
#include "mods/lua_enum.hpp"
#include "mods/mod_files.hpp"
#include "mods/mod_lang.hpp"

namespace {

// Adding something takes memory outside of Lua too, so it counts as more than one step.
constexpr std::int64_t STEPS_PER_ADDED = 1000;
constexpr int MAX_RANDOM_COUNT = 1 << 24;  // up to here a float holds every whole number
constexpr std::size_t MAX_LANG_ARGS = 8;

// Thrown by our functions. Lua gets it as an error with the script's file and line.
struct ScriptProblem : std::runtime_error {
    using std::runtime_error::runtime_error;
};

template <typename... Values>
[[noreturn]] void fail(std::format_string<Values...> format, Values&&... values) {
    throw ScriptProblem(std::format(format, std::forward<Values>(values)...));
}

// "number 5", "'fast'", "nil": what the script gave us instead of the right thing.
std::string describe(lua_State* lua, int index) {
    const std::string text = luaToText(lua, index).substr(0, 60);
    switch (lua_type(lua, index)) {
    case LUA_TNONE:
    case LUA_TNIL: return "nil";
    case LUA_TNUMBER: return "number " + text;
    case LUA_TSTRING: return "'" + text + "'";
    default: return text;
    }
}

std::string describe(const sol::object& object) {
    object.push();
    std::string text = describe(object.lua_state(), -1);
    lua_pop(object.lua_state(), 1);
    return text;
}

// Which function a message is about: "race.addRider", or "race.addRider: name" for one of its
// options. Only put together when something is wrong, as that is slower than most of the calls.
struct CallName {
    const char* module;  // empty for none
    const char* function;
    const char* option = "";

    std::string text() const {
        return std::string(module) + (*module != '\0' ? "." : "") + function + (*option != '\0' ? ": " : "") + option;
    }
};

// --- Reading values. `what` completes "race.change needs ..." ---

float toFloat(const CallName& call, const char* what, const sol::object& value) {
    const double number = value.get_type() == sol::type::number ? value.as<double>() : NAN;
    if (!(std::abs(number) <= FLT_MAX)) {  // also false for "not a number", which would spread through the race
        fail("{} needs {}, got {}", call.text(), what, describe(value));
    }
    return static_cast<float>(number);
}

std::string toText(const CallName& call, const char* what, const sol::object& value) {
    if (value.get_type() != sol::type::string) {
        fail("{} needs {}, got {}", call.text(), what, describe(value));
    }
    return value.as<std::string>();
}

TextId toId(const CallName& call, const char* what, const sol::object& value) {
    const std::string text = toText(call, what, value);
    const std::optional<TextId> id = TextId::parse(text);
    if (!id) {
        fail("{} needs {} such as 'my_mod:name', got {}", call.text(), what, describe(value));
    }
    return *id;
}

template <typename Enum>
Enum toEnum(const CallName& call, const sol::object& value) {
    const std::optional<Enum> found =
        value.get_type() == sol::type::string ? enumFromText<Enum>(value.as<std::string>()) : std::nullopt;
    if (!found) {
        fail("{} needs a {}, got {}", call.text(), EnumNames<Enum>::NAME, describe(value));
    }
    return *found;
}

// The values given to one of our functions.
class Args {
public:
    // Both rider.addDamage(20) and Lua's usual rider:addDamage(20) work: with the colon, Lua passes
    // the table before it as the first value, and that is skipped.
    Args(lua_State* lua, const char* module, const char* function)
        : m_lua(lua), m_call{module, function} {
        if (lua_type(lua, 1) == LUA_TTABLE && *module != '\0' && luaL_getmetafield(lua, 1, "__name") != LUA_TNIL) {
            m_skipped = lua_type(lua, -1) == LUA_TSTRING && std::string_view(lua_tostring(lua, -1)) == module ? 1 : 0;
            lua_pop(lua, 1);
        }
        m_count = lua_gettop(lua) - m_skipped;
    }

    lua_State* lua() const { return m_lua; }
    const CallName& call() const { return m_call; }
    int count() const { return m_count; }
    // From 0; nil if there are fewer.
    sol::object operator[](int number) const {
        return number < m_count ? sol::object(m_lua, number + 1 + m_skipped) : sol::make_object(m_lua, sol::lua_nil);
    }
    void expectCount(int wanted) const {
        if (m_count != wanted) {
            fail("{} takes {} value{}, got {}", m_call.text(), wanted, wanted == 1 ? "" : "s", m_count);
        }
    }

    // The only value, in its kinds.
    float number(const char* what) const { return toFloat(m_call, what, only()); }
    TextId id(const char* what) const { return toId(m_call, what, only()); }
    sol::object only() const {
        expectCount(1);
        return (*this)[0];
    }

private:
    lua_State* m_lua;
    CallName m_call;
    int m_skipped = 0;
    int m_count = 0;
};

// Values with names: { name = "Axle", bike = "base:bike_dumoto_500" }. One that we don't know is most
// likely a typing mistake, so it is an error.
class Options {
public:
    Options(const Args& args, int number, std::initializer_list<const char*> known) : m_call(args.call()) {
        const sol::object given = args[number];
        if (given.get_type() != sol::type::table) {
            fail("{} needs its options as {{ name = value }}, got {}", m_call.text(), describe(given));
        }
        m_table = given.as<sol::table>();
        for (const auto& [key, value] : m_table) {
            const std::string name = key.get_type() == sol::type::string ? key.as<std::string>() : describe(key);
            if (std::none_of(known.begin(), known.end(), [&name](const char* each) { return name == each; })) {
                fail("{} has no option '{}'", m_call.text(), name);
            }
        }
    }

    bool has(const char* name) const { return get(name).get_type() != sol::type::lua_nil; }
    sol::object get(const char* name) const { return m_table.raw_get<sol::object>(name); }
    CallName placeOf(const char* name) const { return {m_call.module, m_call.function, name}; }

    std::string text(const char* name) const { return toText(placeOf(name), "a text", get(name)); }
    // Keeps the value there is if the option isn't given.
    void readPositive(const char* name, float& value) const {
        if (has(name)) {
            value = toFloat(placeOf(name), "a number", get(name));
            if (value <= 0) {
                fail("{} must be more than 0", placeOf(name).text());
            }
        }
    }

private:
    CallName m_call;
    sol::table m_table;
};

// --- When which function works ---

World& raceFor(const ScriptState& state, const CallName& call) {
    if (state.moment != Moment::RACE) {
        fail("{} only works during a race, in a function given to events.onRaceStart, events.onStep and so on", call.text());
    }
    return *state.world;
}

World& raceToChange(const ScriptState& state, const CallName& call) {
    World& world = raceFor(state, call);
    if (state.mod->kind == ModKind::VISUAL) {
        fail("{} changes the race, and {} is a visual mod: use \"kind\": \"gameplay\" in its mod.json", call.text(), state.mod->id);
    }
    return world;
}

Content& contentToChange(const ScriptState& state, const CallName& call) {
    if (state.moment != Moment::LOADING) {
        fail("{} only works while the mod loads, so that all players have the same", call.text());
    }
    if (state.mod->kind == ModKind::VISUAL) {
        fail("{} changes the race, and {} is a visual mod: use \"kind\": \"gameplay\" in its mod.json", call.text(), state.mod->id);
    }
    return state.world->content;
}

template <typename Value>
int giveBack(const Args& args, const Value& value) {
    return sol::stack::push(args.lua(), value);
}

// Whole numbers without ".0", as a modder would write them.
int giveNumber(const Args& args, double number) {
    return number == std::floor(number) && std::abs(number) < 1e15 ? giveBack(args, static_cast<lua_Integer>(number)) : giveBack(args, number);
}

// --- race ---

int raceAddRider(ScriptState& state, const Args& args) {
    World& world = raceToChange(state, args.call());
    args.expectCount(1);
    const Options options(args, 0, {"name", "bike", "control"});
    const std::string name = options.text("name");
    if (name.empty() || name.size() > MAX_RIDER_NAME || !isPlainText(name) || name.find_first_of("\r\n\t") != std::string::npos) {
        fail("{} must be 1 to {} bytes of text in one line", options.placeOf("name").text(), MAX_RIDER_NAME);
    }
    if (!options.has("bike") && world.content.bikes.size() == 0) {
        fail("{}: no mod has added a bike", args.call().text());
    }
    const TextId bike = options.has("bike") ? toId(options.placeOf("bike"), "a bike's ID", options.get("bike")) : world.content.bikes[0].id;
    if (world.content.bikes.find(bike) == nullptr) {
        fail("{}: there is no bike '{}'", args.call().text(), bike.text());
    }
    const RiderControl control =
        options.has("control") ? toEnum<RiderControl>(options.placeOf("control"), options.get("control")) : RiderControl::COMPUTER;
    state.sandbox.useSteps(STEPS_PER_ADDED);
    return giveBack(args, riderForLua(state, addRider(world, name, bike, control)));
}

int raceRiders(ScriptState& state, const Args& args) {
    World& world = raceFor(state, args.call());
    args.expectCount(0);
    sol::table list = state.sandbox.lua().create_table(static_cast<int>(world.riders.size()));
    int number = 0;
    for (const auto [id, rider] : world.riders) {
        list.raw_set(++number, riderForLua(state, id));
    }
    return giveBack(args, list);
}

int raceTrack(ScriptState& state, const Args& args) {
    args.expectCount(0);
    return giveBack(args, raceFor(state, args.call()).track.text());
}

int raceIsRunning(ScriptState& state, const Args& args) {
    args.expectCount(0);
    return giveBack(args, state.moment == Moment::RACE && state.world->is_running);
}

int raceStep(ScriptState& state, const Args& args) {
    args.expectCount(0);
    return giveBack(args, raceFor(state, args.call()).step);
}

int raceStepsPerSecond(ScriptState& state, const Args& args) {
    args.expectCount(0);
    return giveBack(args, raceFor(state, args.call()).rules.steps_per_second);
}

int raceChange(ScriptState& state, const Args& args) {
    World& world = raceToChange(state, args.call());
    const TextId track = args.id("a track's ID");
    if (world.content.tracks.find(track) == nullptr) {
        fail("{}: there is no track '{}'", args.call().text(), track.text());
    }
    world.request = RaceRequest{track};
    return 0;
}

int raceExit(ScriptState& state, const Args& args) {
    args.expectCount(0);
    raceToChange(state, args.call()).request = RaceRequest{};
    return 0;
}

// --- sky ---

int skyChangeSun(ScriptState& state, const Args& args) {
    World& world = raceToChange(state, args.call());
    args.expectCount(1);
    const Options options(args, 0, {"height"});
    const float height = toFloat(options.placeOf("height"), "a number of degrees", options.get("height"));
    if (height < -90 || height > 90) {
        fail("{} must be from -90 to 90 degrees", options.placeOf("height").text());
    }
    world.sky.sun_height = height;
    return 0;
}

int skySunHeight(ScriptState& state, const Args& args) {
    args.expectCount(0);
    return giveNumber(args, raceFor(state, args.call()).sky.sun_height);
}

int skySetWeather(ScriptState& state, const Args& args) {
    World& world = raceToChange(state, args.call());
    world.sky.weather = toEnum<Weather>(args.call(), args.only());
    return 0;
}

int skyWeather(ScriptState& state, const Args& args) {
    args.expectCount(0);
    return giveBack(args, enumToText(raceFor(state, args.call()).sky.weather));
}

// --- content ---

// A bike has over a hundred values that have to fit together, so a new one begins as another. The first one there is, if
// the mod names none.
template <typename Kind>
void readLike(const Options& options, const ContentList<Kind>& list, Kind& kind) {
    if (options.has("like")) {
        const TextId id = toId(options.placeOf("like"), "an ID", options.get("like"));
        const Kind* const like = list.find(id);
        if (like == nullptr) {
            fail("{}: there is no '{}'", options.placeOf("like").text(), id.text());
        }
        const std::string name_key = kind.name_key;
        kind = *like;
        kind.name_key = name_key;
    }
}

void readBike(const Options& options, const Content& content, BikeKind& bike) {
    readLike(options, content.bikes, bike);
    if (options.has("like") && bike.looks_like.empty()) {
        bike.looks_like = toId(options.placeOf("like"), "an ID", options.get("like"));
    }
    bike.name_key = options.has("name_key") ? options.text("name_key") : bike.name_key;
    BikeParams& params = bike.tuning.bike;
    BodyParams& body = bike.tuning.body;
    // What belongs to a value changes with it.
    const float mass = body.mass;
    options.readPositive("mass", body.mass);
    if (mass > 0) {
        const float scale = body.mass / mass;
        body.inertia = RR_vec3Scale(body.inertia, scale);
        body.inv_inertia = RR_vec3Scale(body.inv_inertia, 1 / scale);
    }
    const float torque = params.max_torque;
    options.readPositive("max_torque", params.max_torque);
    if (torque > 0) {
        params.idle_torque *= params.max_torque / torque;
        params.redline_torque *= params.max_torque / torque;
    }
    const float rpm = params.max_rpm;
    options.readPositive("max_rpm", params.max_rpm);
    if (rpm > 0) {
        params.peak_rpm *= params.max_rpm / rpm;
    }
    options.readPositive("max_braking_torque", params.max_braking_torque);
}
constexpr std::initializer_list<const char*> BIKE_OPTIONS = {"name_key", "like", "mass", "max_torque", "max_rpm", "max_braking_torque"};

void readTrack(const Options& options, const Content& content, TrackKind& track) {
    readLike(options, content.tracks, track);
    track.name_key = options.has("name_key") ? options.text("name_key") : track.name_key;
}
constexpr std::initializer_list<const char*> TRACK_OPTIONS = {"name_key", "like"};

template <typename Kind>
int addKind(ScriptState& state, const Args& args, ContentList<Kind> Content::*list, std::initializer_list<const char*> known,
            void (*read)(const Options&, const Content&, Kind&)) {
    Content& content = contentToChange(state, args.call());
    args.expectCount(2);
    const TextId id = toId(args.call(), "an ID", args[0]);
    if (id.mod() != state.mod->id) {
        fail("{}: the ID must begin with this mod's own, '{}:', got '{}'", args.call().text(), state.mod->id, id.text());
    }
    const Options options(args, 1, known);
    options.text("name_key");  // an error if there is none
    Kind kind = (content.*list).size() > 0 ? (content.*list)[0].value : Kind{};
    if constexpr (std::is_same_v<Kind, BikeKind>) {
        if ((content.*list).size() > 0 && kind.looks_like.empty()) {
            kind.looks_like = (content.*list)[0].id;
        }
    }
    read(options, content, kind);
    state.sandbox.useSteps(STEPS_PER_ADDED);
    if (!(content.*list).add(id, std::move(kind))) {
        fail("{}: '{}' is there already", args.call().text(), id.text());
    }
    return 0;
}

template <typename Kind>
int changeKind(ScriptState& state, const Args& args, ContentList<Kind> Content::*list, std::initializer_list<const char*> known,
               void (*read)(const Options&, const Content&, Kind&)) {
    Content& content = contentToChange(state, args.call());
    args.expectCount(2);
    const TextId id = toId(args.call(), "an ID", args[0]);
    Kind* const kind = (content.*list).find(id);
    if (kind == nullptr) {
        fail("{}: there is no '{}'; if it is another mod's, name that mod in \"needs\"", args.call().text(), id.text());
    }
    Kind changed = *kind;
    read(Options(args, 1, known), content, changed);
    *kind = std::move(changed);
    return 0;
}

const Content& contentToRead(const ScriptState& state) {
    return state.world->content;
}

template <typename Kind>
int listIds(ScriptState& state, const Args& args, const ContentList<Kind>& kinds) {
    args.expectCount(0);
    sol::table list = state.sandbox.lua().create_table();
    int number = 0;
    for (const auto& entry : kinds) {
        list.raw_set(++number, entry.id.text());
    }
    return giveBack(args, list);
}

template <typename Kind>
const Kind& findKind(const Args& args, const ContentList<Kind>& kinds) {
    const TextId id = args.id("an ID");
    const Kind* const kind = kinds.find(id);
    if (kind == nullptr) {
        fail("{}: there is no '{}'", args.call().text(), id.text());
    }
    return *kind;
}

int contentAddBike(ScriptState& state, const Args& args) {
    return addKind(state, args, &Content::bikes, BIKE_OPTIONS, readBike);
}
int contentAddTrack(ScriptState& state, const Args& args) {
    return addKind(state, args, &Content::tracks, TRACK_OPTIONS, readTrack);
}
int contentChangeBike(ScriptState& state, const Args& args) {
    return changeKind(state, args, &Content::bikes, BIKE_OPTIONS, readBike);
}
int contentChangeTrack(ScriptState& state, const Args& args) {
    return changeKind(state, args, &Content::tracks, TRACK_OPTIONS, readTrack);
}
int contentBikes(ScriptState& state, const Args& args) {
    return listIds(state, args, contentToRead(state).bikes);
}
int contentTracks(ScriptState& state, const Args& args) {
    return listIds(state, args, contentToRead(state).tracks);
}
int contentBike(ScriptState& state, const Args& args) {
    const BikeKind& bike = findKind(args, contentToRead(state).bikes);
    return giveBack(args, state.sandbox.lua().create_table_with("name_key", bike.name_key, "mass", bike.tuning.body.mass, "max_torque",
                                                                bike.tuning.bike.max_torque, "max_rpm", bike.tuning.bike.max_rpm,
                                                                "max_braking_torque", bike.tuning.bike.max_braking_torque));
}
int contentTrack(ScriptState& state, const Args& args) {
    const TrackKind& track = findKind(args, contentToRead(state).tracks);
    return giveBack(args, state.sandbox.lua().create_table_with("name_key", track.name_key, "length", track.path ? track.path->path_length : 0));
}

// --- events ---

int addHandler(ScriptState& state, const Args& args, RaceEvent event) {
    // In a race it would add one more every time. The console is typed by hand, so there it is fine.
    if (state.moment != Moment::LOADING && !state.mod->is_console) {
        fail("{} only works while the mod loads, not inside another event", args.call().text());
    }
    const sol::object function = args.only();
    if (function.get_type() != sol::type::function) {
        fail("{} needs a function, got {}", args.call().text(), describe(function));
    }
    state.handlers[static_cast<std::size_t>(event)].push_back({state.mod, function});
    return 0;
}

int eventsOnRaceStart(ScriptState& state, const Args& args) {
    return addHandler(state, args, RaceEvent::RACE_START);
}
int eventsOnStep(ScriptState& state, const Args& args) {
    return addHandler(state, args, RaceEvent::STEP);
}
int eventsOnHit(ScriptState& state, const Args& args) {
    return addHandler(state, args, RaceEvent::HIT);
}
int eventsOnFinish(ScriptState& state, const Args& args) {
    return addHandler(state, args, RaceEvent::FINISH);
}

// --- random: the race's own numbers, so asking for one changes the race ---

int randomInt(ScriptState& state, const Args& args) {
    World& world = raceToChange(state, args.call());
    const float count = args.number("a count");
    if (count < 1 || count > MAX_RANDOM_COUNT || count != std::floor(count)) {
        fail("{} needs a whole number from 1 to {}", args.call().text(), MAX_RANDOM_COUNT);
    }
    return giveBack(args, RR_randI(world.random, static_cast<int>(count)) + 1);  // Lua's lists begin at 1
}

int randomFloat(ScriptState& state, const Args& args) {
    World& world = raceToChange(state, args.call());
    return giveBack(args, RR_randF(world.random, args.number("the largest number")));
}

// --- Functions without a table ---

int logLine(ScriptState& state, const Args& args) {
    std::string text = state.mod->id + ":";
    for (int i = 0; i < args.count() && text.size() < MAX_SCRIPT_LOG; i++) {
        text += " " + luaToText(args.lua(), i + 1);
    }
    if (text.size() > MAX_SCRIPT_LOG) {
        text.resize(MAX_SCRIPT_LOG);
        text += "...";
    }
    lua_Debug place = {};
    if (lua_getstack(args.lua(), 1, &place) != 0) {
        lua_getinfo(args.lua(), "Sl", &place);
    }
    if (logWants(LOG_LEVEL_INFO)) {
        writeLog(LOG_LEVEL_INFO, "lua", place.short_src, std::max(place.currentline, 0), text);
    }
    return 0;
}

// The words are the main thread's, and the host's scripts run beside it. Nor would it help there:
// each player has a language of their own, so scripts share the key and not the words.
int langTextForLua(ScriptState&, const Args& args) {
    if (!isLanguageThread()) {
        fail("langText doesn't work in the race's scripts, as every player has their own language: use the key itself");
    }
    if (args.count() != 1 && args.count() != 2) {
        fail("langText takes a key and maybe {{ name = value }}, got {} values", args.count());
    }
    const std::string key = toText(args.call(), "a key", args[0]);
    std::array<std::pair<std::string, std::string>, MAX_LANG_ARGS> given;
    if (args.count() == 2) {
        const sol::object values = args[1];
        if (values.get_type() != sol::type::table) {
            fail("langText needs its values as {{ name = value }}, got {}", describe(values));
        }
        std::size_t count = 0;
        for (const auto& [name, value] : values.as<sol::table>()) {
            if (count == MAX_LANG_ARGS) {
                fail("langText takes at most {} values", MAX_LANG_ARGS);
            }
            value.push(args.lua());
            given[count++] = {toText(args.call(), "names for its values", name), luaToText(args.lua(), -1)};
            lua_pop(args.lua(), 1);
        }
    }
    // Always all of them, as the list's length is fixed when compiling. Names left empty fit nothing.
    static_assert(MAX_LANG_ARGS == 8);
    const auto arg = [&given](std::size_t i) { return LangArg{given[i].first, given[i].second}; };
    return giveBack(args, langText(key, {arg(0), arg(1), arg(2), arg(3), arg(4), arg(5), arg(6), arg(7)}));
}

// Runs another file of the same mod once, and gives back what it returned. The name is only looked
// up among the mod's files in memory, so it can't lead to any other file.
int requireFile(ScriptState& state, const Args& args) {
    lua_State* const lua = args.lua();
    ScriptMod& mod = *state.mod;
    const std::string name = toText(args.call(), "the name of a file of this mod", args.only());
    const auto file = mod.files.find(name + ".lua");
    if (file == mod.files.end()) {
        fail("require: {} has no file '{}.lua'", mod.id, name.substr(0, 100));
    }
    const auto [module, is_new] = mod.modules.try_emplace(name);
    if (!is_new) {
        if (!module->second.valid()) {
            fail("require: '{}' needs itself, maybe through another file", name);
        }
        return giveBack(args, module->second);
    }
    // If it fails, forgets that it was loading: trying again then gives the same error, and not the
    // one above. An error of Lua's also cleans up here, being a C++ exception.
    struct Loading {
        ScriptMod& mod;
        const std::string& name;
        bool is_done = false;
        ~Loading() {
            if (!is_done) {
                mod.modules.erase(name);
            }
        }
    } loading{mod, name};
    if (const auto error = state.sandbox.compile(*mod.memory, file->second, mod.id + "/" + file->first, mod.globals)) {
        throw ScriptProblem(error->text);
    }
    lua_call(lua, 0, 1);
    loading.is_done = true;
    if (lua_isnil(lua, -1)) {
        lua_pop(lua, 1);
        lua_pushboolean(lua, 1);
    }
    module->second = sol::object(lua, -1);
    return 1;
}

// --- Riders ---

int riderAddDamage(Rider& rider, const Args& args) {
    addDamage(rider, args.number("a number"));
    return 0;
}
int riderSetHealth(Rider& rider, const Args& args) {
    setHealth(rider, args.number("a number from 0 to 100"));
    return 0;
}
int riderAddScore(Rider& rider, const Args& args) {
    const double score = static_cast<double>(rider.score) + std::trunc(args.number("a number"));
    rider.score = static_cast<std::uint32_t>(std::clamp(score, 0.0, static_cast<double>(UINT32_MAX)));
    return 0;
}
int riderHealth(Rider& rider, const Args& args) {
    args.expectCount(0);
    return giveNumber(args, healthOf(rider));
}
int riderName(Rider& rider, const Args& args) {
    args.expectCount(0);
    return giveBack(args, rider.name);
}
int riderBike(Rider& rider, const Args& args) {
    args.expectCount(0);
    return giveBack(args, rider.bike.text());
}
int riderScore(Rider& rider, const Args& args) {
    args.expectCount(0);
    return giveBack(args, rider.score);
}
int riderPlace(Rider& rider, const Args& args) {
    args.expectCount(0);
    return rider.place != 0 ? giveBack(args, rider.place) : giveBack(args, sol::lua_nil);
}

struct RiderFunction {
    const char* name;
    int (*run)(Rider&, const Args&);
    bool is_change;
};
constexpr RiderFunction RIDER_FUNCTIONS[] = {
    {"addDamage", riderAddDamage, true}, {"setHealth", riderSetHealth, true}, {"addScore", riderAddScore, true},
    {"health", riderHealth, false},      {"name", riderName, false},          {"bike", riderBike, false},
    {"score", riderScore, false},        {"place", riderPlace, false},        {"isInRace", nullptr, false},
};

struct GameFunction {
    const char* module;  // the table it is in; empty for none
    const char* name;
    int (*run)(ScriptState&, const Args&);
};
constexpr GameFunction GAME_FUNCTIONS[] = {
    {"race", "addRider", raceAddRider},
    {"race", "riders", raceRiders},
    {"race", "track", raceTrack},
    {"race", "isRunning", raceIsRunning},
    {"race", "step", raceStep},
    {"race", "stepsPerSecond", raceStepsPerSecond},
    {"race", "change", raceChange},
    {"race", "exit", raceExit},
    {"sky", "changeSun", skyChangeSun},
    {"sky", "sunHeight", skySunHeight},
    {"sky", "setWeather", skySetWeather},
    {"sky", "weather", skyWeather},
    {"content", "addBike", contentAddBike},
    {"content", "changeBike", contentChangeBike},
    {"content", "bike", contentBike},
    {"content", "bikes", contentBikes},
    {"content", "addTrack", contentAddTrack},
    {"content", "changeTrack", contentChangeTrack},
    {"content", "track", contentTrack},
    {"content", "tracks", contentTracks},
    {"events", "onRaceStart", eventsOnRaceStart},
    {"events", "onStep", eventsOnStep},
    {"events", "onHit", eventsOnHit},
    {"events", "onFinish", eventsOnFinish},
    {"random", "int", randomInt},
    {"random", "float", randomFloat},
    {"", "log", logLine},
    {"", "print", logLine},
    {"", "langText", langTextForLua},
    {"", "require", requireFile},
};

// Runs our code for Lua: what it throws becomes an error in the script. Lua's own errors are
// exceptions of another type and go through.
template <typename Code>
int runForLua(lua_State* lua, const Code& code) {
    try {
        return code();
    } catch (const std::exception& problem) {
        luaL_where(lua, 1);
        lua_pushstring(lua, problem.what());
        lua_concat(lua, 2);
    }
    return lua_error(lua);
}

// The functions of ours that Lua calls have the state and an entry of the lists above as upvalues.
template <typename Entry>
const Entry& entryOf(lua_State* lua) {
    return *static_cast<const Entry*>(lua_touserdata(lua, lua_upvalueindex(2)));
}
ScriptState& stateOf(lua_State* lua) {
    return *static_cast<ScriptState*>(lua_touserdata(lua, lua_upvalueindex(1)));
}
template <typename Entry>
void pushUpvalues(lua_State* lua, ScriptState& state, const Entry& entry) {
    lua_pushlightuserdata(lua, &state);
    lua_pushlightuserdata(lua, const_cast<Entry*>(&entry));
}

int callGameFunction(lua_State* lua) {
    return runForLua(lua, [lua] {
        const auto& function = entryOf<GameFunction>(lua);
        return function.run(stateOf(lua), Args(lua, function.module, function.name));
    });
}

std::uint64_t toKey(RiderId id) {
    return static_cast<std::uint64_t>(id.index) << 32 | id.generation;
}
RiderId fromKey(std::uint64_t key) {
    return {static_cast<std::uint32_t>(key >> 32), static_cast<std::uint32_t>(key)};
}

int callRiderFunction(lua_State* lua) {
    return runForLua(lua, [lua] {
        const ScriptState& state = stateOf(lua);
        const auto& function = entryOf<RiderFunction>(lua);
        const Args args(lua, "rider", function.name);
        World& world = function.is_change ? raceToChange(state, args.call()) : raceFor(state, args.call());
        Rider* const rider = world.riders.find(fromKey(static_cast<std::uint64_t>(lua_tointeger(lua, lua_upvalueindex(3)))));
        if (function.run == nullptr) {  // isInRace
            args.expectCount(0);
            return giveBack(args, rider != nullptr);
        }
        if (rider == nullptr) {
            fail("{}: this rider is no longer in the race", args.call().text());
        }
        return function.run(*rider, args);
    });
}

// --- shared: values that all players see. A mod's `shared.laps` is the World's "my_mod:laps" ---

TextId sharedId(const ScriptState& state, const sol::object& key, bool is_change) {
    const std::string name = toText({"", "shared"}, "a name", key);
    std::optional<TextId> id = TextId::parse(name);
    if (!id && !state.mod->is_console) {
        id = TextId::parse(state.mod->id + ":" + name);
    }
    if (!id) {
        fail("shared needs {} of small letters, digits and '_', got {}", state.mod->is_console ? "a name such as 'my_mod:laps'," : "a name",
             describe(key));
    }
    if (is_change && !state.mod->is_console && id->mod() != state.mod->id) {
        fail("shared['{}'] belongs to another mod, which alone can change it", id->text());
    }
    return *id;
}

// "shared.laps", for messages. Only good as long as the ID.
CallName callName(const TextId& id) {
    return {"shared", id.text().c_str() + id.mod().size() + 1};
}

sol::object readShared(const ScriptState& state, sol::state_view lua, const sol::object& key) {
    const TextId id = sharedId(state, key, false);
    const World& world = raceFor(state, callName(id));
    const auto found = world.shared_values.find(id);
    if (found == world.shared_values.end()) {
        return sol::make_object(lua, sol::lua_nil);
    }
    const double* const number = std::get_if<double>(&found->second);
    if (number != nullptr && *number == std::floor(*number) && std::abs(*number) < 1e15) {
        return sol::make_object(lua, static_cast<lua_Integer>(*number));
    }
    return std::visit([&lua](const auto& value) { return sol::make_object(lua, value); }, found->second);
}

// Nothing if a value of that type can't be shared.
std::optional<SharedValue> toShared(const CallName& call, const sol::object& value) {
    if (value.get_type() == sol::type::boolean) {
        return value.as<bool>();
    }
    if (value.get_type() == sol::type::number && std::isfinite(value.as<double>())) {
        return value.as<double>();
    }
    if (value.get_type() != sol::type::string) {
        return std::nullopt;
    }
    std::string text = value.as<std::string>();
    if (text.size() > MAX_SHARED_TEXT || !isPlainText(text)) {
        fail("{}: a shared text can have {} bytes of plain text", call.text(), MAX_SHARED_TEXT);
    }
    return text;
}

void writeShared(ScriptState& state, const sol::object& key, const sol::object& value) {
    const TextId id = sharedId(state, key, true);
    const CallName call = callName(id);
    World& world = raceToChange(state, call);
    if (value.get_type() == sol::type::lua_nil) {
        world.shared_values.erase(id);
        return;
    }
    const std::optional<SharedValue> shared = toShared(call, value);
    if (!shared) {
        fail("{} can be true, false, a number, a text or nil, got {}", call.text(), describe(value));
    }
    state.sandbox.useSteps(STEPS_PER_ADDED / 10);
    world.shared_values[id] = *shared;
}

sol::table makeShared(ScriptState& state) {
    sol::state_view lua = state.sandbox.lua();
    sol::table rules = lua.create_table();
    rules.set_function("__index", [&state](const sol::object&, const sol::object& key, sol::this_state now) { return readShared(state, now.L, key); });
    rules.set_function("__newindex", [&state](const sol::object&, const sol::object& key, const sol::object& value) { writeShared(state, key, value); });
    rules.raw_set("__metatable", false);
    sol::table shared = lua.create_table();
    shared[sol::metatable_key] = rules;
    return shared;
}

}  // namespace

void addGameFunctions(ScriptState& state, ScriptMod& mod) {
    sol::state_view lua = state.sandbox.lua();
    lua_State* const raw = lua.lua_state();
    mod.globals = state.sandbox.makeGlobals();
    std::map<std::string, sol::table> modules;
    for (const GameFunction& function : GAME_FUNCTIONS) {
        pushUpvalues(raw, state, function);
        lua_pushcclosure(raw, callGameFunction, 2);
        const sol::object made(raw, -1);
        lua_pop(raw, 1);
        if (*function.module == '\0') {
            mod.globals.raw_set(function.name, made);
            continue;
        }
        const auto [module, is_new] = modules.try_emplace(function.module);
        if (is_new) {
            module->second = lua.create_table();
        }
        module->second.raw_set(function.name, made);
    }
    for (const auto& [name, functions] : modules) {
        mod.globals.raw_set(name, strictTable(lua, name, functions));
    }
    mod.globals.raw_set("shared", makeShared(state));
    addEnum<Weather>(lua, mod.globals);
    addEnum<RiderControl>(lua, mod.globals);
}

sol::object riderForLua(ScriptState& state, RiderId id) {
    sol::state_view lua = state.sandbox.lua();
    if (!id) {
        return sol::make_object(lua, sol::lua_nil);
    }
    const std::uint64_t key = toKey(id);
    if (const auto found = state.riders.find(key); found != state.riders.end()) {
        return found->second;
    }
    // Each rider has functions of its own, for rider.addDamage() without a colon. They are made when
    // a script first asks for them, as most are never used.
    const sol::object missing = sol::make_object(lua, sol::as_function([&state, key](sol::table functions, const sol::object& name) -> sol::object {
        const std::string wanted = name.get_type() == sol::type::string ? name.as<std::string>() : "";
        for (const RiderFunction& function : RIDER_FUNCTIONS) {
            if (wanted == function.name) {
                lua_State* const raw = functions.lua_state();
                pushUpvalues(raw, state, function);
                lua_pushinteger(raw, static_cast<lua_Integer>(key));
                lua_pushcclosure(raw, callRiderFunction, 3);
                const sol::object made(raw, -1);
                lua_pop(raw, 1);
                functions.raw_set(wanted, made);
                return made;
            }
        }
        fail("a rider has no {}", describe(name));
    }));
    sol::table rider = strictTable(lua, "rider", lua.create_table(), missing);
    sol::table rules = rider[sol::metatable_key];
    rules.set_function("__tostring", [&state, id](const sol::object&) {
        const Rider* const found = state.world != nullptr ? state.world->riders.find(id) : nullptr;
        return found != nullptr ? "rider " + found->name : "a rider who left";
    });
    state.riders.emplace(key, rider);
    return rider;
}

void forgetOldRiders(ScriptState& state) {
    std::erase_if(state.riders, [&state](const auto& entry) { return state.world->riders.find(fromKey(entry.first)) == nullptr; });
}
