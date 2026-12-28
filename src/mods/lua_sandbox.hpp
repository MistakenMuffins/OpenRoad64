// One Lua state in which scripts from strangers can run: no files, no system, no clock, and limits
// on time and memory. It knows nothing about the game.
#pragma once

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <deque>
#include <optional>
#include <string>
#include <string_view>
#include <utility>

#include <sol/sol.hpp>

constexpr std::size_t MAX_SCRIPT_MEMORY = 64 * 1024 * 1024;       // of each mod
constexpr std::size_t MAX_ALL_SCRIPT_MEMORY = 1024 * 1024 * 1024;  // of all mods together
constexpr std::size_t MAX_SCRIPT_TEXT = 1024 * 1024;              // of one text, as some calls look at all of it

// How long one call may take. Steps are roughly Lua instructions: the same on every PC. The seconds
// are only for scripts that find something slow that counts as few steps.
struct TimeLimit {
    std::int64_t steps;
    std::chrono::milliseconds time;
};
constexpr TimeLimit LOAD_LIMIT = {50'000'000, std::chrono::seconds(5)};
constexpr TimeLimit EVENT_LIMIT = {5'000'000, std::chrono::seconds(1)};  // some 30 ms

struct ScriptError {
    std::string text;   // "my_mod/main.lua:3: what is wrong"
    std::string stack;  // Lua's calls that led to it
    std::string file;
    int line = 0;
    bool is_costly = false;  // out of time or memory: too slow to let it happen in every step
};

class LuaSandbox {
public:
    // Whose memory something is. Every mod has its own, so that one can't use up another's.
    struct Memory {
        std::size_t used = 0;
        std::size_t limit = SIZE_MAX;
    };

    LuaSandbox();
    LuaSandbox(const LuaSandbox&) = delete;
    LuaSandbox& operator=(const LuaSandbox&) = delete;

    sol::state_view lua() { return m_lua; }
    Memory& addMemory(std::size_t limit) { return m_memories.emplace_back(Memory{0, limit}); }

    // A fresh table with everything that is safe in Lua's own library, for one mod's globals.
    sol::table makeGlobals();

    // Puts a script on Lua's stack as a function. The name is for error messages.
    std::optional<ScriptError> compile(Memory& memory, const std::string& script, const std::string& name, const sol::table& globals);

    // Calls the function on the stack with the arguments after it, like lua_pcall.
    std::optional<ScriptError> call(Memory& memory, int argument_count, int result_count, const TimeLimit& limit);

    // The same while another call goes on, as a part of it: it uses up the same steps and time.
    std::optional<ScriptError> callInside(Memory& memory, int argument_count, int result_count);
    // The time of the call that goes on is up: nothing more of it runs.
    bool isStopped() const { return m_is_stopped; }

    // As long as it is there, new tables and texts belong to that mod.
    class Owner {
    public:
        Owner(LuaSandbox& sandbox, Memory& memory) : m_sandbox(sandbox), m_before(std::exchange(sandbox.m_memory, &memory)) {}
        ~Owner() { m_sandbox.m_memory = m_before; }
        Owner(const Owner&) = delete;
        Owner& operator=(const Owner&) = delete;

    private:
        LuaSandbox& m_sandbox;
        Memory* m_before;
    };

    // For functions of ours that do a lot of work at once. An error in the script when time is up.
    void useSteps(std::int64_t steps);

private:
    friend void countLibraryStep();

    static void* allocate(void* sandbox, void* old, std::size_t old_size, std::size_t new_size);
    static void onStepsDone(lua_State* lua, lua_Debug*);
    static int describeError(lua_State* lua);
    static LuaSandbox& of(lua_State* lua);
    bool isOutOfTime() const;
    void addLibraries();

    std::deque<Memory> m_memories;  // a deque, because every block in use points to its entry
    Memory* m_memory;
    std::size_t m_all_used = 0;
    std::int64_t m_steps_left = 0;
    std::chrono::steady_clock::time_point m_end;
    std::int64_t m_refusal_steps = 0;
    int m_library_steps = 0;
    bool m_is_running = false;
    bool m_is_stopped = false;
    ScriptError m_error;
    sol::state m_lua;  // last, as it still uses the rest when it closes
    sol::table m_library;
};

// Like Lua's tostring, but without addresses in memory: they differ every time.
std::string luaToText(lua_State* lua, int index);
