#include "mods/lua_sandbox.hpp"

#include <algorithm>
#include <bit>
#include <cstdlib>
#include <format>
#include <utility>

#include "mods/lua_enum.hpp"

namespace {

constexpr int STEPS_PER_LOOK = 1000;  // how often we look whether the time is up
constexpr std::size_t BYTES_PER_STEP = 64;

// The sandbox whose script runs on this thread, for the steps that Lua's libraries count.
thread_local LuaSandbox* s_running = nullptr;

// In front of every block of memory: whose it is. 16 bytes, to keep what follows aligned.
struct alignas(16) BlockStart {
    LuaSandbox::Memory* owner;
};

// --- Lua's functions that need a guard. Each closure has Lua's own function as its upvalue ---

int callOriginal(lua_State* lua) {
    return lua_tocfunction(lua, lua_upvalueindex(1))(lua);
}

std::int64_t lengthOf(lua_State* lua, int index) {
    return static_cast<std::int64_t>(std::min<lua_Unsigned>(lua_rawlen(lua, index), INT32_MAX));
}

// Copies a text n times: with an empty one that is free, for ever.
int safeRep(lua_State* lua) {
    std::size_t length = 0;
    std::size_t separator_length = 0;
    luaL_checklstring(lua, 1, &length);
    luaL_checkinteger(lua, 2);
    luaL_optlstring(lua, 3, "", &separator_length);
    if (length + separator_length == 0) {
        lua_pushliteral(lua, "");
        return 1;
    }
    return callOriginal(lua);
}

// Without special characters it compares at every place, and none of that is counted.
int safeFind(lua_State* lua) {
    if (lua_type(lua, 1) == LUA_TSTRING && lua_type(lua, 2) == LUA_TSTRING) {
        s_running->useSteps(lengthOf(lua, 1) * lengthOf(lua, 2) / static_cast<std::int64_t>(BYTES_PER_STEP));
    }
    return callOriginal(lua);
}

// Without %p, and with luaToText() for %s: both would show addresses.
int safeFormat(lua_State* lua) {
    std::size_t length = 0;
    const char* const format = luaL_checklstring(lua, 1, &length);
    const std::string_view text(format, length);
    for (std::size_t at = text.find('%'); at != std::string_view::npos; at = text.find('%', at + 1)) {
        at = text.find_first_not_of("-+#0 123456789.", at + 1);
        if (at == std::string_view::npos) {
            break;
        }
        if (text[at] == 'p') {
            return luaL_error(lua, "string.format has no '%%p' here");
        }
    }
    for (int i = 2; i <= lua_gettop(lua); i++) {
        if (lua_type(lua, i) == LUA_TTABLE || lua_type(lua, i) == LUA_TFUNCTION || lua_type(lua, i) == LUA_TUSERDATA) {
            const std::string shown = luaToText(lua, i);
            lua_pushlstring(lua, shown.data(), shown.size());
            lua_replace(lua, i);
        }
    }
    return callOriginal(lua);
}

int safeToString(lua_State* lua) {
    luaL_checkany(lua, 1);
    const std::string shown = luaToText(lua, 1);
    lua_pushlstring(lua, shown.data(), shown.size());
    return 1;
}

// A table can claim any length with __len, and then Lua's loops over it never end.
void refuseFalseLength(lua_State* lua) {
    if (lua_type(lua, 1) == LUA_TTABLE && luaL_getmetafield(lua, 1, "__len") != LUA_TNIL) {
        luaL_error(lua, "this function can't be used on a table with a __len");
    }
}

int safeList(lua_State* lua) {
    refuseFalseLength(lua);
    return callOriginal(lua);
}

int safeInsert(lua_State* lua) {
    refuseFalseLength(lua);
    if (lua_gettop(lua) > 2) {
        s_running->useSteps(lengthOf(lua, 1) / 16);  // moves all that follow
    }
    return callOriginal(lua);
}

int safeRemove(lua_State* lua) {
    refuseFalseLength(lua);
    if (lua_gettop(lua) > 1) {
        s_running->useSteps(lengthOf(lua, 1) / 16);
    }
    return callOriginal(lua);
}

int safeSort(lua_State* lua) {
    refuseFalseLength(lua);
    const std::int64_t length = lengthOf(lua, 1);
    s_running->useSteps(length * std::bit_width(static_cast<std::uint64_t>(length)));
    return callOriginal(lua);
}

int safeMove(lua_State* lua) {
    const lua_Integer first = luaL_checkinteger(lua, 2);
    const lua_Integer last = luaL_checkinteger(lua, 3);
    if (last >= first) {
        const std::uint64_t count = static_cast<std::uint64_t>(last) - static_cast<std::uint64_t>(first);
        s_running->useSteps(static_cast<std::int64_t>(std::min<std::uint64_t>(count, INT32_MAX)));
    }
    return callOriginal(lua);
}

// __gc runs whenever Lua cleans up, in anyone's time, and there Lua doesn't count steps.
int safeSetMetatable(lua_State* lua) {
    if (lua_type(lua, 2) == LUA_TTABLE) {
        lua_pushliteral(lua, "__gc");
        if (lua_rawget(lua, 2) != LUA_TNIL) {
            return luaL_error(lua, "a metatable can't have a __gc here");
        }
        lua_pop(lua, 1);
    }
    return callOriginal(lua);
}

// Would get past the read-only tables that all mods share.
int safeRawSet(lua_State* lua) {
    if (lua_type(lua, 1) == LUA_TTABLE && luaL_getmetafield(lua, 1, "__metatable") != LUA_TNIL) {
        return luaL_error(lua, "this table can't be changed");
    }
    return callOriginal(lua);
}

struct Guard {
    const char* library;  // null: a global function
    const char* name;
    lua_CFunction function;
};
constexpr Guard GUARDS[] = {
    {nullptr, "tostring", safeToString}, {nullptr, "setmetatable", safeSetMetatable}, {nullptr, "rawset", safeRawSet},
    {"string", "rep", safeRep},          {"string", "find", safeFind},                {"string", "format", safeFormat},
    {"table", "insert", safeInsert},     {"table", "remove", safeRemove},             {"table", "sort", safeSort},
    {"table", "move", safeMove},         {"table", "concat", safeList},               {"table", "unpack", safeList},
};

// What scripts get of Lua's global functions. The others read files, run bytecode or stop the
// cleaning up. There are no coroutines either, as each one would have its own count of steps, and no
// xpcall: Lua doesn't count at all while an error handler runs, so one could go on for ever.
constexpr const char* SAFE_GLOBALS[] = {"assert", "error",  "getmetatable", "ipairs", "next",         "pairs",    "pcall",  "rawequal",
                                        "rawget", "rawlen", "rawset",       "select", "setmetatable", "tonumber", "tostring", "type",
                                        "_VERSION"};

void addGuard(lua_State* lua, sol::table& functions, const Guard& guard) {
    functions.raw_get<sol::object>(guard.name).push(lua);
    lua_pushcclosure(lua, guard.function, 1);
    functions.raw_set(guard.name, sol::stack_object(lua, -1));
    lua_pop(lua, 1);
}

}  // namespace

void countLibraryStep() {
    if (s_running != nullptr && ++s_running->m_library_steps >= STEPS_PER_LOOK) {
        s_running->m_library_steps = 0;
        s_running->useSteps(STEPS_PER_LOOK);
    }
}

std::string luaToText(lua_State* lua, int index) {
    const int type = lua_type(lua, index);
    const bool is_plain = type == LUA_TNIL || type == LUA_TBOOLEAN || type == LUA_TNUMBER || type == LUA_TSTRING;
    std::string text;
    if (is_plain || luaL_getmetafield(lua, index, "__tostring") != LUA_TNIL) {
        if (!is_plain) {
            lua_pop(lua, 1);
        }
        std::size_t length = 0;
        const char* const found = luaL_tolstring(lua, index, &length);
        text.assign(found, length);
        lua_pop(lua, 1);
    } else {
        text = lua_typename(lua, type);
    }
    return text;
}

LuaSandbox::LuaSandbox() : m_memory(&m_memories.emplace_back()), m_lua(sol::default_at_panic, allocate, this) {
    *static_cast<LuaSandbox**>(lua_getextraspace(m_lua.lua_state())) = this;
    addLibraries();
}

LuaSandbox& LuaSandbox::of(lua_State* lua) {
    return **static_cast<LuaSandbox**>(lua_getextraspace(lua));
}

void LuaSandbox::addLibraries() {
    lua_State* const lua = m_lua.lua_state();
    m_library = m_lua.create_table();
    luaL_requiref(lua, LUA_GNAME, luaopen_base, 0);
    sol::table base = sol::stack::pop<sol::table>(lua);
    for (const Guard& guard : GUARDS) {
        if (guard.library == nullptr) {
            addGuard(lua, base, guard);
        }
    }
    for (const char* const name : SAFE_GLOBALS) {
        m_library.raw_set(name, base.raw_get<sol::object>(name));
    }

    constexpr std::pair<const char*, lua_CFunction> LIBRARIES[] = {
        {LUA_STRLIBNAME, luaopen_string}, {LUA_TABLIBNAME, luaopen_table}, {LUA_MATHLIBNAME, luaopen_math}, {LUA_UTF8LIBNAME, luaopen_utf8}};
    for (const auto& [name, open] : LIBRARIES) {
        luaL_requiref(lua, name, open, 0);
        sol::table functions = sol::stack::pop<sol::table>(lua);
        // Bytecode, and random numbers that aren't the race's own.
        for (const char* const unsafe : {"dump", "random", "randomseed"}) {
            functions.raw_set(unsafe, sol::lua_nil);
        }
        for (const Guard& guard : GUARDS) {
            if (guard.library != nullptr && std::string_view(guard.library) == name) {
                addGuard(lua, functions, guard);
            }
        }
        m_library.raw_set(name, strictTable(m_lua, name, functions));
    }
    // ("text"):upper() reads the functions directly; scripts mustn't get at them this way.
    lua_pushliteral(lua, "");
    lua_getmetatable(lua, -1);
    lua_pushboolean(lua, 0);
    lua_setfield(lua, -2, "__metatable");
    lua_pop(lua, 2);
}

sol::table LuaSandbox::makeGlobals() {
    sol::table globals = m_lua.create_table();
    for (const auto& [name, value] : m_library) {
        globals.raw_set(name, value);
    }
    globals.raw_set("_G", globals);
    return globals;
}

// Lua asks here for all its memory. Null is an error in the script that wanted it.
void* LuaSandbox::allocate(void* sandbox, void* old, std::size_t old_size, std::size_t new_size) {
    LuaSandbox& self = *static_cast<LuaSandbox*>(sandbox);
    BlockStart* const start = old != nullptr ? static_cast<BlockStart*>(old) - 1 : nullptr;
    if (start == nullptr) {
        const bool is_text = old_size == LUA_TSTRING;  // for a new block, the size is its type
        old_size = 0;
        if (is_text && self.m_is_running && new_size > MAX_SCRIPT_TEXT + 64) {
            return nullptr;
        }
    }
    Memory& owner = start != nullptr ? *start->owner : *self.m_memory;
    if (new_size == 0) {
        owner.used -= old_size;
        self.m_all_used -= old_size;
        std::free(start);
        return nullptr;
    }
    if (new_size > old_size) {
        const std::size_t more = new_size - old_size;
        const bool is_limited = owner.limit != SIZE_MAX;
        const bool is_too_much = is_limited && (owner.used + more > owner.limit || self.m_all_used + more > MAX_ALL_SCRIPT_MEMORY);
        if (self.m_is_running) {
            // Filling memory takes time, and after a refusal Lua cleans up everything, which takes more.
            self.m_steps_left -= is_too_much ? self.m_refusal_steps : static_cast<std::int64_t>(more / BYTES_PER_STEP);
            if (self.m_steps_left < 0 && !self.m_is_stopped) {
                lua_sethook(self.m_lua.lua_state(), onStepsDone, LUA_MASKCOUNT, 1);  // no error in here, but at once after it
            }
        }
        if (is_too_much) {
            return nullptr;
        }
    }
    auto* const block = static_cast<BlockStart*>(std::realloc(start, sizeof(BlockStart) + new_size));
    if (block == nullptr) {
        return nullptr;
    }
    block->owner = &owner;
    owner.used += new_size - old_size;  // also right when it shrinks, as unsigned numbers wrap
    self.m_all_used += new_size - old_size;
    return block + 1;
}

bool LuaSandbox::isOutOfTime() const {
    return m_steps_left < 0 || std::chrono::steady_clock::now() > m_end;
}

void LuaSandbox::onStepsDone(lua_State* lua, lua_Debug*) {
    of(lua).useSteps(STEPS_PER_LOOK);
}

void LuaSandbox::useSteps(std::int64_t steps) {
    m_steps_left -= steps;
    if (!m_is_stopped && !isOutOfTime()) {
        return;
    }
    // From here on every instruction fails: a script that catches the error with pcall gets it again
    // at once, until nothing of the script is left to catch it.
    lua_State* const lua = m_lua.lua_state();
    m_is_stopped = true;
    m_library_steps = STEPS_PER_LOOK;
    lua_sethook(lua, onStepsDone, LUA_MASKCOUNT, 1);
    lua_pushliteral(lua, "ran too long");
    lua_error(lua);
}

// Called by Lua where the error happens, while the script's calls are still there to look at.
int LuaSandbox::describeError(lua_State* lua) {
    LuaSandbox& self = of(lua);
    Memory* const memory = std::exchange(self.m_memory, &self.m_memories.front());  // the script may have none left
    ScriptError& error = self.m_error;
    error = {};
    error.text = lua_type(lua, 1) == LUA_TSTRING ? lua_tostring(lua, 1) : std::format("error() with a {}", luaL_typename(lua, 1));
    lua_Debug place;
    for (int level = 1; error.line <= 0 && lua_getstack(lua, level, &place) != 0; level++) {
        lua_getinfo(lua, "Sl", &place);
        error.file = place.short_src;
        error.line = place.currentline;
    }
    if (error.line > 0 && !error.text.starts_with(error.file + ":")) {
        error.text = std::format("{}:{}: {}", error.file, error.line, error.text);
    }
    luaL_traceback(lua, lua, nullptr, 1);
    error.stack = lua_tostring(lua, -1);
    self.m_memory = memory;
    lua_settop(lua, 1);  // the error itself stays as it is, for require()
    return 1;
}

std::optional<ScriptError> LuaSandbox::compile(Memory& memory, const std::string& script, const std::string& name, const sol::table& globals) {
    lua_State* const lua = m_lua.lua_state();
    std::string_view text = script;
    if (text.starts_with("\xEF\xBB\xBF")) {
        text.remove_prefix(3);  // a mark that some editors put at the start of UTF-8 files
    }
    Memory* const before = std::exchange(m_memory, &memory);
    const int status = luaL_loadbufferx(lua, text.data(), text.size(), ("=" + name).c_str(), "t");  // never bytecode
    m_memory = before;
    if (status != LUA_OK) {
        ScriptError error;
        error.text = lua_tostring(lua, -1);
        error.file = name;
        if (error.text.starts_with(name + ":")) {
            error.line = std::atoi(error.text.c_str() + name.size() + 1);
        } else {
            error.text = name + ": " + error.text;
        }
        lua_pop(lua, 1);
        return error;
    }
    globals.push(lua);
    lua_setupvalue(lua, -2, 1);
    return std::nullopt;
}

std::optional<ScriptError> LuaSandbox::call(Memory& memory, int argument_count, int result_count, const TimeLimit& limit) {
    lua_State* const lua = m_lua.lua_state();
    m_steps_left = limit.steps;
    m_end = std::chrono::steady_clock::now() + limit.time;
    m_refusal_steps = limit.steps / 50;
    m_library_steps = 0;
    m_is_stopped = false;
    lua_sethook(lua, onStepsDone, LUA_MASKCOUNT, STEPS_PER_LOOK);
    LuaSandbox* const running_before = std::exchange(s_running, this);
    m_is_running = true;
    std::optional<ScriptError> error = callInside(memory, argument_count, result_count);
    m_is_running = false;
    s_running = running_before;
    lua_sethook(lua, nullptr, 0, 0);
    return error;
}

std::optional<ScriptError> LuaSandbox::callInside(Memory& memory, int argument_count, int result_count) {
    lua_State* const lua = m_lua.lua_state();
    const int function = lua_absindex(lua, -argument_count - 1);
    lua_pushcfunction(lua, describeError);
    lua_insert(lua, function);
    lua_pushvalue(lua, function + 1);  // kept, to say where it is if the error can't
    lua_insert(lua, function + 1);

    m_error = {};
    Memory* const memory_before = std::exchange(m_memory, &memory);
    const int status = lua_pcall(lua, argument_count, result_count, function);
    m_memory = memory_before;

    if (status == LUA_OK && !m_is_stopped) {
        lua_remove(lua, function);
        lua_remove(lua, function);
        return std::nullopt;
    }
    ScriptError error = std::move(m_error);
    if (error.text.empty() || status == LUA_ERRMEM) {
        // No memory left, or a function of Lua itself: nothing said where. Name the function we called.
        lua_Debug place;
        lua_pushvalue(lua, function + 1);
        lua_getinfo(lua, ">S", &place);
        error.file = place.short_src;
        error.line = std::max(place.linedefined, 1);
        error.text = std::format("{}:{}: {}", error.file, error.line, m_is_stopped ? "ran too long" : "not enough memory, in the function that starts here");
    }
    error.is_costly = m_is_stopped || status == LUA_ERRMEM;
    lua_settop(lua, function - 1);
    return error;
}
