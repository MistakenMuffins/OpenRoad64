// Scripts that try to get out, to take all the time or memory, or to harm other mods.
#include "script_helper.hpp"

#include <chrono>
#include <thread>

namespace {

double secondsOf(const auto& code) {
    const auto start = std::chrono::steady_clock::now();
    code();
    return std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count();
}

// Runs it as an event. It has to end soon, with that error or with none, and the next event works.
void expectStopped(const std::string& code, const std::string& wanted, bool may_work = false) {
    const TestRace race("local once = true\n"
                        "events.onRaceStart(function() if once then once = false\n" + code + "\nend end)\n"
                        "events.onStep(function() shared.still_works = true end)");
    race.scripts->onStep(const_cast<World&>(race.world));
    std::string log;
    for (const std::string& line : g_log) {
        log += line;
    }
    const bool works = race.world.shared_values.contains(*TextId::parse("test_mod:still_works"));
    const bool is_right = works && (contains(log, wanted) || (may_work && log.empty()));
    expect(is_right, code.substr(0, 110).c_str());
    if (!is_right) {
        std::printf("      wanted: %s\n      got:    %s %s\n", wanted.c_str(), race.error.c_str(), log.substr(0, 400).c_str());
    }
}

void testAccess() {
    std::puts("What isn't there:");
    for (const char* name : {"io", "os", "debug", "package", "load", "loadfile", "loadstring", "dofile", "collectgarbage", "coroutine", "xpcall", "warn", "newproxy"}) {
        expectInRace(std::string("assert(") + name + " == nil and _G." + name + " == nil)", "");
    }
    expectInRace("string.dump(function() end)", "string has no 'dump'");
    expectInRace("('x'):dump()", "string has no 'dump'");
    expectInRace("math.random()", "math has no 'random'");
    expectInRace("math.randomseed(1)", "math has no 'randomseed'");

    std::puts("Shared tables can't be changed:");
    expectInRace("string.rep = print", "string.rep can't be changed");
    expectInRace("rawset(string, 'rep', print)", "can't be changed");
    expectInRace("rawset(race, 'exit', print)", "can't be changed");
    expectInRace("Weather.RAIN = 5", "Weather.RAIN can't be changed");
    expectInRace("race.riders()[1].addDamage = print", "rider.addDamage can't be changed");
    expectInRace("setmetatable(race, {})", "protected metatable");
    expectInRace("assert(getmetatable('') == false and getmetatable(race) == false and getmetatable(shared) == false)", "");
    expectInRace("getmetatable('').__index.rep = print", "index a boolean value");
    expectInRace("assert(next(race) == nil and next(string) == nil and rawget(string, 'rep') == nil)", "");
    expectInRace("for k, v in pairs(string) do error('leaked ' .. k) end", "");
    expectInRace("table.insert(race, 1)", "can't be changed");
    expectInRace("table.move({ 1 }, 1, 1, 1, race)", "can't be changed");
    expectInRace("setmetatable({}, { __gc = function() end })", "can't have a __gc");
    expectInRace("local m = {} local t = setmetatable({}, m) m.__gc = function() error('ran') end t = nil for i = 1, 1e5 do t = {} end", "");
    expectInRace("setmetatable(_G, { __index = race }) assert(addRider == race.addRider)", "");  // its own globals: allowed

    std::puts("Files:");
    for (const char* path : {"../other/main", "/etc/passwd", "C:/Windows/win", "..\\\\..\\\\main", "other_mod/main", "main.lua", "", "con", "main\\0", "./main"}) {
        expectWhileLoading(std::string("require('") + path + "')", "has no file");
    }
    expectWhileLoading("require(5)", "needs the name of a file");
    expectWhileLoading("\x1BLua\x54", "attempt to load a binary chunk");
    expectWhileLoading("require('" + std::string(100'000, 'x') + "')", "has no file");

    std::puts("Addresses in memory:");
    expectInRace("assert(tostring({}) == 'table' and tostring(print) == 'function')", "");
    expectInRace("string.format('%p', {})", "has no '%p'");
    expectInRace("string.format('%%%-5p', {})", "has no '%p'");
    expectInRace("assert(string.format('%s %q %5.1f%%', {}, 'x', 2) == 'table \"x\"   2.0%')", "");
    expectInRace("assert(not string.format('%s', setmetatable({}, { __name = 'x' })):find('0x'))", "");
    expectInRace("local ok, e = pcall(error, {}) assert(tostring(e) == 'table')", "");
}

void testTime() {
    std::puts("Without end:");
    const std::string stopped = "ran too long";
    const double seconds = secondsOf([&stopped] {
        expectStopped("while true do end", stopped);
        expectStopped("while true do pcall(function() while true do end end) end", stopped);
        expectStopped("local function f() while true do pcall(f) end end f()", stopped);
        expectStopped("pcall(function() local x <close> = setmetatable({}, { __close = function() while true do end end }) while true do end end)", stopped);
        expectStopped("local t = setmetatable({}, { __index = function(t, k) return t[k + 1] end }) while true do pcall(function() return t[1] end) end", stopped);
        expectStopped("local t = {} t[1] = setmetatable({}, { __tostring = function() while true do end end }) log(t[1])", stopped);
        std::puts("Without end inside one call:");
        expectStopped("('a'):rep(100000):find(('.-'):rep(20) .. 'b')", stopped);
        expectStopped("('a'):rep(100000):match(('a*'):rep(20) .. 'b')", stopped);
        expectStopped("('a'):rep(100000):gsub(('a?'):rep(100) .. 'b', '')", stopped);
        expectStopped("for x in ('a'):rep(100000):gmatch(('.-'):rep(20) .. 'b') do end", stopped);
        expectStopped("('('):rep(1000000):find('%b()')", stopped);
        expectStopped("('a'):rep(1000000):find(('a'):rep(500000) .. 'b', 1, true)", stopped);
        expectStopped("pcall(string.find, ('a'):rep(100000), ('.-'):rep(20) .. 'b') while true do end", stopped);
        expectStopped("assert((''):rep(1e18) == '')", "", true);
        expectStopped("table.move({}, 1, 1e18, 2)", stopped);
        expectStopped("table.move({}, -9e18, 9e18, 2)", stopped, true);
        const std::string endless = "setmetatable({}, { __len = function() return 1e15 // 1 | 0 end, __index = table.concat })";
        expectStopped("table.insert(" + endless + ", 1, 'x')", "with a __len");
        expectStopped("table.remove(" + endless + ", 1)", "with a __len");
        expectStopped("table.concat(" + endless + ")", "with a __len");
        expectStopped("table.concat(setmetatable({}, { __index = table.concat }), '', 1, 1000000000000000)", stopped);
        expectStopped("table.sort(setmetatable({}, { __len = function() return 2000000000 end }), math.type)", "with a __len");
        expectStopped("table.unpack({}, 1, 1e8)", "too many results");
        expectStopped("local t = {} for i = 1, 200000 do t[i] = i end while true do table.sort(t) end", stopped);
        expectStopped("local a, b = ('x'):rep(1000000), ('x'):rep(999999) .. 'x' local n = 0 while a == b do n = n + 1 end", stopped);
        expectStopped("local t = {} for i = 1, 1e5 do t[i] = 0 end while true do table.insert(t, 1, 0) end", stopped);
        expectStopped("while true do (('x'):rep(1000000)):upper() end", stopped);
        expectStopped("while true do race.addRider({ name = 'x' }) end", stopped);
    });
    std::printf("      all of these together: %.1f s\n", seconds);
#ifndef __SANITIZE_ADDRESS__
#if !defined(__has_feature) || !__has_feature(address_sanitizer)
    expect(seconds < 30, "each is stopped in about a second");
#endif
#endif

    std::puts("Too deep:");
    expectStopped("local function f() return 1 + f() end f()", "stack overflow");
    expectStopped("local function f() f(pcall(f)) end f()", "", true);
    expectStopped("local s = 'x' local function f() return (s:gsub('x', f)) end f()", "stack overflow");
    expectStopped("local t = setmetatable({}, {}) getmetatable(t).__index = function(t, k) return t[k] end return t.x", "stack overflow");
    expectStopped("local a = setmetatable({}, {}) getmetatable(a).__index = a return a.x", "loop");
    expectStopped("local function f(...) return f(1, ...) end f()", "", true);
    expectWhileLoading("x = " + std::string(100'000, '(') + "1" + std::string(100'000, ')'), "overflow");
    expectWhileLoading("x = " + std::string(100'000, '{') + std::string(100'000, '}'), "overflow");

    // The host may run the race on a thread of its own, whose stack is smaller.
    std::thread([] {
        expectStopped("local s = 'x' local function f() return (s:gsub('x', function() return tostring(setmetatable({}, { __tostring = f })) end)) end f()",
                      "stack overflow");
        std::map<std::string, std::string> files;
        for (int i = 0; i < 1000; i++) {
            files["f" + std::to_string(i) + ".lua"] = "require('f" + std::to_string(i + 1) + "')";
        }
        const TestRace race({makeMod("chain", "require('f0')", files)});
        expectText(race.error, "stack overflow", "a chain of 1000 files");
    }).join();
}

void testMemory() {
    std::puts("Memory:");
    const std::string full = "not enough memory";
    expectStopped("local t = {} for i = 1, 1e9 do t[i] = ('x'):rep(1000) .. i end", full);
    expectStopped("local s = 'x' while true do s = s .. s end", full);
    expectStopped("('x'):rep(1e9)", full);
    expectStopped("('x'):rep(9e18)", "too large");
    expectStopped("local t = {} for i = 1, 1e9 do t[i] = {} end", "", true);
    expectStopped("while true do pcall(string.rep, 'x', 5e7) end", "ran too long");
    expectStopped("local t = {} while true do pcall(function() for i = 1, 1e9 do t[#t + 1] = ('x'):rep(1e5) .. i end end) end", "ran too long");
    expectStopped("string.format('%99999d', 1)", "invalid conversion");
}

void testEachOther() {
    std::puts("Mods don't harm each other:");
    // One keeps all the memory it can get, and one never ends.
    TestRace race({makeMod("a_greedy", "kept = {} events.onStep(function() while true do kept[#kept + 1] = ('x'):rep(100000) .. #kept end end)"),
                   makeMod("b_endless", "events.onStep(function() while true do end end)"),
                   makeMod("c_good", "local list = {} events.onStep(function() list = {} for i = 1, 10000 do list[i] = { i } end shared.steps = race.step() end)")});
    const double seconds = secondsOf([&race] {
        for (race.world.step = 1; race.world.step < 300; race.world.step++) {
            race.scripts->onStep(race.world);
        }
    });
    const auto steps = race.world.shared_values.find(*TextId::parse("c_good:steps"));
    expect(steps != race.world.shared_values.end() && steps->second == SharedValue(299.0), "the good mod still runs");
    expect(countLogged("a_greedy used too much time or memory 3 times") == 1 && countLogged("b_endless used too much") == 1, "the others are switched off");
    std::printf("      300 steps: %.2f s, %d lines in the log\n", seconds, static_cast<int>(g_log.size()));

    TestRace names({makeMod("one", "score = 1 function string_of() return 'one' end print = nil events.onStep(function() shared.found = score .. string_of() end)"),
                    makeMod("two", "assert(score == nil and print ~= nil) score = 2 function string_of() return 'two' end events.onStep(function() shared.found = score .. string_of() end)")});
    names.scripts->onStep(names.world);
    expect(names.error.empty() && names.world.shared_values[*TextId::parse("one:found")] == SharedValue("1one") &&
               names.world.shared_values[*TextId::parse("two:found")] == SharedValue("2two"), "two mods with the same names");
}

}  // namespace

int main() {
    startTest();
    testAccess();
    testTime();
    testMemory();
    testEachOther();
    return finishTest("sandbox_test");
}
