// What ui.lua draws into the world: world.addDrawing, draw.sprite and the like, the camera, and particles. See world_draw_list.hpp.
#include <algorithm>
#include <cmath>
#include <numbers>

#include "mods/lua_things.hpp"
#include "mods/ui_api.hpp"

namespace {

constexpr std::size_t MOST_DRAWN = 20'000;     // things in one view by one function
constexpr std::size_t MOST_PARTICLES = 20'000;  // that wait for the next picture; as many as fly at the same time
constexpr float FARTHEST = 1e5f;               // metres
constexpr float LARGEST = 1000;                // metres, of a picture or the width of a line
constexpr float SMALLEST = 0.001f;
constexpr float RADIANS = std::numbers::pi_v<float> / 180;

UiState& uiOf(ScriptState& state) { return static_cast<UiState&>(state); }

void expectWorldDrawing(const UiState& state, const CallName& call) {
    if (state.world_drawing == nullptr) {
        fail("{} only works in a function given to world.addDrawing", call.text());
    }
}

// Where the next one goes, `count` of them.
WorldDrawList& listFor(const UiState& state, const CallName& call, std::size_t count = 1) {
    expectWorldDrawing(state, call);
    if (state.things_drawn + count > MOST_DRAWN) {
        fail("{}: more than {} things in one picture", call.text(), MOST_DRAWN);
    }
    state.things_drawn += count;
    return *state.world_drawing;
}

float toWithin(const CallName& call, const char* what, const sol::object& value, float least, float most) {
    const float number = toFloat(call, what, value);
    if (!(number >= least && number <= most)) {
        fail("{} needs {} from {} to {}, got {}", call.text(), what, least, most, number);
    }
    return number;
}

float metresAt(const Args& args, int number, const char* what) { return toWithin(args.call(), what, args[number], -FARTHEST, FARTHEST); }
Vec3f placeAt(const Args& args, int number) {
    return {metresAt(args, number, "a number for x"), metresAt(args, number + 1, "a number for y"), metresAt(args, number + 2, "a number for z")};
}

void expectOptionsAfter(const Args& args, int needed) {
    if (args.count() != needed && args.count() != needed + 1) {
        fail("{} takes {} to {} values, got {}", args.call().text(), needed, needed + 1, args.count());
    }
}

DrawColor readColor(const Options& options, const char* name, const DrawColor& usual) {
    return options.has(name) ? toColor(options.placeOf(name), options.get(name)) : usual;
}

float readAngle(const Options& options, const char* name) { return options.number(name, -MOST_DEGREES, MOST_DEGREES, 0) * RADIANS; }

WorldLook readLook(const Options& options) {
    return {readColor(options, "color", {}), options.isOn("ignore_lighting"), !options.has("fog") || options.isOn("fog")};
}

// --- draw ---

int drawSprite(ScriptState& state, const Args& args) {
    expectOptionsAfter(args, 4);
    UiState& ui = uiOf(state);
    std::vector<WorldSprite>& sprites = listFor(ui, args.call()).sprites;
    WorldSprite sprite;
    sprite.picture = toId(args.call(), "a picture's ID", args[0]);
    sprite.place = placeAt(args, 1);
    const DrawKnowledge::Size size = sizeOf(ui, args.call(), sprite.picture);
    const float shape = size.height / std::max(size.width, 1.0f);
    sprite.height = shape;
    if (args.count() == 5) {
        const Options options(args, 4, {"width", "height", "turn", "color", "ignore_lighting", "fog"});
        sprite.width = options.number("width", 0, LARGEST, 1);
        sprite.height = options.number("height", 0, LARGEST, sprite.width * shape);
        sprite.turn = readAngle(options, "turn");
        sprite.look = readLook(options);
    }
    sprites.push_back(std::move(sprite));
    return 0;
}

int drawModel(ScriptState& state, const Args& args) {
    constexpr float LEAST_SCALE = 0.01f, MOST_SCALE = 100;  // as those of race.addObject
    expectOptionsAfter(args, 4);
    UiState& ui = uiOf(state);
    std::vector<WorldModel3d>& models = listFor(ui, args.call()).models;
    WorldModel3d model;
    model.model = toId(args.call(), "a model's ID", args[0]);
    if (!ui.knowledge->hasModel(model.model)) {
        fail("{}: there is no model '{}'", args.call().text(), model.model.text());
    }
    model.place = placeAt(args, 1);
    if (args.count() == 5) {
        const Options options(args, 4, {"heading", "pitch", "roll", "scale", "color", "ignore_lighting"});
        model.rotation = RR_eulerToQuat({readAngle(options, "roll"), -readAngle(options, "pitch"), readAngle(options, "heading")});
        model.scale = options.number("scale", LEAST_SCALE, MOST_SCALE, 1);
        model.color = readColor(options, "color", {});
        model.ignores_light = options.isOn("ignore_lighting");
    }
    models.push_back(std::move(model));
    return 0;
}

int drawLine(ScriptState& state, const Args& args) {
    expectOptionsAfter(args, 6);
    std::vector<WorldLine>& lines = listFor(uiOf(state), args.call()).lines;
    WorldLine line = {placeAt(args, 0), placeAt(args, 3), 0.05f, {}};
    if (args.count() == 7) {
        const Options options(args, 6, {"width", "color", "ignore_lighting", "fog"});
        line.width = options.number("width", SMALLEST, LARGEST, line.width);
        line.look = readLook(options);
    }
    lines.push_back(line);
    return 0;
}

WorldCorner toCorner(const CallName& call, const sol::object& given, const DrawColor& color) {
    if (given.get_type() != sol::type::table) {
        fail("{} needs corners such as {{ 10, 20, 1 }}, got {}", call.text(), describe(given));
    }
    const sol::table table = given.as<sol::table>();
    const auto metres = [&](int number) { return toWithin(call, "corners such as { x, y, z }, each", table.raw_get<sol::object>(number), -FARTHEST, FARTHEST); };
    const auto inPicture = [&](const char* name) {
        const sol::object value = table.raw_get<sol::object>(name);
        return value.get_type() == sol::type::lua_nil ? 0 : toWithin(call, name, value, -LARGEST, LARGEST);
    };
    WorldCorner corner = {{metres(1), metres(2), metres(3)}, inPicture("u"), inPicture("v"), color};
    if (const sol::object own = table.raw_get<sol::object>("color"); own.get_type() != sol::type::lua_nil) {
        corner.color = toColor(call, own);
    }
    return corner;
}

// --- The camera ---

int drawCamera(ScriptState& state, const Args& args) {
    args.expectCount(0);
    expectWorldDrawing(uiOf(state), args.call());
    const WorldEye& eye = *uiOf(state).eye;
    for (const float number : {eye.eye.x, eye.eye.y, eye.eye.z, eye.target.x, eye.target.y, eye.target.z}) {
        giveBack(args, number);
    }
    return 6;
}

int drawSetCamera(ScriptState& state, const Args& args) {
    constexpr float NEAREST = 0.01f;  // metres: else it looks nowhere
    args.expectCount(6);
    expectWorldDrawing(uiOf(state), args.call());
    const WorldEye wanted = {placeAt(args, 0), placeAt(args, 3)};
    if (RR_vec3Distance(wanted.eye, wanted.target) < NEAREST) {
        fail("{}: the place it looks at must be another than its own", args.call().text());
    }
    *uiOf(state).eye = wanted;
    return 0;
}

int drawPlaceOf(ScriptState& state, const Args& args) {
    const sol::object given = args.only();
    UiState& ui = uiOf(state);
    expectWorldDrawing(ui, args.call());
    std::optional<Vec3f> place;
    if (const std::uint64_t object = thingFromLua(state.objects, given)) {
        place = ui.places->object(idOf<MovingObject>(object));
    } else {
        const Aim aim = aimFromLua(state, args.call(), given);
        place = aim.kind == AimKind::RIDER    ? ui.places->rider(aim.rider)
                : aim.kind == AimKind::PERSON ? ui.places->person(aim.person)
                : aim.kind == AimKind::VEHICLE ? ui.places->vehicle(aim.vehicle)
                                               : std::optional(aim.place);
    }
    if (!place) {
        return giveBack(args, sol::lua_nil);
    }
    giveBack(args, place->x);
    giveBack(args, place->y);
    giveBack(args, place->z);
    return 3;
}

// --- world ---

int worldAddDrawing(ScriptState& state, const Args& args) {
    expectSetUp(state, args.call());
    expectOptionsAfter(args, 2);
    UiState& ui = uiOf(state);
    HudPiece piece;
    piece.id = newId(state, args);
    if (std::ranges::find(ui.world_pieces, piece.id, &HudPiece::id) != ui.world_pieces.end()) {
        fail("{}: '{}' is there already", args.call().text(), piece.id);
    }
    expectFunction(args.call(), args[1]);
    piece.mod = state.mod;
    piece.function = args[1];
    if (args.count() == 3) {
        const Options options(args, 2, {"order"});
        piece.order = options.has("order") ? toFloat(options.placeOf("order"), "a number", options.get("order")) : 0;
    }
    ui.world_pieces.push_back(std::move(piece));
    std::ranges::stable_sort(ui.world_pieces, {}, &HudPiece::order);
    return 0;
}

int worldRemoveDrawing(ScriptState& state, const Args& args) {
    expectSetUp(state, args.call());
    const std::string id = toText(args.call(), "the ID of a drawing", args.only());
    if (std::erase_if(uiOf(state).world_pieces, [&](const HudPiece& piece) { return piece.id == id; }) == 0) {
        fail("{}: there is no '{}'; if it is another mod's, name that mod in \"needs\"", args.call().text(), id);
    }
    return 0;
}

// --- particles ---

int particlesAdd(ScriptState& state, const Args& args) {
    constexpr float FASTEST = 1000, LONGEST = 60;  // metres a second, and that each second; seconds. As in the files of effects
    UiState& ui = uiOf(state);
    raceFor(state, args.call());
    args.expectCount(1);
    const Options options(args, 0, {"x", "y", "z", "velocity", "picture", "life", "size", "end_size", "color", "end_color", "gravity", "drag", "bounce", "turn", "spin", "ignore_lighting"});
    if (ui.particles.size() >= MOST_PARTICLES) {
        fail("{}: more than {} in one picture", args.call().text(), MOST_PARTICLES);
    }
    NewParticle particle;
    const auto metres = [&](const char* name) { return toWithin(options.placeOf(name), "a number", options.get(name), -FARTHEST, FARTHEST); };
    particle.place = {metres("x"), metres("y"), metres("z")};
    if (options.has("velocity")) {
        const Options velocity(options.placeOf("velocity"), options.get("velocity"), {"x", "y", "z"});
        particle.velocity = {velocity.number("x", -FASTEST, FASTEST, 0), velocity.number("y", -FASTEST, FASTEST, 0), velocity.number("z", -FASTEST, FASTEST, 0)};
    }
    if (options.has("picture")) {
        particle.picture = toId(options.placeOf("picture"), "a picture's ID", options.get("picture"));
        sizeOf(ui, options.placeOf("picture"), particle.picture);
    }
    particle.life = options.number("life", 0.01f, LONGEST, particle.life);
    particle.size = options.number("size", 0, LARGEST, particle.size);
    particle.end_size = options.number("end_size", 0, LARGEST, particle.size);
    particle.color = readColor(options, "color", {});
    particle.end_color = readColor(options, "end_color", particle.color);
    particle.gravity = options.number("gravity", -FASTEST, FASTEST, 0);
    particle.drag = options.number("drag", 0, 1, 0);
    particle.turn = readAngle(options, "turn");
    particle.spin = readAngle(options, "spin");
    if (options.has("bounce")) {
        particle.bounce = options.number("bounce", 0, 1);
    }
    particle.ignores_light = options.isOn("ignore_lighting");
    ui.particles.push_back(std::move(particle));
    return 0;
}

constexpr GameFunction WORLD_FUNCTIONS[] = {
    {"draw", "sprite", drawSprite},
    {"draw", "model", drawModel},
    {"draw", "line", drawLine},
    {"draw", "camera", drawCamera},
    {"draw", "setCamera", drawSetCamera},
    {"draw", "placeOf", drawPlaceOf},
    {"world", "addDrawing", worldAddDrawing},
    {"world", "removeDrawing", worldRemoveDrawing},
    {"particles", "add", particlesAdd},
};

}  // namespace

std::span<const GameFunction> worldDrawingFunctions() { return WORLD_FUNCTIONS; }

int drawWorldTriangles(UiState& state, const Args& args) {
    expectOptionsAfter(args, 1);
    if (args[0].get_type() != sol::type::table) {
        fail("{} needs a list of corners, got {}", args.call().text(), describe(args[0]));
    }
    WorldTriangles drawn;
    DrawColor color;
    if (args.count() == 2) {
        const Options options(args, 1, {"color", "picture", "ignore_lighting", "fog"});
        const WorldLook look = readLook(options);
        color = look.color;
        drawn.ignores_light = look.ignores_light;
        drawn.in_fog = look.in_fog;
        if (options.has("picture")) {
            drawn.picture = toId(options.placeOf("picture"), "a picture's ID", options.get("picture"));
            sizeOf(state, args.call(), *drawn.picture);
        }
    }
    const sol::table corners = args[0].as<sol::table>();
    const std::size_t count = corners.size();
    if (count % 3 != 0) {
        fail("{} needs three corners for each triangle, got {}", args.call().text(), count);
    }
    std::vector<WorldTriangles>& triangles = listFor(state, args.call(), std::max<std::size_t>(count / 3, 1)).triangles;
    state.sandbox.useSteps(static_cast<std::int64_t>(count));
    for (std::size_t i = 1; i <= count; i++) {
        drawn.corners.push_back(toCorner(args.call(), corners.raw_get<sol::object>(i), color));
    }
    triangles.push_back(std::move(drawn));
    return 0;
}
