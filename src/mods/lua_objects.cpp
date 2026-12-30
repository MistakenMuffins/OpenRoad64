#include "mods/lua_objects.hpp"

#include <algorithm>
#include <cmath>
#include <optional>
#include <utility>
#include <vector>

#include "assets/asset_names.hpp"
#include "assets/model_places.hpp"
#include "game/people/person.hpp"
#include "game/things/motion.hpp"
#include "game/things/moving_object.hpp"
#include "game/things/seats.hpp"
#include "game/things/taken_things.hpp"
#include "mods/lua_lights.hpp"
#include "mods/lua_pieces.hpp"
#include "mods/lua_motion.hpp"
#include "mods/lua_things.hpp"
#include "mods/lua_vehicles.hpp"

namespace {

constexpr std::size_t MOST_OBJECTS = 2000;       // at once
constexpr std::size_t MOST_ZONES = 500;          // of all scripts
constexpr float SMALLEST = 0.01f, LARGEST = 100;  // times the size of the model
constexpr int STEPS_PER_OBJECT = 1000;           // to add one: it takes memory outside of Lua too
constexpr int OBJECTS_PER_STEP = 10;             // looked through as fast as one of Lua's steps
constexpr int THINGS_PER_STEP = 20;
constexpr int STEPS_PER_THING = 100;             // for its table

// --- One object ---

const MovingObject& objectOf(ScriptState& state, std::uint64_t key, const Args& args) {
    const MovingObject* const object = raceFor(state, args.call()).objects.find(idOf<MovingObject>(key));
    if (object == nullptr) {
        fail("{}: this object is no longer in the race", args.call().text());
    }
    return *object;
}
MovingObject& objectToChange(ScriptState& state, std::uint64_t key, const Args& args) {
    World& world = raceToChange(state, args.call());
    objectOf(state, key, args);  // the error
    return *world.objects.find(idOf<MovingObject>(key));
}

template <typename Read>
int readObject(ScriptState& state, std::uint64_t key, const Args& args, const Read& read) {
    args.expectCount(0);
    return giveBack(args, read(objectOf(state, key, args)));
}

const TextId& modelOf(const ScriptState& state, const MovingObject& object) { return state.world->content.things->placed_models[static_cast<std::size_t>(object.kind)]; }
int objectModel(ScriptState& state, std::uint64_t key, const Args& args) {
    return readObject(state, key, args, [&](const MovingObject& object) { return modelOf(state, object).text(); });
}
int objectIsInRace(ScriptState& state, std::uint64_t key, const Args& args) {
    args.expectCount(0);
    return giveBack(args, raceFor(state, args.call()).objects.find(idOf<MovingObject>(key)) != nullptr);
}
int objectIsSolid(ScriptState& state, std::uint64_t key, const Args& args) {
    return readObject(state, key, args, [](const MovingObject& object) { return object.is_solid; });
}
int objectIsLoose(ScriptState& state, std::uint64_t key, const Args& args) {
    return readObject(state, key, args, [](const MovingObject& object) { return object.is_loose; });
}
int objectScale(ScriptState& state, std::uint64_t key, const Args& args) {
    return readObject(state, key, args, [](const MovingObject& object) { return object.scale; });
}
int objectGravity(ScriptState& state, std::uint64_t key, const Args& args) {
    return readObject(state, key, args, [](const MovingObject& object) { return object.gravity; });
}

int objectSetSolid(ScriptState& state, std::uint64_t key, const Args& args) {
    MovingObject& object = objectToChange(state, key, args);
    object.is_solid = toBool(args.call(), "true or false", args.only());
    return 0;
}
int objectSetLoose(ScriptState& state, std::uint64_t key, const Args& args) {
    MovingObject& object = objectToChange(state, key, args);
    object.is_loose = toBool(args.call(), "true or false", args.only());
    object.still_seconds = 0;
    return 0;
}
int objectSetGravity(ScriptState& state, std::uint64_t key, const Args& args) {
    MovingObject& object = objectToChange(state, key, args);
    const float gravity = args.number("a number");
    if (!(gravity >= -MOST_GRAVITY && gravity <= MOST_GRAVITY)) {
        fail("{} must be from {} to {}, got {}", args.call().text(), -MOST_GRAVITY, MOST_GRAVITY, gravity);
    }
    object.gravity = gravity;
    object.still_seconds = 0;
    return 0;
}
int objectSetScale(ScriptState& state, std::uint64_t key, const Args& args) {
    MovingObject& object = objectToChange(state, key, args);
    const float scale = args.number("a number");
    if (!(scale >= SMALLEST && scale <= LARGEST)) {
        fail("{} must be from {} to {}, got {}", args.call().text(), SMALLEST, LARGEST, scale);
    }
    object.scale = scale;
    object.still_seconds = 0;
    return 0;
}
// nil: the one that its model always plays.
int objectSetAnimation(ScriptState& state, std::uint64_t key, const Args& args) {
    constexpr float FASTEST = 100, LONGEST = 3600;  // seconds
    MovingObject& object = objectToChange(state, key, args);
    if (args.count() != 1) {
        args.expectCount(2);
    }
    const TextId animation = args[0].get_type() == sol::type::lua_nil ? TextId() : toId(args.call(), "an animation's ID or nil", args[0]);
    if (figureOfModel(modelOf(state, object)) && !animation.empty()) {
        expectFigureAnimation(args.call(), state.world->content, animation);
    }
    float start = 0, speed = 1;
    bool stays = false;
    if (args.count() == 2) {
        const Options options(args, 1, {"start", "speed", "stays"});
        start = options.number("start", 0, LONGEST, 0);
        speed = options.number("speed", 0, FASTEST, 1);
        stays = options.isOn("stays");
    }
    object.animation = animation;
    object.animation_step = state.world->step;
    object.animation_start = start;
    object.animation_speed = speed;
    object.animation_stays = stays;
    return 0;
}
// nil: the model's own pictures.
int objectSetSkin(ScriptState& state, std::uint64_t key, const Args& args) {
    MovingObject& object = objectToChange(state, key, args);
    const sol::object given = args.only();
    object.skin = given.get_type() == sol::type::lua_nil ? MovingObject::NO_SKIN : skinFromLua(args.call(), given);
    return 0;
}
int objectSkin(ScriptState& state, std::uint64_t key, const Args& args) {
    args.expectCount(0);
    const int skin = objectOf(state, key, args).skin;
    return skin == MovingObject::NO_SKIN ? giveBack(args, sol::lua_nil) : giveBack(args, skin + 1);
}
int objectSetLights(ScriptState& state, std::uint64_t key, const Args& args) { return setLights(args, objectToChange(state, key, args).lights); }
int objectHasLights(ScriptState& state, std::uint64_t key, const Args& args) {
    const World& world = raceFor(state, args.call());
    return giveLights(args, objectOf(state, key, args).lights.lit(switchedOn(world.road_lights.street_lamps, world.signals.on)));
}
int objectLights(ScriptState& state, std::uint64_t key, const Args& args) {
    args.expectCount(0);
    return giveBack(args, lightsForLua(state, lightsOf(*state.world, objectOf(state, key, args))));
}
int objectPieces(ScriptState& state, std::uint64_t key, const Args& args) {
    const MovingObject& object = objectOf(state, key, args);
    return givePieces(state, args, piecesOf(*state.world, object), modelOf(state, object), object.turn);
}
int objectSetHiddenPieces(ScriptState& state, std::uint64_t key, const Args& args) {
    MovingObject& object = objectToChange(state, key, args);
    hidePieces(args, piecesOf(*state.world, object).size(), object.hidden_pieces);
    return 0;
}
// Whether it stands where it was taken from again.
int objectPutBack(ScriptState& state, std::uint64_t key, const Args& args) {
    args.expectCount(0);
    objectToChange(state, key, args);
    return giveBack(args, putThingBack(*state.changeable, idOf<MovingObject>(key)));
}

constexpr ThingFunction OBJECT_FUNCTIONS[] = {
    {"position", readMotion<objectOf, givePosition<MovingObject>>},
    {"setPosition", changeMotion<objectToChange, changePosition<MovingObject>>},
    {"velocity", readMotion<objectOf, giveVelocity<MovingObject>>},
    {"setVelocity", changeMotion<objectToChange, changeVelocity<MovingObject>>},
    {"heading", readMotion<objectOf, giveHeading<MovingObject>>},
    {"setHeading", changeMotion<objectToChange, changeHeading<MovingObject>>},
    {"rotation", readMotion<objectOf, giveRotation<MovingObject>>},
    {"setRotation", changeMotion<objectToChange, changeRotation<MovingObject>>},
    {"spin", readMotion<objectOf, giveSpin<MovingObject>>},
    {"setSpin", changeMotion<objectToChange, changeSpin<MovingObject>>},
    {"model", objectModel},
    {"isInRace", objectIsInRace},
    {"isSolid", objectIsSolid},
    {"setSolid", objectSetSolid},
    {"isLoose", objectIsLoose},
    {"setLoose", objectSetLoose},
    {"gravity", objectGravity},
    {"setGravity", objectSetGravity},
    {"scale", objectScale},
    {"setScale", objectSetScale},
    {"setAnimation", objectSetAnimation},
    {"skin", objectSkin},
    {"setSkin", objectSetSkin},
    {"setLights", objectSetLights},
    {"hasLights", objectHasLights},
    {"lights", objectLights},
    {"pieces", objectPieces},
    {"setHiddenPieces", objectSetHiddenPieces},
    {"putBack", objectPutBack},
};

// --- race: objects ---

void countSearch(ScriptState& state, const World& world) { state.sandbox.useSteps(static_cast<int>(world.objects.size()) / OBJECTS_PER_STEP); }

void expectRoom(const World& world, const Args& args, std::size_t count = 1) {
    if (world.objects.size() + count > MOST_OBJECTS) {
        fail("{}: there are {} objects in the race already, and no more fit", args.call().text(), MOST_OBJECTS);
    }
}

// Its number in WorldMap::object_kinds.
int toKind(const World& world, const CallName& call, const sol::object& given) {
    const TextId wanted = toId(call, "a model's ID", given);
    const std::vector<TextId> none;
    const std::vector<TextId>& models = world.content.things ? world.content.things->placed_models : none;
    const auto found = std::ranges::find(models, wanted);
    if (found == models.end()) {
        fail("{}: there is no model '{}'", call.text(), wanted.text());
    }
    return static_cast<int>(found - models.begin());
}

int raceAddObject(ScriptState& state, const Args& args) {
    World& world = raceToChange(state, args.call());
    args.expectCount(1);
    const Options options(args, 0, {"model", "x", "y", "z", "heading", "scale", "solid", "loose", "skin", "pieces"});
    const int kind = toKind(world, options.placeOf("model"), options.get("model"));
    const Vec3f place = {options.number("x", -FARTHEST_PLACE, FARTHEST_PLACE), options.number("y", -FARTHEST_PLACE, FARTHEST_PLACE), options.number("z", -HIGHEST_PLACE, HIGHEST_PLACE, LOWEST_GROUND)};
    const float heading = toRadians(options.number("heading", -MOST_DEGREES, MOST_DEGREES, 0));
    const float scale = options.number("scale", SMALLEST, LARGEST, 1);
    const bool is_solid = !options.has("solid") || options.isOn("solid");
    const bool is_loose = options.isOn("loose");
    const int skin = options.has("skin") ? skinFromLua(options.placeOf("skin"), options.get("skin")) : MovingObject::NO_SKIN;
    PieceMask only_pieces = 0;
    if (options.has("pieces")) {
        MovingObject whole;
        whole.kind = kind;
        only_pieces = piecesFromLua(options.placeOf("pieces"), options.get("pieces"), piecesOf(world, whole).size());
        if (only_pieces == 0) {
            fail("{} needs one or more", options.placeOf("pieces").text());
        }
    }
    expectRoom(world, args);
    state.sandbox.useSteps(STEPS_PER_OBJECT);
    const ObjectId id = addObject(world, kind, place, heading);
    MovingObject& object = *world.objects.find(id);
    object.scale = scale;
    object.is_solid = is_solid;
    object.is_loose = is_loose;
    object.skin = skin;
    object.needs_ground = !options.has("z");
    if (only_pieces != 0) {
        showOnly(world, object, only_pieces);
    }
    return giveBack(args, objectForLua(state, id));
}

int raceRemoveObject(ScriptState& state, const Args& args) {
    World& world = raceToChange(state, args.call());
    const sol::object given = args.only();
    const std::uint64_t key = thingFromLua(state.objects, given);
    if (key == 0) {
        fail("{} needs an object, got {}", args.call().text(), describe(given));
    }
    objectOf(state, key, args);
    removeObject(world, idOf<MovingObject>(key));
    return 0;
}

int raceObjects(ScriptState& state, const Args& args) {
    args.expectCount(0);
    const World& world = raceFor(state, args.call());
    countSearch(state, world);
    sol::table list = state.sandbox.lua().create_table(static_cast<int>(world.objects.size()));
    int number = 0;
    for (const auto [id, object] : world.objects) {
        list.raw_set(++number, objectForLua(state, id));
    }
    return giveBack(args, list);
}

// Whatever is so near to the place, the nearest first.
template <typename Found>
struct Near {
    float dist_sq;
    Found found;
};

int raceObjectsNear(ScriptState& state, const Args& args) {
    const World& world = raceFor(state, args.call());
    args.expectCount(2);
    const Vec3f middle = placeOf(world, aimFromLua(state, args.call(), args[0]));
    const float metres = toMetres(args.call(), args[1]);
    const ObjectId self = idOf<MovingObject>(thingFromLua(state.objects, args[0]));
    countSearch(state, world);
    std::vector<Near<ObjectId>> found;
    for (const auto [id, object] : world.objects) {
        const float dist_sq = RR_vec3DistanceSq(object.pos, middle);
        if (dist_sq <= metres * metres && !(id == self)) {
            found.push_back({dist_sq, id});
        }
    }
    std::ranges::stable_sort(found, {}, &Near<ObjectId>::dist_sq);
    sol::table list = state.sandbox.lua().create_table(static_cast<int>(found.size()));
    for (std::size_t i = 0; i < found.size(); i++) {
        list.raw_set(static_cast<int>(i) + 1, objectForLua(state, found[i].found));
    }
    return giveBack(args, list);
}

// --- race: what stands beside the roads ---

std::size_t thingCount(const World& world) { return world.content.things ? world.content.things->standing.size() + world.placed_objects.size() : 0; }

sol::table thingForLua(ScriptState& state, std::uint32_t number, const TextId& model, const Vec3f& place, const Quat& rotation) {
    const Vec3f ahead = RR_quatRotate(rotation, {1, 0, 0});
    const float heading = std::atan2(ahead.y, ahead.x) * 180 / PI;
    state.sandbox.useSteps(STEPS_PER_THING);
    return state.sandbox.lua().create_table_with("number", number, "model", model.text(), "x", place.x, "y", place.y, "z", place.z, "heading", heading < 0 ? heading + 360 : heading);
}

// Calls `use` for each that is still there with its number, model, place and rotation: first the world's, then the race's own.
template <typename Use>
void forEachThing(ScriptState& state, const World& world, const Use& use) {
    state.sandbox.useSteps(static_cast<int>(thingCount(world)) / THINGS_PER_STEP);
    if (!world.content.things) {
        return;
    }
    std::uint32_t number = 0;
    for (const StandingThing& thing : world.content.things->standing) {
        if (!std::ranges::binary_search(world.taken_things, number)) {
            use(number, thing.model, thing.position, thing.rotation);
        }
        number++;
    }
    for (const PlacedObject& object : world.placed_objects) {
        use(number++, world.content.things->placed_models[static_cast<std::size_t>(object.kind)], object.position, object.rotation);
    }
}

// All with that model, each with the number that race.setSignal, race.setThingLights and race.takeThing know it by.
int raceThings(ScriptState& state, const Args& args) {
    const World& world = raceFor(state, args.call());
    const TextId wanted = args.id("a model's ID");
    sol::table list = state.sandbox.lua().create_table();
    forEachThing(state, world, [&](std::uint32_t number, const TextId& model, const Vec3f& place, const Quat& rotation) {
        if (model == wanted) {
            list.add(thingForLua(state, number, model, place, rotation));
        }
    });
    return giveBack(args, list);
}

int raceThingsNear(ScriptState& state, const Args& args) {
    const World& world = raceFor(state, args.call());
    args.expectCount(2);
    const Vec3f middle = placeOf(world, aimFromLua(state, args.call(), args[0]));
    const float metres = toMetres(args.call(), args[1]);
    std::vector<Near<sol::table>> found;
    forEachThing(state, world, [&](std::uint32_t number, const TextId& model, const Vec3f& place, const Quat& rotation) {
        if (const float dist_sq = RR_vec3DistanceSq(place, middle); dist_sq <= metres * metres) {
            found.push_back({dist_sq, thingForLua(state, number, model, place, rotation)});
        }
    });
    std::ranges::stable_sort(found, {}, &Near<sol::table>::dist_sq);
    sol::table list = state.sandbox.lua().create_table(static_cast<int>(found.size()));
    for (std::size_t i = 0; i < found.size(); i++) {
        list.raw_set(static_cast<int>(i) + 1, found[i].found);
    }
    return giveBack(args, list);
}

int raceLightsOfThing(ScriptState& state, const Args& args) {
    const World& world = raceFor(state, args.call());
    const std::uint32_t number = toThing(args.call(), world, args.only());
    if (std::ranges::binary_search(world.taken_things, number)) {
        return giveBack(args, lightsForLua(state, {}));  // it is an object now
    }
    return giveBack(args, lightsForLua(state, lightsOf(world, number, roadThing(world, number))));
}

// Of everything in the race, the nearest first, each with what it is on.
int raceLightsNear(ScriptState& state, const Args& args) {
    const World& world = raceFor(state, args.call());
    args.expectCount(2);
    const Vec3f middle = placeOf(world, aimFromLua(state, args.call(), args[0]));
    const float metres = toMetres(args.call(), args[1]);
    std::vector<Near<sol::table>> found;
    const auto addThose = [&](std::span<const PlacedLight> lights, const char* what, const auto& makeOwner) {
        std::optional<sol::object> owner;
        for (const PlacedLight& light : lights) {
            const float dist_sq = RR_vec3DistanceSq(light.place, middle);
            if (dist_sq > metres * metres) {
                continue;
            }
            if (!owner) {
                owner = makeOwner();
            }
            sol::table table = lightForLua(state, light);
            table["distance"] = std::sqrt(dist_sq);
            table[what] = *owner;
            found.push_back({dist_sq, std::move(table)});
        }
    };
    const float farthest = farthestLight(world.content);
    const auto isNear = [&](const Vec3f& place, float scale) { return RR_vec3DistanceSq(place, middle) <= (metres + farthest * scale) * (metres + farthest * scale); };
    for (const auto [id, rider] : world.riders) {
        addThose(lightsOf(world, rider), "rider", [&, id = id] { return riderForLua(state, id); });
    }
    for (const auto [id, vehicle] : world.vehicles) {
        addThose(lightsOf(world, vehicle), "vehicle", [&, id = id] { return vehicleForLua(state, id); });
    }
    countSearch(state, world);
    for (const auto [id, object] : world.objects) {
        if (isNear(object.pos, object.scale)) {
            addThose(lightsOf(world, object), "object", [&, id = id] { return objectForLua(state, id); });
        }
    }
    forEachThing(state, world, [&](std::uint32_t number, const TextId& model, const Vec3f& place, const Quat& rotation) {
        const RoadThing thing = roadThing(world, number);
        if (isNear(place, std::max({thing.scale.x, thing.scale.y, thing.scale.z}))) {
            addThose(lightsOf(world, number, thing), "thing", [&]() -> sol::object { return thingForLua(state, number, model, place, rotation); });
        }
    });
    std::ranges::stable_sort(found, {}, &Near<sol::table>::dist_sq);
    sol::table list = state.sandbox.lua().create_table(static_cast<int>(found.size()));
    for (std::size_t i = 0; i < found.size(); i++) {
        list.raw_set(static_cast<int>(i) + 1, found[i].found);
    }
    return giveBack(args, list);
}

// nil if it can't be taken, or somebody has before.
int raceTakeThing(ScriptState& state, const Args& args) {
    World& world = raceToChange(state, args.call());
    const std::uint32_t number = toThing(args.call(), world, args.only());
    if (number >= world.content.things->standing.size()) {
        return giveBack(args, sol::lua_nil);  // a sign of the race
    }
    expectRoom(world, args);
    state.sandbox.useSteps(STEPS_PER_OBJECT);
    return giveBack(args, objectForLua(state, takeThing(world, number)));
}

// --- race: zones ---

int raceAddZone(ScriptState& state, const Args& args) {
    constexpr float SMALLEST_ZONE = 0.5f, LARGEST_ZONE = 1000;  // metres, as in a world.json
    World& world = raceToChange(state, args.call());
    args.expectCount(1);
    const Options options(args, 0, {"name", "x", "y", "z", "radius", "height"});
    Zone zone;
    zone.id = toId(options.placeOf("name"), "a name such as 'my_mod:crossing'", options.get("name"));
    zone.position = {options.number("x", -FARTHEST_PLACE, FARTHEST_PLACE), options.number("y", -FARTHEST_PLACE, FARTHEST_PLACE), options.number("z", -HIGHEST_PLACE, HIGHEST_PLACE)};
    zone.radius = options.number("radius", SMALLEST_ZONE, LARGEST_ZONE);
    zone.height = options.number("height", SMALLEST_ZONE, LARGEST_ZONE);
    ScriptZones& zones = world.script_zones;
    if (zones.all.size() >= MOST_ZONES) {
        fail("{}: there are {} zones of scripts already, and no more fit", args.call().text(), MOST_ZONES);
    }
    state.sandbox.useSteps(STEPS_PER_OBJECT);
    zones.all.push_back({zones.last_number++, zone});
    return 0;
}
// Whether there was one. Those of a world.json stay.
int raceRemoveZone(ScriptState& state, const Args& args) {
    World& world = raceToChange(state, args.call());
    const TextId name = args.id("a zone's name");
    return giveBack(args, std::erase_if(world.script_zones.all, [&](const ScriptZones::Entry& entry) { return entry.zone.id == name; }) > 0);
}

int eventsOnObjectHit(ScriptState& state, const Args& args) { return addHandler(state, args, RaceEvent::OBJECT_HIT); }

constexpr GameFunction GAME_FUNCTIONS[] = {
    {"race", "addObject", raceAddObject},
    {"race", "removeObject", raceRemoveObject},
    {"race", "objects", raceObjects},
    {"race", "objectsNear", raceObjectsNear},
    {"race", "things", raceThings},
    {"race", "thingsNear", raceThingsNear},
    {"race", "takeThing", raceTakeThing},
    {"race", "lightsNear", raceLightsNear},
    {"race", "lightsOfThing", raceLightsOfThing},
    {"race", "addZone", raceAddZone},
    {"race", "removeZone", raceRemoveZone},
    {"events", "onObjectHit", eventsOnObjectHit},
};

// --- Riders ---

int riderFall(World&, Rider& rider, const Args& args) {
    args.expectCount(0);
    fallOff(rider);
    return 0;
}

// Their body and their bike as objects. Nothing if that isn't possible now.
int riderLeaveBike(ScriptState& state, World& world, Rider& rider, const Args& args) {
    args.expectCount(0);
    expectRoom(world, args, 2);
    const bool is_cruiser = rider.body.seat == SeatKind::CRUISER;
    const ModelNumber body = rider.figure.is_woman ? (is_cruiser ? MODEL_RIDER_CRUISER_WOMAN : MODEL_RIDER_SPORT_WOMAN) : (is_cruiser ? MODEL_RIDER_CRUISER_MAN : MODEL_RIDER_SPORT_MAN);
    const BikeKind* const kind = world.content.bikes.find(rider.bike);
    const TextId& bike = kind != nullptr && !kind->looks_like.empty() ? kind->looks_like : rider.bike;
    const std::optional<TextId> bike_model = modelOfBike(bike);
    const std::vector<TextId> none;
    const std::vector<TextId>& models = world.content.things ? world.content.things->placed_models : none;
    const auto numberOf = [&](const TextId& id) { return static_cast<int>(std::ranges::find(models, id) - models.begin()); };
    const int body_kind = numberOf(baseId(body)), bike_kind = bike_model ? numberOf(*bike_model) : static_cast<int>(models.size());
    if (body_kind == static_cast<int>(models.size()) || bike_kind == static_cast<int>(models.size())) {
        fail("{}: there is no model of this rider or bike", args.call().text());
    }
    state.sandbox.useSteps(2 * STEPS_PER_OBJECT);
    const std::optional<OffBike> off = leaveBike(world, rider, body_kind, bike_kind);
    if (!off) {
        return giveBack(args, sol::lua_nil);
    }
    giveBack(args, objectForLua(state, off->body));
    giveBack(args, objectForLua(state, off->bike));
    return 2;
}
int riderSkin(const World&, const Rider& rider, const Args& args) {
    args.expectCount(0);
    return giveBack(args, rider.figure.skin + 1);
}

constexpr RiderFunction MOTION_RIDER_FUNCTIONS[] = {
    {"leaveBike", nullptr, nullptr, nullptr, false, riderLeaveBike},
    {"skin", riderSkin},
    {"setPosition", nullptr, changePosition<Rider>},
    {"velocity", giveVelocity<Rider>},
    {"setVelocity", nullptr, changeVelocity<Rider>},
    {"heading", giveHeading<Rider>},
    {"setHeading", nullptr, changeHeading<Rider>},
    {"spin", giveSpin<Rider>},
    {"setSpin", nullptr, changeSpin<Rider>},
    {"fall", nullptr, riderFall},
};

}  // namespace

int skinFromLua(const CallName& call, const sol::object& given) {
    constexpr int COUNT = FIRST_PERSON_SKIN + PERSON_SKIN_COUNT;
    const float skin = toFloat(call, "a number", given);
    if (!(skin >= 1 && skin <= COUNT) || skin != std::floor(skin)) {
        fail("{} must be a whole number from 1 to {}, got {}", call.text(), COUNT, describe(given));
    }
    return static_cast<int>(skin) - 1;
}

void expectFigureAnimation(const CallName& call, const Content& content, const TextId& animation) {
    if (content.gestures.kinds.find(animation) == nullptr && !figureOf(animation)) {
        fail("{}: riders and people have no animation '{}'. Your own ones need content.addAnimation", call.text(), animation.text());
    }
}

std::span<const GameFunction> objectFunctions() { return GAME_FUNCTIONS; }
std::span<const RiderFunction> motionRiderFunctions() { return MOTION_RIDER_FUNCTIONS; }

sol::object objectForLua(ScriptState& state, ObjectId id) {
    return id ? thingForLua(state, state.objects, "object", keyOf(id), OBJECT_FUNCTIONS) : sol::make_object(state.sandbox.lua(), sol::lua_nil);
}

sol::table objectHitForLua(ScriptState& state, const ObjectHit& hit) {
    return state.sandbox.lua().create_table_with("object", objectForLua(state, hit.object), "rider", riderForLua(state, hit.rider), "vehicle", vehicleForLua(state, hit.vehicle), "strength",
                                                 hit.strength, "x", hit.place.x, "y", hit.place.y, "z", hit.place.z);
}

std::uint32_t toThing(const CallName& call, const World& world, const sol::object& given) {
    const sol::object number = given.get_type() == sol::type::table ? given.as<sol::table>().raw_get<sol::object>("number") : given;
    if (given.get_type() != sol::type::table || number.get_type() != sol::type::number) {
        fail("{} needs a thing from race.things, got {}", call.text(), describe(given));
    }
    const double value = number.as<double>();
    if (!(value >= 0 && value < static_cast<double>(thingCount(world)))) {
        fail("{}: there is no thing with the number {}", call.text(), value);
    }
    return static_cast<std::uint32_t>(value);
}
