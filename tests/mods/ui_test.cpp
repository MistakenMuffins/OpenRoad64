// ui.lua: what it can read, draw and must not do; the pieces of the HUD; what goes wrong in one mod and not in the others;
// and what a picture costs.
#include "script_helper.hpp"

#include <algorithm>
#include <chrono>
#include <fstream>
#include <iterator>

#include "mods/mod_lang.hpp"
#include "mods/ui_scripts.hpp"

namespace {

// Letters are as wide as they are high, and there is one picture.
class TestKnowledge : public DrawKnowledge {
public:
    float textWidth(const std::string& text, const TextLook& look) const override { return static_cast<float>(text.size()) * look.size; }
    float fontSize(DrawFont font) const override { return font == DrawFont::SHARP ? 0 : 11.0f; }
    bool hasPictures() const override { return has_pictures; }
    std::optional<Size> pictureSize(const TextId& picture) const override {
        constexpr const char* THERE[] = {"base:sprite_test", "base:sprite_hud", "base:sprite_weapon", "base:sprite_pickup", "base:sprite_countdown"};
        const bool is_there = std::ranges::any_of(THERE, [&](const char* start) { return picture.text().starts_with(start); });
        return is_there ? std::optional(Size{40, 20}) : std::nullopt;
    }
    bool has_pictures = true;
};

Mod makeUiMod(const std::string& id, const std::string& ui) {
    Mod mod = makeMod(id, "");
    mod.info.kind = ModKind::VISUAL;
    mod.files["ui.lua"] = ui;
    return mod;
}

// A race, and scripts that look at it.
struct TestUi {
    TestRace race{""};
    TestKnowledge knowledge;
    std::unique_ptr<UiScripts> ui = makeUiScripts();
    std::vector<std::string> problems;
    int commands = 0;
    HudStyle style = HudStyle::N64;  // the player's choice
    UiView view = {.width = 400, .pixel = 2, .players = 2, .column = 1, .seconds = 7, .rider = {}};

    explicit TestUi(const std::vector<Mod>& mods, bool has_race = true) {
        ui->setKnowledge(&knowledge);
        ui->addFunction({"game", "test", UiUse::COMMAND, [this](const UiArgs& args) {
            commands += args.whole(0, 1, 10);
            return UiValue();
        }});
        ui->addFunction({"game", "sum", UiUse::QUESTION, [](const UiArgs& args) {
            double sum = 0;
            const UiArgs options = args.fields(0, {"a", "b"});
            for (const char* const name : {"a", "b"}) {
                sum += options.field(name).isNil() ? 0 : options.field(name).number();
            }
            return UiValue(UiValue::Fields{{"sum", sum}, {"list", UiValue::List{1, "two", true}}});
        }});
        // The base game's menus name these while they load.
        for (const auto& [module, name] : {std::pair("game", "leave"), {"camera", "zoom"}}) {
            ui->addFunction({module, name, UiUse::COMMAND, [](const UiArgs&) { return UiValue(); }});
        }
        ui->addFunction({"online", "isOnline", UiUse::QUESTION, [](const UiArgs&) { return UiValue(false); }});
        ui->addFunction({"settings", "hud", UiUse::QUESTION, [this](const UiArgs&) { return UiValue(scriptText(style)); }});
        ui->addFunction({"settings", "hasNewGraphics", UiUse::QUESTION, [](const UiArgs&) { return UiValue(false); }});
        ui->load(mods, problems);
        race.world.race.is_set_up = true;
        race.world.race.order = {{race.crank, 120}, {race.axle, 80}};
        race.world.riders.find(race.axle)->order = 1;
        if (has_race) {
            setRace();
        }
        forgetLog();
    }
    explicit TestUi(const std::string& code) : TestUi(std::vector<Mod>{makeUiMod("test_mod", code)}) {}

    void setRace() { ui->setRace(&race.world, {&race.axle, 1}); }
    Rider& axle() { return *race.world.riders.find(race.axle); }
    DrawList draw(bool is_whole_window = false) {
        view.rider = is_whole_window ? RiderId() : race.axle;
        return ui->drawHud(view, is_whole_window);
    }
    std::string text() {  // of all that is drawn, one line each
        std::string all;
        for (const auto& drawn : draw()) {
            if (const auto* const text = std::get_if<DrawnText>(&drawn)) {
                all += text->text + "\n";
            }
        }
        return all;
    }
};

std::string logged() {
    std::string all;
    for (const std::string& line : g_log) {
        all += line;
    }
    return all;
}

// Runs the code while a piece is drawn. Without `wanted` it must work, else fail with that in the log.
void expectInHud(const std::string& code, const std::string& wanted) {
    TestUi test("hud.add('test_mod:piece', function(view) " + code + "\nend)");
    expectText(test.problems.empty() ? "" : test.problems[0], "", "loads");
    test.draw();
    expectText(logged(), wanted, code.substr(0, 110).c_str());
}

// The same for the world. Gives what was drawn.
WorldDrawList drawInWorld(const std::string& code, const std::string& wanted, WorldEye* eye = nullptr) {
    TestUi test("world.addDrawing('test_mod:world', function(view) " + code + "\nend)");
    expectText(test.problems.empty() ? "" : test.problems[0], "", "loads");
    test.view.rider = test.race.axle;
    WorldEye own = {{0, 0, 5}, {10, 0, 5}};
    const PicturePlaces places = {[](RiderId) { return Vec3f{1, 2, 3}; }, [](PersonId) { return std::nullopt; }, [](VehicleId) { return std::nullopt; }, [](ObjectId) { return std::nullopt; }};
    WorldDrawList drawn = test.ui->drawWorld(test.view, eye != nullptr ? *eye : own, places);
    expectText(logged(), wanted, code.substr(0, 110).c_str());
    return drawn;
}

void testWorldDrawing() {
    const WorldDrawList drawn = drawInWorld(R"(
        draw.sprite('base:sprite_test', 1, 2, 3, { width = 4, turn = 90, color = Color.RED })
        draw.line(0, 0, 0, 0, 0, 9, { width = 0.5, ignore_lighting = true })
        draw.triangles({ { 1, 2, 3 }, { 4, 5, 6, u = 1 }, { 7, 8, 9, color = Color.BLACK } }, { fog = false })
        local x, y, z = draw.placeOf(race.riders()[1])
        draw.line(x, y, z, 0, 0, 0))", "");
    expect(drawn.sprites.size() == 1 && drawn.sprites[0].place.z == 3 && drawn.sprites[0].width == 4, "a sprite at its place");
    expect(drawn.lines.size() == 2 && drawn.lines[0].width == 0.5f && drawn.lines[0].look.ignores_light && drawn.lines[1].from.y == 2, "lines, one from a rider's place in the picture");
    expect(drawn.triangles.size() == 1 && drawn.triangles[0].corners.size() == 3 && drawn.triangles[0].corners[1].u == 1 && !drawn.triangles[0].in_fog, "a triangle");

    WorldEye eye = {{0, 0, 5}, {10, 0, 5}};
    drawInWorld("local x, y, z = draw.camera() draw.setCamera(x, y, z + 20, 0, 0, 0)", "", &eye);
    expect(eye.eye.z == 25 && eye.target.x == 0, "a script puts the camera elsewhere");
    drawInWorld("draw.setCamera(1, 1, 1, 2, 2, 2) nothing.here()", "nothing", &eye);
    expect(eye.eye.z == 25, "but not if it fails");

    drawInWorld("draw.setCamera(1, 1, 1, 1, 1, 1)", "another than its own");
    expect(drawInWorld("draw.line(0, 0, 0, 1, 1, 1) draw.sprite('base:sprite_test', 0 / 0, 0, 0)", "needs a number for x").lines.empty(), "nothing of a script that fails");
    drawInWorld("draw.sprite('base:sprite_test', 1e30, 0, 0)", "needs a number for x from -");
    drawInWorld("draw.model('test_mod:model_gone', 0, 0, 0)", "there is no model");
    drawInWorld("draw.triangles({ { 1, 2, 3 } })", "three corners");
    drawInWorld("for i = 1, 20001 do draw.line(0, 0, 0, 1, 1, 1) end", "more than 20000");
    expectInHud("draw.line(0, 0, 0, 1, 1, 1)", "world.addDrawing");

    TestUi test("hud.add('test_mod:piece', function(view) particles.add({ x = 1, y = 2, z = 3, velocity = { z = 4 }, size = 2 }) end)");
    test.draw();
    const std::vector<NewParticle> particles = test.ui->takeParticles();
    expect(particles.size() == 1 && particles[0].place.y == 2 && particles[0].velocity.z == 4 && particles[0].end_size == 2, "a particle");
    expect(test.ui->takeParticles().empty(), "only once");
    expectInHud("particles.add({ x = 0, y = 0, z = 0, life = -1 })", "life");
}

void expectWhenLoaded(const std::string& code, const std::string& wanted) {
    const TestUi test(code);
    expectText(test.problems.empty() ? "" : test.problems[0], wanted, code.substr(0, 110).c_str());
}

void testReading() {
    std::puts("What it reads:");
    expectInHud("assert(view.width == 400 and view.height == 240 and view.pixel == 2 and view.players == 2 and view.seconds == 7)", "");
    expectInHud("assert(view.column == 2 and view.row == 1)", "");
    expectInHud("local r = view.rider assert(r.name() == 'Axle' and r:health() == 100 and r.maxHealth() == 100 and r.isOnBike() ~= nil)", "");
    expectInHud("assert(view.race.riderCount() == 2 and race.riders()[2].name() == 'Crank' and view.race.phase() == RacePhase.COUNTDOWN)", "");
    expectInHud("assert(#race.people() == 0 and view.rider.nearestPerson() == nil and race.riders()[2].target() == nil)", "");
    expectInHud("race.addPerson({ x = 1, y = 1 })", "race.addPerson");
    expectInHud("race.riders()[2].setTarget(false)", "rider.setTarget");
    expectInHud("assert(#race.ownRiders() == 1 and race.ownRiders()[1] == view.rider and race.isRunning())", "");
    expectInHud("assert(race.mode() == GameMode.THRASH and race.level() == RaceLevel.LEVEL_1 and race.laps() == 1 and not race.isCircuit())", "");
    expectInHud("assert(race.timeText(83.45) == '1:23.45' and race.timeText(0) == '0:00.00')", "");
    expectInHud("assert(view.rider.place() == 2 and view.rider.distance() == 80 and view.rider.metresBehindLeader() == 40)", "");
    expectInHud("assert(view.rider.nearest() == nil and view.rider.waterDepth() == 0 and view.rider.time() == 0)", "");
    expectInHud("assert(race.results()[1].name() == 'Crank')", "");
    {
        TestUi test("hud.add('test_mod:piece', function(view) assert(race.results()[1] == view.rider and race.results()[2].name() == 'Crank') end)");
        World& world = test.race.world;
        world.rules.mode = GameMode::PED_HUNT;
        test.axle().score = world.riders.find(test.race.crank)->score = 2;
        world.riders.find(test.race.crank)->score_place = 1;
        test.draw();
        expectText(logged(), "", "with points it is by those, and by who had them first");
    }
    expectInHud("assert(#content.bikes() > 0 and sky.weather().rain == 0)", "");
    expectInHud("view.wdith = 3", "can't be changed");
    expectInHud("return view.wdith", "view has no 'wdith'");
    expectInHud("return race.phsae()", "race has no 'phsae'");
    expectInHud("return race.phase() == RacePhase.RUNNING", "RacePhase has no 'RUNNING'");

    TestUi test("hud.add('test_mod:piece', function(view)\n"
                "  local r = view.rider\n"
                "  local other, gap = r.nearest()\n"
                "  draw.text(('%s %.1f %.2f %.0f %d'):format(other.name(), gap, r.mph(), r.rpm(), r.gear()), 0, 0)\n"
                "  draw.text(('%g %g %.1f'):format(r.bodyHealth(), r.maxBodyHealth(), race.clock()), 0, 0)\n"
                "  draw.text(tostring(r.sign()) .. ' ' .. tostring(select(2, r.sign())), 0, 0)\n"
                "  draw.text(('%s %s %s'):format(r.isWrecked(), r.isFinished(), r.time()), 0, 0)\n"
                "end)");
    Rider& axle = test.axle();
    axle.info.nearest = test.race.crank;
    axle.info.nearest_gap = 40;
    axle.machine.speedometer = 10;
    axle.machine.avg_rpm = 8371;
    axle.machine.gear = 3;
    axle.body.health = 550;
    axle.body.max_health = 1100;
    axle.path.off_since = 1;
    axle.path.way_angle = 3;
    axle.info.wrecked = true;
    axle.info.race_time = 1234;
    test.race.world.race.phase = RacePhase::RACING;
    test.race.world.race.clock = 2.5f;
    expectText(test.text(), "Crank 40.0 22.37 8371 3\n550 1100 2.5\nTurn.BACK true\ntrue false 12.34\n", "the values are the race's");
    expectText(logged(), "", "without an error");

    TestUi none({makeUiMod("test_mod", "hud.add('test_mod:piece', function(view) assert(view.rider == nil and not race.isRunning()) race.track() end)")}, false);
    none.draw();
    expectText(logged(), "race.track only works during a race; race.isRunning() tells whether there is one", "without a race it says so");
}

void testNotChanging() {
    std::puts("It can't change the race:");
    expectInHud("view.rider.addDamage(5)", "rider.addDamage changes the race, and ui.lua can only look at it");
    expectInHud("race.exit()", "race.exit changes the race");
    expectInHud("race.addRider({ name = 'Bo' })", "race.addRider changes the race");
    expectInHud("sky.setWeather({ rain = 1 })", "sky.setWeather changes the race");
    expectInHud("shared.points = 3", "can only look at it");
    expectInHud("random.int(5)", "random");
    expectInHud("game.test(1)", "game.test only works when the player does something in a menu");
    expectInHud("hud.add('test_mod:other', function() end)", "hud.add only works while ui.lua loads");
    expectInHud("menu.close()", "menu.close only works when the player does something in a menu");
    expectWhenLoaded("content.changeBike('base:starter', { mass = 5 })", "content.changeBike changes the race");
    expectWhenLoaded("events.onStep(function() end)", "events.onStep doesn't work in ui.lua");
    expectWhenLoaded("draw.box(0, 0, 1, 1, Color.RED)", "draw.box only works in a function given to hud.add");
    expectWhenLoaded("race.riders()", "race.riders only works during a race");
    expectWhileLoading("events.onRide(function() end)", "events.onRide only works in ui.lua");
    expectWhileLoading("hud.add('test_mod:a', function() end)", "hud");
    expectInHud("local t = game.sum({ a = 2, b = 3 }) assert(t.sum == 5 and t.list[2] == 'two' and t.list[3] == true)", "");
    expectInHud("game.sum({ c = 2 })", "game.sum has no option 'c'");
    expectInHud("game.sum({ a = 'x' })", "game.sum: a needs a number, got 'x'");
}

void testDrawing() {
    std::puts("Drawing:");
    TestUi test("hud.add('test_mod:piece', function(view)\n"
                "  draw.text('abc', 100, 20, { size = 10, align = Align.RIGHT, color = color(1, 0, 0, 0.5), font = Font.ORIGINAL_SMALL, shadow = true })\n"
                "  draw.box(1, 2, 3, 4, Color.WHITE)\n"
                "  draw.clip(10, 10, 100, 100, function()\n"
                "    draw.picture('base:sprite_test', 5, 6, { turn = 90, left = 0.5, mirror = true, rider = 3 })\n"
                "    draw.clip(50, 50, 100, 100, function() draw.text(7, 0, 0) end)\n"
                "  end)\n"
                "  draw.triangles({ { 0, 0, color = Color.RED }, { 1, 0 }, { 0, 1, u = 1, v = 0.5 } }, { color = Color.BLACK })\n"
                "end)");
    const DrawList list = test.draw();
    expectText(logged(), "", "no error");
    expect(list.size() == 9, "all is there, in its order");
    if (list.size() == 9) {
        const auto& text = std::get<DrawnText>(list[0]);
        expect(text.x == 70 && text.look.has_shadow && text.look.color.red == 1 && std::abs(text.look.color.alpha - 0.5f) < 0.01f &&
                   text.look.font == DrawFont::ORIGINAL_SMALL, "text, to the right");
        const auto& picture = std::get<DrawnPicture>(list[3]);
        expect(picture.rect == DrawRect{5, 6, 20, 20} && picture.left == 1 && picture.right == 0.5f && std::abs(picture.turn - 1.5708f) < 0.001f && picture.rider == 3, "a mirrored part of a picture");
        expect(std::get<DrawnClip>(list[4]).rect == DrawRect{50, 50, 60, 60} && std::get<DrawnClip>(list[6]).rect == DrawRect{10, 10, 100, 100} &&
                   !std::get<DrawnClip>(list[7]).rect, "a clip in a clip, and back");
        const auto& triangles = std::get<DrawnTriangles>(list[8]);
        expect(triangles.corners.size() == 3 && triangles.corners[0].color.red > 0.8f && triangles.corners[1].color.red == 0 && triangles.corners[2].v == 0.5f, "triangles");
    }
    expectInHud("assert(draw.hasPicture('base:sprite_test') and not draw.hasPicture('base:sprite_none'))", "");
    expectInHud("local w, h = draw.pictureSize('base:sprite_test') assert(w == 40 and h == 20 and draw.hasPictures() and draw.fontSize(Font.ORIGINAL_LARGE) == 11)", "");
    expectInHud("assert(draw.textWidth('abcd', { size = 5 }) == 20)", "");
    expectInHud("draw.picture('base:sprite_tset', 0, 0)", "there is no picture 'base:sprite_tset'");
    expectInHud("draw.picture('base:sprite_test', 0, 0, { rider = 0 })", "needs a whole number from 1 to 20");
    expectInHud("draw.text('a', 0)", "draw.text takes 3 to 4 values, got 2");
    expectInHud("draw.text(nil, 0, 0)", "draw.text needs a text, got nil");
    expectInHud("draw.text('a', 0, 0, { colour = Color.RED })", "draw.text has no option 'colour'");
    expectInHud("draw.text('a', 0, 0, { color = 5 })", "needs a colour such as color(1, 0.5, 0), got number 5");
    expectInHud("draw.text('a', 0, 0, { align = Font.SHARP })", "needs a Align, got 'Font.SHARP'");
    expectInHud("draw.box(0, 0, 0/0, 1, Color.RED)", "draw.box needs a width");
    expectInHud("draw.triangles({ { 0, 0 } })", "three corners");
    expectInHud("for i = 1, 200000 do draw.box(0, 0, 1, 1, Color.RED) end", "more than 100000 things");

    TestUi launcher("hud.add('test_mod:piece', function(view) assert(not draw.hasPictures()) draw.picture('base:sprite_test', 0, 0) end)");
    launcher.knowledge.has_pictures = false;
    launcher.draw();
    expectText(logged(), "the pictures come from the ROM and aren't ready yet", "no pictures on the launcher, and it says so");
}

void testPieces() {
    std::puts("Pieces of the HUD:");
    const auto piece = [](const std::string& id, const std::string& more = "") {
        return "hud.add('" + id + "', function() draw.text('" + id + "', 0, 0) end" + more + ")\n";
    };
    const std::string base = piece("base:one") + piece("base:two") + piece("base:three") + piece("base:whole", ", { whole_window = true }");
    TestUi test({makeUiMod("base", base),
                 makeUiMod("test_mod", piece("test_mod:first", ", { order = -1 }") +
                                           "hud.remove('base:one')\n"
                                           "hud.replace('base:two', function() draw.text('new', 1, 1) end)\n"
                                           "hud.move('base:three', 10, -5)\n"
                                           "assert(table.concat(hud.names(), ' ') == 'test_mod:first base:two base:three base:whole')")});
    expect(test.problems.empty(), "a mod changes the base's");
    expectText(test.text(), "test_mod:first\nnew\nbase:three\n", "in their order");
    const DrawList list = test.draw();
    expect(std::get<DrawnText>(list.back()).x == 10 && std::get<DrawnText>(list.back()).y == -5, "one is moved");
    expect(test.draw(true).size() == 1, "one is for the whole window");
    expectWhenLoaded("hud.remove('base:spedometer')", "there is no 'base:spedometer'");
    expectWhenLoaded("hud.add('other_mod:piece', function() end)", "the ID must begin with this mod's own, 'test_mod:'");
    expectWhenLoaded("hud.add('test_mod:a', function() end) hud.add('test_mod:a', function() end)", "is there already");
    expectWhenLoaded("hud.add('test_mod:a', 5)", "needs a function, got number 5");
}

void testBroken() {
    std::puts("What goes wrong stays in its mod:");
    const std::string good = "hud.add('good_mod:piece', function() draw.text('good', 0, 0) end)";
    TestUi loading({makeUiMod("base", "hud.add('base:piece', function() draw.text('base', 0, 0) end)"),
                    makeUiMod("bad_mod", "hud.remove('base:piece') hud.add('bad_mod:piece', function() end)\nerror('oh no')"), makeUiMod("good_mod", good)});
    expect(loading.problems.size() == 1 && contains(loading.problems[0], "bad_mod/ui.lua:2: oh no"), "a broken ui.lua is left out");
    expectText(loading.text(), "base\ngood\n", "with all that it had changed");

    TestUi test({makeUiMod("bad_mod", "hud.add('bad_mod:piece', function() draw.text('half', 0, 0)\nlocal x = nil + 1 end)"), makeUiMod("good_mod", good)});
    expectText(test.text(), "good\n", "a failing piece isn't drawn, not even half");
    expect(countLogged("bad_mod/ui.lua:2: attempt to perform arithmetic") == 1 || contains(logged(), "ui.lua:2:"), "the log has its file and line");
    for (int i = 0; i < 9; i++) {
        test.draw();
    }
    expect(countLogged("ui.lua:2:") == 4, "the 1st, 2nd, 4th and 8th time");

    TestUi slow({makeUiMod("slow_mod", "hud.add('slow_mod:slow', function() while true do end end)\nhud.add('slow_mod:fine', function() draw.text('fine', 0, 0) end)")});
    for (int i = 0; i < 5; i++) {
        expect(slow.text() == "fine\n", "the other piece goes on");
    }
    expect(countLogged("slow_mod:slow used too much time or memory 3 times: it is off") == 1, "a slow piece is switched off");
}

void testGameMenu() {
    std::puts("A page of the main game:");
    TestUi test("menu.add('test_mod:page', { look = Look.GAME, background = 'base:sprite_test', left = 20, top = 30, bottom = 170, size = 12, row_height = 15,\n"
                "  confirm_key = 'test_mod.go', back_key = 'test_mod.leave', has_confirm = false, rows = function() return {\n"
                "    { kind = Row.CHOICE, label = 'A', value = 'x', has_left = false, size = 9, indent = 4, gap = 3, on_change = function() end },\n"
                "    { kind = Row.ACTION, label = 'B' } } end })\n"
                "menu.add('test_mod:broken', { look = Look.GAME, rows = function() return { { kind = Row.ACTION, label = 'A', size = -1 } } end })\n"
                "menu.add('test_mod:panel', { rows = function() return { { kind = Row.INFO, label = 'A' } } end })");
    const std::optional<UiMenu> page = test.ui->menu("test_mod:page");
    expect(page && page->look == MenuLook::GAME && page->background == "base:sprite_test" && page->left == 20.0f && page->top == 30.0f && page->bottom == 170.0f &&
               page->size == 12.0f && page->row_height == 15.0f && !page->has_confirm && !page->confirm.empty() && !page->back.empty(),
           "it has its options");
    const std::vector<UiRow> rows = test.ui->rows("test_mod:page").value_or(std::vector<UiRow>());
    expect(rows.size() == 2 && !rows[0].has_left && rows[0].has_right && rows[0].size == 9.0f && rows[0].indent == 4 && rows[0].gap == 3, "and so has a row");
    expect(rows.size() == 2 && rows[1].has_left && rows[1].has_right && !rows[1].size && rows[1].indent == 0 && rows[1].gap == 0, "which are as usual without them");
    const std::optional<UiMenu> panel = test.ui->menu("test_mod:panel");
    expect(panel && panel->look == MenuLook::PANEL && panel->background.empty() && panel->has_confirm && !panel->left, "as are other menus");
    expectText(logged(), "", "no error");
    test.ui->rows("test_mod:broken");
    expectText(logged(), "size", "letters of no size are an error");
}

// Rows that stand where they want, and what a page does with typed letters.
void testPlacedRows() {
    std::puts("A page with buttons:");
    TestUi test("local typed = ''\n"
                "menu.add('test_mod:page', { look = Look.GAME, background = function() return 'base:sprite_' .. (typed == '' and 'none' or 'some') end, first_key = 'b', has_back = false,\n"
                "  on_letters = function(text) typed = typed .. text end, on_erase = function() typed = typed:sub(1, -2) end, on_start = function() typed = 'start' end,\n"
                "  rows = function() return {\n"
                "    { kind = Row.CHOICE, key = 'a', x = 10, y = 20, width = 100, height = 50, has_brackets = true, on_change = function() end, on_up_down = function(d) typed = typed .. d end },\n"
                "    { kind = Row.ACTION, key = 'b', label = typed, x = 5, y = 7, on_use = function() end } } end })\n"
                "menu.add('test_mod:wrong', { look = Look.GAME, background = function() return 'no picture' end, rows = function() return {} end })");
    const auto rows = [&] { return test.ui->rows("test_mod:page").value_or(std::vector<UiRow>()); };
    const std::vector<UiRow> first = rows();
    expect(first.size() == 2 && first[0].x == 10.0f && first[0].y == 20.0f && first[0].width == 100.0f && first[0].height == 50.0f && first[0].has_brackets && first[0].up_down &&
               first[1].x == 5.0f && !first[1].width && !first[1].has_brackets && !first[1].up_down,
           "each stands in its place");
    const std::optional<UiMenu> before = test.ui->menu("test_mod:page");
    expect(before && before->first == "b" && !before->has_back && before->has_letters && before->has_start && before->background == "base:sprite_none", "and the page has its options");
    test.ui->typeLetters("test_mod:page", "Zoe");
    test.ui->eraseLetter("test_mod:page");
    expect(rows()[1].label == "Zo" && test.ui->menu("test_mod:page")->background == "base:sprite_some", "it gets what is typed");
    rows()[0].up_down(-1);
    expect(rows()[1].label == "Zo-1", "Up is for the row");
    test.ui->pressStart("test_mod:page");
    expect(rows()[1].label == "start", "and Start for the page");
    expectText(logged(), "", "no error");
    test.ui->menu("test_mod:wrong");
    expectText(logged(), "no picture", "a background that is no ID is an error");
}

void testEvents() {
    std::puts("Events:");
    TestUi test("local count, last, starts = 0, '', 0\n"
                "events.onRaceStart(function() starts = starts + 1 end)\n"
                "events.onRide(function(event)\n"
                "  count = count + 1\n"
                "  last = ('%s %s %s %g'):format(event.kind == RideEvent.CRASH, event.rider.name(), event.other and event.other.name(), event.strength)\n"
                "end)\n"
                "hud.add('test_mod:piece', function() draw.text(starts .. ' ' .. count .. ' ' .. last, 0, 0) end)");
    test.ui->raceStarted();
    RideEvent event;
    event.kind = RideEventKind::CRASH;
    event.rider = test.race.axle;
    event.other = test.race.crank;
    event.strength = 12;
    test.ui->sendRideEvents({&event, 1});
    expectText(test.text(), "1 1 true Axle Crank 12\n", "a crash");
    event.other = {};
    event.kind = RideEventKind::LAND;
    test.ui->sendRideEvents({&event, 1});
    expectText(test.text(), "1 2 false Axle nil 12\n", "and one without another rider");
    expectText(logged(), "", "no error");
}

void testOptions() {
    std::puts("Options:");
    Mod mod = makeUiMod("test_mod", "local first = options.color\nhud.add('test_mod:piece', function(view) draw.text(first .. ' ' .. options.color .. ' ' .. tostring(options['other:laps']), 1, 2) end)");
    mod.options = {{.id = "color", .label_key = "test_mod.color", .kind = OptionKind::TEXT, .usual = std::string("red")}};
    mod.chosen = {{"color", "blue"}};
    TestUi test({mod});
    expectText(test.text(), "blue blue nil\n", "as the player has set it");
    test.ui->changeOptions({{*TextId::parse("test_mod:color"), std::string("green")}});
    expectText(test.text(), "blue green nil\n", "and what he sets during the race");
    expectText(logged(), "", "no error");
}

// Every function of ui_api.cpp is in the guide's tables, and everything in them is there.
void testGuide() {
    const auto read = [](const char* path) {
        std::ifstream file(path);
        return std::string(std::istreambuf_iterator<char>(file), {});
    };
    const std::string guide = read(OR64_MODDING_GUIDE);
    int count = 0;
    for (const auto& [file, list] : {std::pair(OR64_MODS_DIR "/../src/mods/ui_api.cpp", "UI_FUNCTIONS[] = {"), {OR64_MODS_DIR "/../src/mods/ui_drawing.cpp", "WORLD_FUNCTIONS[] = {"}}) {
        const std::string code = read(file);
        const std::size_t end = code.find("\n};", code.find(list));
        for (std::size_t at = code.find("{\"", code.find(list)); at < end; at = code.find("{\"", at + 1)) {
            const std::string module = code.substr(at + 2, code.find('"', at + 2) - at - 2);
            const std::size_t second = code.find('"', at + module.size() + 3) + 1;
            const std::string name = (module.empty() ? "" : module + ".") + code.substr(second, code.find('"', second) - second);
            count++;
            if (!contains(guide, "\n| `" + name + "(")) {
                expect(false, ("missing in the guide: " + name).c_str());
            }
        }
    }
    expect(count > 20, "docs/modding.md lists every function of ui.lua");
    const std::size_t start = guide.find("    hud.add(\"my_mod:gap\"");
    const std::string script = guide.substr(start, guide.find("### The view") - start);
    TestUi shown({makeUiMod("base", "hud.add('base:place', function() end)"), makeUiMod("my_mod", script)});
    shown.axle().info.nearest = shown.race.crank;
    shown.axle().info.nearest_gap = 12;
    expectText(shown.problems.empty() ? "" : shown.problems[0], "", "the guide's ui.lua loads");
    expectText(shown.text(), "Crank 12 m\n", "and does what it says");
}

// --- The base game's own HUD ---

// Axle races behind Crank, in one of the parts that the window has.
struct BaseHud : TestUi {
    BaseHud() : TestUi(readBase()) {
        race.world.race.phase = RacePhase::RACING;
        race.world.race.clock = 10;
        RacerInfo& info = axle().info;
        info.racing = race.world.riders.find(race.crank)->info.racing = true;
        info.nearest = race.crank;
        info.nearest_gap = 40;
        axle().place = 2;
        Bike& bike = axle().machine;
        bike.speedometer = 30;
        bike.avg_rpm = 5000;
        bike.params.max_rpm = 8000;
        axle().body.health = axle().body.max_health = 1100;
        usePart(1, 0, 320);
    }

    static std::vector<Mod> readBase() {
        std::vector<std::string> problems;
        std::vector<Mod> mods = readMods(OR64_MODS_DIR, problems);
        std::erase_if(mods, [](const Mod& mod) { return mod.info.id != "base"; });
        return mods;
    }

    void usePart(int players, int number, float width) {
        view.players = players;
        view.column = players > 2 ? number % 2 : 0;
        view.row = players > 2 ? number / 2 : number;
        view.pixel = players > 1 ? 2.0f : 1.0f;
        view.width = width;
    }
    bool shows(const std::string& wanted) { return contains("\n" + text(), "\n" + wanted + "\n"); }
    std::optional<DrawnText> find(const std::string& wanted) {
        for (const auto& drawn : draw()) {
            if (const auto* const text = std::get_if<DrawnText>(&drawn); text != nullptr && text->text == wanted) {
                return *text;
            }
        }
        return std::nullopt;
    }
    std::vector<std::string> pictures() {
        std::vector<std::string> all;
        for (const auto& drawn : draw()) {
            if (const auto* const picture = std::get_if<DrawnPicture>(&drawn)) {
                all.push_back(picture->picture.text());
            }
        }
        return all;
    }
    void happen(RideEventKind kind, RiderId other = {}, float strength = 0) {
        const RideEvent event = {.kind = kind, .rider = race.axle, .other = other, .strength = strength};
        ui->sendRideEvents({&event, 1});
    }
};

void testBaseHud() {
    std::puts("The base game's HUD:");
    BaseHud hud;
    expect(hud.problems.empty(), "it loads");
    expect(hud.shows("2/2") && hud.shows("067") && hud.shows("40.0") && hud.shows("Crank"), "place, speed and the nearest rider");
    expect(hud.pictures() == std::vector<std::string>{"base:sprite_hud_bar_frame", "base:sprite_weapon_hands"}, "the condition's frame and the weapon");

    // The N64's places: from both edges in a wide picture.
    const std::optional<DrawnText> speed = hud.find("067"), place = hud.find("2/2");
    hud.usePart(1, 0, 560);
    const std::optional<DrawnText> speed_wide = hud.find("067"), place_wide = hud.find("2/2");
    expect(speed && speed->x == 262 && speed_wide && speed_wide->x == 502 && place && place->x == 84 && place_wide && place_wide->x == 84, "wide pictures keep the distance to their edges");

    hud.style = HudStyle::PLAIN;
    expect(hud.shows("race.hud.mph") && hud.shows("67") && !hud.shows("067"), "the other style is there at once");
    hud.style = HudStyle::N64;
    expect(hud.shows("067"), "and back");

    // Every part of every split screen, wide and narrow, before, in and after the race.
    for (const HudStyle style : {HudStyle::N64, HudStyle::PLAIN}) {
        hud.style = style;
        for (const RacePhase phase : {RacePhase::COUNTDOWN, RacePhase::RACING, RacePhase::OVER}) {
            hud.race.world.race.phase = phase;
            for (const int players : {1, 2, 3, 4}) {
                for (int part = 0; part < players; part++) {
                    for (const float shape : {4 / 3.0f, 16 / 9.0f, 21 / 9.0f, 32 / 9.0f}) {
                        hud.usePart(players, part, VIEW_HEIGHT * shape * (players == 2 ? 2 : 1));
                        hud.draw();
                        hud.draw(true);
                    }
                }
            }
        }
    }
    expectText(logged(), "", "without an error in any part of any window");
    hud.style = HudStyle::N64;
    hud.race.world.race.phase = RacePhase::OVER;
    expect(hud.draw().empty(), "once the race is over the results have the screen");
}

void testBaseMessages() {
    std::puts("Its messages:");
    BaseHud hud;
    float& clock = hud.race.world.race.clock;
    hud.happen(RideEventKind::CRASH, hud.race.crank);
    expect(hud.shows("race.message.crashed_by"), "who made him crash");
    const std::optional<DrawnText> fresh = hud.find("race.message.crashed_by");
    clock += 1;
    const std::optional<DrawnText> older = hud.find("race.message.crashed_by");
    expect(fresh && older && fresh->look.color.alpha == 1 && std::abs(older->look.color.alpha - 0.75f) < 0.001f, "it fades");
    clock += 1.6f;
    expect(hud.shows("race.message.crashed_by"), "still there after 2.6 seconds");
    clock += 0.1f;
    expect(!hud.shows("race.message.crashed_by"), "and gone after 2.7");
    hud.happen(RideEventKind::CRASH);
    expect(hud.shows("race.message.fell"), "a fall without anybody else");
    hud.happen(RideEventKind::SLIDE_START);
    expect(hud.shows("race.message.slide") && !hud.shows("race.message.fell"), "the next message takes the place of the last");
    for (const RideEventKind kind : {RideEventKind::KNOCKED_OUT, RideEventKind::SLIDE_SAVED, RideEventKind::ROTATION, RideEventKind::ENDO, RideEventKind::BARREL_ROLL}) {
        hud.happen(kind, hud.race.crank, 372);
    }
    expect(hud.shows("race.message.barrel_roll"), "stunts");
    hud.happen(RideEventKind::SHORTCUT, {}, 0.012f);
    expect(hud.shows("race.message.shortcut_small"), "a small shortcut");
    hud.happen(RideEventKind::SHORTCUT, {}, 0.051f);
    expect(hud.shows("race.message.shortcut_large"), "a large one");
    hud.usePart(4, 3, 320);
    expect(!hud.shows("race.message.shortcut_large"), "a quarter of the window has no room for them");
    hud.usePart(1, 0, 320);
    hud.ui->raceStarted();
    expect(!hud.shows("race.message.shortcut_large"), "a new race begins without them");
    expectText(logged(), "", "no error");
}

void testBaseFights() {
    std::puts("Its weapons and blows:");
    BaseHud hud;
    const auto has = [&](const char* wanted) {
        const std::vector<std::string> pictures = hud.pictures();
        return std::ranges::find(pictures, wanted) != pictures.end();
    };
    hud.axle().body.attack.selected = Weapon::CHAIN;
    hud.axle().machine.weapon_count[Weapon::CHAIN] = 1;
    expect(has("base:sprite_weapon_chain") && !has("base:sprite_weapon_hands") && !hud.shows("1"), "the weapon in his hand");
    hud.axle().machine.weapon_count[Weapon::CHAIN] = 3;
    expect(hud.shows("3"), "how many he has, from two on");
    hud.axle().body.attack.power_up = PowerUp::QUAD_DAMAGE;
    hud.axle().body.attack.power_up_time = 8;
    expect(has("base:sprite_pickup_quad_damage"), "what makes his blows harder");
    hud.axle().body.attack.power_up_time = 4;
    float& clock = hud.race.world.race.clock;
    int shown = 0;
    for (int i = 0; i < 12; i++) {
        clock += 1 / 12.0f;
        shown += has("base:sprite_pickup_quad_damage") ? 1 : 0;
    }
    expect(shown == 6, "it blinks for the last 5 seconds");
    hud.style = HudStyle::PLAIN;
    expect(hud.shows("race.hud.weapon_count") && hud.shows("race.hud.power_up") && hud.shows("race.hud.rider"), "the plain style has them in words");
    hud.style = HudStyle::N64;

    const auto blow = [&](RideEventKind kind, Weapon weapon, bool by_axle) {
        const RiderId axle = hud.race.axle, crank = hud.race.crank;
        const RideEvent event = {.kind = kind, .rider = by_axle ? crank : axle, .other = by_axle ? axle : crank, .strength = 300, .weapon = weapon};
        hud.ui->sendRideEvents({&event, 1});
    };
    blow(RideEventKind::BLOW, Weapon::BANANA, true);
    expect(hud.shows("race.message.hit") && !hud.shows("race.message.hit_by.banana"), "a blow of his");
    blow(RideEventKind::BLOW, Weapon::BANANA, false);
    expect(hud.shows("race.message.hit_by.banana") && hud.shows("race.message.hit"), "and one that he gets");
    blow(RideEventKind::WHEEL_JAMMED, Weapon::BATON, true);
    blow(RideEventKind::STUNNED, Weapon::CATTLE_PROD, false);
    expect(hud.shows("race.message.jammed") && hud.shows("race.message.stunned_by"), "a jammed wheel and a stun");
    blow(RideEventKind::BLINDED, Weapon::MACE_SPRAY, false);
    expect(hud.shows("race.message.blinded_by"), "mace");
    blow(RideEventKind::WEAPON_STOLEN, Weapon::CHAIN, true);
    expect(hud.shows("race.message.stole_weapon"), "he has taken a weapon");
    blow(RideEventKind::WEAPON_STOLEN, Weapon::CHAIN, false);
    expect(hud.shows("race.message.weapon_stolen_by"), "and lost one");

    hud.axle().info.is_it = true;
    hud.race.world.rules.mode = GameMode::TAG;
    for (const HudStyle style : {HudStyle::N64, HudStyle::PLAIN}) {
        hud.style = style;
        for (const int players : {1, 2, 4}) {
            hud.usePart(players, players - 1, 320);
            expect(hud.shows("race.hud.you_are_it"), "in Tag he sees that he is it");
        }
    }
    expectText(logged(), "", "no error");
}

void testBaseStates() {
    std::puts("Its warnings:");
    BaseHud hud;
    hud.axle().machine.water_depth = 0.2f;
    expect(hud.shows("race.hud.in_water"), "a bike in the water");
    hud.axle().machine.water_depth = 0;
    hud.axle().info.wrecked = true;
    hud.axle().info.racing = false;
    const std::optional<DrawnText> place = hud.find("2/2");
    expect(hud.shows("race.hud.wrecked") && !hud.shows("067") && place && place->x == 25, "a rider who is out only sees that, and his place at the edge");

    BaseHud fast;
    fast.draw();
    fast.axle().machine.speedometer = 40;
    fast.view.seconds += 0.04;
    expect(fast.shows("069"), "the speed follows a tenth of the way in 1/25 second");
    fast.view.seconds += 10;
    expect(fast.shows("089"), "and gets there");
    expectText(logged(), "", "no error");
}

// The whole HUD of the base mod for 1 and 4 players. Only shown, as a busy PC takes longer.
void measure() {
    for (const HudStyle style : {HudStyle::N64, HudStyle::PLAIN}) {
        BaseHud hud;
        hud.style = style;
        hud.happen(RideEventKind::CRASH, hud.race.crank);
        for (const int players : {1, 2, 4}) {
            constexpr int PICTURES = 2000;
            const auto start = std::chrono::steady_clock::now();
            for (int i = 0; i < PICTURES * players; i++) {
                hud.usePart(players, i % players, 427);
                hud.draw();
            }
            const std::chrono::duration<double, std::milli> time = std::chrono::steady_clock::now() - start;
            std::printf("      %s: the scripts take %.3f ms a picture with %d players\n", scriptText(style).c_str(), time.count() / PICTURES, players);
        }
    }
}

// ui.lua's own sounds are for this PC alone.
void testUiSounds() {
    TestUi shown({makeUiMod("horns", "menu.add('horns:menu', { rows = function() return {} end, on_start = function()\n"
                                     "sound.play('notice') sound.play('base:sound_cow_1') sound.play('base:sound_cow_1', { loop = true }) music.play('base:song_1')\n"
                                     "assert(music.song() == 'base:song_2') music.next() end })")});
    std::vector<std::string> pages;
    int skipped = 0;
    shown.ui->setSound([&](const std::string& name) { return pages.push_back(name), true; }, [] { return std::string("base:song_2"); }, [&] { skipped++; });
    shown.ui->open("horns:menu");
    shown.ui->pressStart("horns:menu");
    const Cues first = shown.ui->takeCues(), second = shown.ui->takeCues();
    expect(pages == std::vector<std::string>{"notice"} && skipped == 1, "the pages' sounds and the next song");
    expect(first.all.size() == 2 && first.song.text() == "base:song_1" && second.all.size() == 1 && second.all[0].lasts && second.last_number == 2, "each is told once, and what lasts always");
}

}  // namespace

int main() {
    startTest();
    std::vector<std::string> problems;
    addModLanguages({}, problems);  // langText() works in this thread
    testReading();
    testNotChanging();
    testDrawing();
    testPieces();
    testBroken();
    testGameMenu();
    testPlacedRows();
    testEvents();
    testOptions();
    testGuide();
    testBaseHud();
    testBaseMessages();
    testBaseFights();
    testBaseStates();
    measure();
    testWorldDrawing();
    testUiSounds();
    return finishTest("ui_test");
}
