// Mods that call each other and send each other events, and what happens when one of them is wrong.
#include "script_helper.hpp"

#include "mods/ui_scripts.hpp"

namespace {

double number(const World& world, const char* name) {
    const auto found = world.shared_values.find(*TextId::parse(name));
    return found != world.shared_values.end() && std::holds_alternative<double>(found->second) ? std::get<double>(found->second) : -1;
}

std::string logged() {
    std::string all;
    for (const std::string& line : g_log) {
        all += line + "\n";
    }
    return all;
}

// `first` offers something, `second` runs at the start of the race.
void expectBetween(const std::string& first, const std::string& second, const std::string& wanted) {
    const TestRace race(std::vector<Mod>{makeMod("first", first), makeMod("second", "events.onRaceStart(function() " + second + "\nend)")});
    expectText(race.error + logged(), wanted, second.substr(0, 110).c_str());
}

void testCalls() {
    std::puts("Calls:");
    const std::string first = R"(
        local kept = {}
        mods.offer("keep", function(value) kept[#kept + 1] = value value.mine = 1 return kept[1], #kept end)
        mods.offer("echo", function(...) return ... end)
        mods.offer("who", function() return shared.nobody == nil and type(options) end)
    )";
    expectBetween(first, "local f = mods.get('first') local a, b, c = f.echo(1, 'x', { list = { true, 2.5 } }) assert(a == 1 and b == 'x' and c.list[1] == true and c.list[2] == 2.5)", "");
    expectBetween(first, "local f = mods.get('first') local r = race.riders()[1] assert(f.echo(r) == r and f.echo({ who = r }).who == r and f:echo(7) == 7)", "");
    expectBetween(first, "local f, t = mods.get('first'), {} local back, count = f.keep(t) assert(count == 1 and back.mine == 1 and t.mine == nil) back.mine = 5 assert(f.keep({}).mine == 1)", "");
    expectBetween(first, "assert(mods.get('nobody') == nil and mods.get('first').nothing == nil)", "");
    expectBetween(first, "mods.get('first').nothing()", "attempt to call a nil value (field 'nothing')");
    expectBetween(first, "mods.get('first').echo(print)", "first.echo: only numbers, texts, true, false, riders, people, vehicles and plain tables of them go to another mod, not a function");
    expectBetween(first, "mods.get('first').echo(setmetatable({}, { __name = 'rider' }))", "not a table with a metatable");
    expectBetween(first, "local t = {} t.t = t mods.get('first').echo(t)", "if it is in itself, or 32 deep");
    expectBetween(first, "mods.offer('late', print)", "mods.offer only works while the mod loads");
    expectWhileLoading("mods.offer('other:thing', print)", "'other:thing' belongs to another mod");
    expectWhileLoading("mods.offer('a', print) mods.offer('a', print)", "'test_mod:a' is offered already");
    expectWhileLoading("mods.offer('a', 5)", "mods.offer needs a function, got number 5");
}

void testEvents() {
    std::puts("Events of mods:");
    const std::string listen = "events.on('second:news', function(news) shared.sum = (shared.sum or 0) * 10 + news.n news.n = 0 end)";
    const TestRace race(std::vector<Mod>{makeMod("first", listen), makeMod("second", listen + " events.onRaceStart(function() events.send('news', { n = 3 }) events.send('second:news', { n = 4 }) events.send('quiet') end)"),
                                         makeMod("third", listen)});
    expectText(race.error + logged(), "", "sent and heard");
    expect(number(race.world, "first:sum") == 34 && number(race.world, "second:sum") == 34 && number(race.world, "third:sum") == 34, "each has a copy of its own");
    expectBetween("", "events.send('first:news')", "events.send: 'first:news' belongs to another mod");
    expectWhileLoading("events.send('news')", "events.send doesn't work while the mods load");
    expectBetween("", "events.on('news', print)", "events.on only works while the mod loads");
}

void testBroken() {
    std::puts("What goes wrong stays in its mod:");
    {
        const TestRace race(std::vector<Mod>{makeMod("first", "mods.offer('bad', function() local x x() end)"),
                                             makeMod("second", "events.onRaceStart(function() shared.got = mods.get('first').bad() == nil and 1 end)")});
        expect(countLogged("first: first/main.lua:1: attempt to call a nil value") == 1 && g_log.size() == 1, logged().c_str());
        expect(number(race.world, "second:got") == 1, "the one who called goes on");
    }
    {
        const std::string back = "mods.offer('go', function(n) return mods.get('%').go(n + 1) end)";
        const auto calls = [&back](const std::string& other) { return std::string(back).replace(back.find('%'), 1, other); };
        const TestRace race(std::vector<Mod>{makeMod("first", calls("second")), makeMod("second", calls("first") + " events.onRaceStart(function() mods.get('first').go(1) shared.after = 1 end)")});
        expect(countLogged("the mods call each other in a circle, 16 deep: ... ") == 1 && g_log.size() == 1, "a circle ends, and it says so once");
        expect(number(race.world, "second:after") == 1, "and the race goes on");
    }
    {
        TestRace race(std::vector<Mod>{makeMod("first", "mods.offer('slow', function() while true do pcall(function() end) end end)"),
                                       makeMod("second", "events.onStep(function() shared.steps = (shared.steps or 0) + 1 pcall(mods.get('first') and mods.get('first').slow or tostring) shared.after = shared.steps end)")});
        for (int i = 0; i < 5; i++) {
            race.scripts->onStep(race.world);
        }
        expect(countLogged("first used too much time or memory 3 times") == 1 && countLogged("second:") == 0, "the slow one is switched off, not the one who called it");
        expect(number(race.world, "second:steps") == 5 && number(race.world, "second:after") == 5, "which then goes on without it");
    }
    {
        TestRace race(std::vector<Mod>{makeMod("first", "mods.offer('fill', function() local t = {} for i = 1, 1e9 do t[i] = { i } end end)"),
                                       makeMod("second", "events.onStep(function() mods.get('first').fill() shared.after = 1 end)")});
        race.scripts->onStep(race.world);
        race.scripts->onStep(race.world);
        expect(countLogged("first:") > 0 && countLogged("second:") == 0, "nor does it use up the memory of another");
    }
}

void testUi() {
    std::puts("In ui.lua:");
    const auto uiMod = [](const std::string& id, const std::string& ui) {
        Mod mod = makeMod(id, "");
        mod.info.kind = ModKind::VISUAL;
        mod.files["ui.lua"] = ui;
        return mod;
    };
    const std::unique_ptr<UiScripts> ui = makeUiScripts();
    std::vector<std::string> problems;
    forgetLog();
    ui->load({uiMod("first", "local kept mods.offer('color', function() local five = kept() return 'red' .. tostring(five) end) mods.offer('take', function() kept = mods.get('broken').x end)"),
              uiMod("broken", "mods.offer('x', function() return 5 end) mods.get('first').take() oops()"),
              uiMod("second", "hud.add('second:piece', function() draw.text(mods.get('first').color() .. tostring(mods.get('broken')), 1, 1) end)")},
             problems);
    UiView view;
    const DrawList drawn = ui->drawHud(view, false);
    expect(problems.size() == 1 && drawn.size() == 1 && std::get<DrawnText>(drawn[0]).text == "rednilnil", "the same, and a broken mod isn't there, not even for who had a function of it");
}

}  // namespace

int main() {
    startTest();
    testCalls();
    testEvents();
    testBroken();
    testUi();
    return finishTest("talk_test");
}
