#include "mods/lua_people.hpp"

#include <algorithm>
#include <cmath>
#include <optional>
#include <utility>
#include <vector>

#include "game/core/angles.hpp"
#include "game/people/people.hpp"
#include "game/people/spawn.hpp"
#include "game/race/road_place.hpp"
#include "game/riders/cpu_attack.hpp"
#include "game/riders/orders.hpp"
#include "mods/lua_things.hpp"

namespace {

constexpr int PEOPLE_PER_STEP = 10;     // looked through as fast as one of Lua's steps
constexpr int STEPS_PER_PERSON = 1000;  // to add one: it takes memory outside of Lua too
constexpr float FARTHEST_FROM_ROAD = 100;  // metres: further away nobody is beside it

// Null if the track has none.
const TrackPath* pathOf(const World& world) {
    const TrackKind* const track = world.content.tracks.find(world.track);
    return track != nullptr && track->path != nullptr && track->path->nodeCount() >= 3 ? track->path.get() : nullptr;
}

float readNumber(const Options& options, const char* name, float least, float most, float usual) {
    if (!options.has(name)) {
        return usual;
    }
    const float number = toFloat(options.placeOf(name), "a number", options.get(name));
    if (!(number >= least && number <= most)) {
        fail("{} must be from {} to {}, got {}", options.placeOf(name).text(), least, most, number);
    }
    return number;
}
bool readSwitch(const Options& options, const char* name) { return options.has(name) && toBool(options.placeOf(name), "true or false", options.get(name)); }

// Degrees as in race.things: 0 is along x, and it grows to the left.
float toRadians(float degrees) { return degrees * PI / 180; }
constexpr float MOST_DEGREES = 3600;

void expectAtMost(const Args& args, int most) {
    if (args.count() > most) {
        args.expectCount(most);
    }
}

// --- Somebody at the road ---

const Person& personOf(const ScriptState& state, std::uint64_t key, const Args& args) {
    const Person* const person = raceFor(state, args.call()).people.find(idOf<Person>(key));
    if (person == nullptr) {
        fail("{}: this person is no longer in the race", args.call().text());
    }
    return *person;
}
Person& personToChange(ScriptState& state, std::uint64_t key, const Args& args) {
    World& world = raceToChange(state, args.call());
    personOf(state, key, args);  // the error
    return *world.people.find(idOf<Person>(key));
}

int personPosition(ScriptState& state, std::uint64_t key, const Args& args) {
    args.expectCount(0);
    const Vec3f& place = personOf(state, key, args).body.pos;
    giveBack(args, place.x);
    giveBack(args, place.y);
    giveBack(args, place.z);
    return 3;
}
int personSpeed(ScriptState& state, std::uint64_t key, const Args& args) {
    args.expectCount(0);
    return giveBack(args, RR_vec3Length(personOf(state, key, args).body.vel));
}
int personState(ScriptState& state, std::uint64_t key, const Args& args) {
    args.expectCount(0);
    return giveBack(args, enumToText(personOf(state, key, args).state));
}
int personIsUpright(ScriptState& state, std::uint64_t key, const Args& args) {
    args.expectCount(0);
    return giveBack(args, personOf(state, key, args).isUpright());
}
int personHealth(ScriptState& state, std::uint64_t key, const Args& args) {
    args.expectCount(0);
    return giveNumber(args, personOf(state, key, args).health);
}
int personLook(ScriptState& state, std::uint64_t key, const Args& args) {
    args.expectCount(0);
    return giveBack(args, personOf(state, key, args).skin - FIRST_PERSON_SKIN + 1);
}
// How far along the track, and how far to the right of the road's middle.
int personDistance(ScriptState& state, std::uint64_t key, const Args& args) {
    args.expectCount(0);
    const Vec2f pos = RR_vec3ToVec2(personOf(state, key, args).body.pos);
    const TrackPath* const path = pathOf(*state.world);
    if (path != nullptr) {
        state.sandbox.useSteps(path->nodeCount() / 2);
    }
    const std::optional<RoadPlace> place = path != nullptr ? findRoadPlace(*path, pos) : std::nullopt;
    if (!place || std::fabs(place->offset) > FARTHEST_FROM_ROAD) {
        return giveBack(args, sol::lua_nil);
    }
    giveBack(args, place->dist);
    giveBack(args, place->offset);
    return 2;
}
int personIsInRace(ScriptState& state, std::uint64_t key, const Args& args) {
    args.expectCount(0);
    return giveBack(args, raceFor(state, args.call()).people.find(idOf<Person>(key)) != nullptr);
}

int toSkin(const CallName& call, const sol::object& given) {
    const float look = toFloat(call, "a number", given);
    if (!(look >= 1 && look <= PERSON_SKIN_COUNT) || look != std::floor(look)) {
        fail("{} must be a whole number from 1 to {}, got {}", call.text(), PERSON_SKIN_COUNT, describe(given));
    }
    return FIRST_PERSON_SKIN + static_cast<int>(look) - 1;
}
int personSetLook(ScriptState& state, std::uint64_t key, const Args& args) {
    Person& person = personToChange(state, key, args);
    person.skin = toSkin(args.call(), args.only());
    return 0;
}
int personWalk(ScriptState& state, std::uint64_t key, const Args& args) {
    Person& person = personToChange(state, key, args);
    float heading = person.body.euler.z;
    bool runs = false;
    expectAtMost(args, 1);
    if (args.count() == 1) {
        const Options options(args, 0, {"heading", "runs"});
        heading = options.has("heading") ? toRadians(readNumber(options, "heading", -MOST_DEGREES, MOST_DEGREES, 0)) : heading;
        runs = readSwitch(options, "runs");
    }
    sendWalking(person, runs ? WalkKind::RUN : WalkKind::WALK, heading);
    return 0;
}
constexpr float LONGEST_STAND = 1e6f;  // seconds
int personStand(ScriptState& state, std::uint64_t key, const Args& args) {
    Person& person = personToChange(state, key, args);
    expectAtMost(args, 1);
    const float seconds = args.count() == 1 ? toFloat(args.call(), "a number of seconds", args[0]) : LONGEST_STAND;
    if (!(seconds >= 0 && seconds <= LONGEST_STAND)) {
        fail("{} must be from 0 to {} seconds", args.call().text(), LONGEST_STAND);
    }
    letStand(person, seconds);
    return 0;
}
int personKnockDown(ScriptState& state, std::uint64_t key, const Args& args) {
    constexpr float A_LITTLE = 3;  // metres a second, the way they look
    constexpr float FASTEST = 100;
    Person& person = personToChange(state, key, args);
    expectAtMost(args, 1);
    Vec3f push = RR_vec3Scale({std::cos(person.body.euler.z), std::sin(person.body.euler.z), 0}, A_LITTLE);
    if (args.count() == 1) {
        const Options options(args, 0, {"x", "y", "z"});
        push = {readNumber(options, "x", -FASTEST, FASTEST, 0), readNumber(options, "y", -FASTEST, FASTEST, 0), readNumber(options, "z", -FASTEST, FASTEST, 0)};
    }
    knockDown(person, push);
    return 0;
}
int personRemove(ScriptState& state, std::uint64_t key, const Args& args) {
    args.expectCount(0);
    personToChange(state, key, args);
    removePerson(*state.changeable, idOf<Person>(key));
    return 0;
}

constexpr ThingFunction PERSON_FUNCTIONS[] = {
    {"position", personPosition},
    {"speed", personSpeed},
    {"state", personState},
    {"isUpright", personIsUpright},
    {"health", personHealth},
    {"look", personLook},
    {"distance", personDistance},
    {"isInRace", personIsInRace},
    {"setLook", personSetLook},
    {"walk", personWalk},
    {"stand", personStand},
    {"knockDown", personKnockDown},
    {"remove", personRemove},
};

// --- race ---

void countSearch(ScriptState& state, const World& world) { state.sandbox.useSteps(static_cast<int>(world.people.size()) / PEOPLE_PER_STEP); }

int racePeople(ScriptState& state, const Args& args) {
    const World& world = raceFor(state, args.call());
    args.expectCount(0);
    countSearch(state, world);
    sol::table list = state.sandbox.lua().create_table(static_cast<int>(world.people.size()));
    int number = 0;
    for (const auto [id, person] : world.people) {
        list.raw_set(++number, personForLua(state, id));
    }
    return giveBack(args, list);
}

float toMetres(const CallName& call, const sol::object& given) {
    const float metres = toFloat(call, "a number of metres", given);
    if (!(metres >= 0 && metres <= FARTHEST_ORDER)) {
        fail("{} must be from 0 to {} metres, got {}", call.text(), FARTHEST_ORDER, metres);
    }
    return metres;
}

// The nearest first.
int racePeopleNear(ScriptState& state, const Args& args) {
    const World& world = raceFor(state, args.call());
    args.expectCount(2);
    const Aim aim = aimFromLua(state, args.call(), args[0]);
    const Vec3f middle = placeOf(world, aim);
    const float metres = toMetres(args.call(), args[1]);
    countSearch(state, world);
    std::vector<std::pair<float, PersonId>> found;
    for (const auto [id, person] : world.people) {
        const float dist_sq = RR_vec3DistanceSq(person.body.pos, middle);
        if (dist_sq <= metres * metres && !(aim.kind == AimKind::PERSON && aim.person == id)) {
            found.emplace_back(dist_sq, id);
        }
    }
    std::ranges::stable_sort(found, {}, &std::pair<float, PersonId>::first);
    sol::table list = state.sandbox.lua().create_table(static_cast<int>(found.size()));
    for (std::size_t i = 0; i < found.size(); i++) {
        list.raw_set(static_cast<int>(i) + 1, personForLua(state, found[i].second));
    }
    return giveBack(args, list);
}

int raceAddPerson(ScriptState& state, const Args& args) {
    World& world = raceToChange(state, args.call());
    args.expectCount(1);
    const Options options(args, 0, {"x", "y", "z", "heading", "look", "walks", "runs", "stays"});
    const auto coordinate = [&](const char* name) {
        if (!options.has(name)) {
            fail("{} needs a number, got nil", options.placeOf(name).text());
        }
        return readNumber(options, name, -FARTHEST_ORDER, FARTHEST_ORDER, 0);
    };
    const Vec3f place = {coordinate("x"), coordinate("y"), readNumber(options, "z", -FARTHEST_ORDER, FARTHEST_ORDER, 0)};
    const float heading = toRadians(readNumber(options, "heading", -MOST_DEGREES, MOST_DEGREES, 0));
    const int skin = options.has("look") ? toSkin(options.placeOf("look"), options.get("look")) : FIRST_PERSON_SKIN + world.race.people_spawned % PERSON_SKIN_COUNT;
    const bool walks = readSwitch(options, "walks");
    const bool runs = readSwitch(options, "runs");
    const bool stays = readSwitch(options, "stays");
    if (walks + runs + stays > 1) {
        fail("{}: only one of `walks`, `runs` and `stays`", args.call().text());
    }
    state.sandbox.useSteps(STEPS_PER_PERSON);
    const PersonId id = addPerson(world, place, heading, skin);
    Person& person = *world.people.find(id);
    putOnGround(person);
    if (stays) {
        letStand(person, LONGEST_STAND);
    } else if (walks || runs) {
        sendWalking(person, runs ? WalkKind::RUN : WalkKind::WALK, heading);
    }
    return giveBack(args, personForLua(state, id));
}

constexpr GameFunction PEOPLE_FUNCTIONS[] = {
    {"race", "people", racePeople},
    {"race", "peopleNear", racePeopleNear},
    {"race", "addPerson", raceAddPerson},
};

// --- Whom a rider goes for ---

int riderSetTarget(ScriptState& state, World&, Rider& rider, const Args& args) {
    // More of them only come from functions that give several, as in setTarget(rider.nearestPerson()).
    if (args.count() == 0) {
        args.expectCount(1);
    }
    const sol::object given = args[0];
    RiderOrders& orders = rider.orders;
    if (given.get_type() == sol::type::lua_nil) {
        orders.has_target = false;
        orders.target = {};
        return 0;
    }
    const bool is_nobody = given.get_type() == sol::type::boolean && !given.as<bool>();
    const Aim aim = is_nobody ? Aim{} : aimFromLua(state, args.call(), given);
    if (aim.kind == AimKind::RIDER && aim.rider == rider.machine.racer) {
        fail("{}: nobody can go for themselves", args.call().text());
    }
    orders.has_target = true;
    orders.target = aim;
    return 0;
}

int giveAim(ScriptState& state, const Args& args, const Aim& aim) {
    switch (aim.kind) {
        case AimKind::RIDER: return giveBack(args, riderForLua(state, aim.rider));
        case AimKind::PERSON: return giveBack(args, personForLua(state, aim.person));
        case AimKind::VEHICLE: {
            // Whoever gave it as a target had its table.
            const auto found = state.vehicles.tables.find(keyOf(aim.vehicle));
            return found != state.vehicles.tables.end() ? giveBack(args, found->second) : giveBack(args, sol::lua_nil);
        }
        case AimKind::PLACE: return giveBack(args, state.sandbox.lua().create_table_with("x", aim.place.x, "y", aim.place.y, "z", aim.place.z));
        case AimKind::NOTHING: break;
    }
    return giveBack(args, false);
}

int riderOwnTarget(ScriptState& state, const Rider& rider, const Args& args) { return giveBack(args, riderForLua(state, ownTargetOf(*state.world, rider))); }
// Whom they are after now, and whether a mod wants it so.
int riderTarget(ScriptState& state, const Rider& rider, const Args& args) {
    if (rider.orders.has_target) {
        giveAim(state, args, rider.orders.target);
    } else {
        riderOwnTarget(state, rider, args);
    }
    giveBack(args, rider.orders.has_target);
    return 2;
}

// Whoever stands on the road or its shoulders ahead of them, where they can get to; how many metres ahead, and how many to the right.
int riderNearestPerson(ScriptState& state, const Rider& rider, const Args& args) {
    constexpr float USUAL_AHEAD = 100;
    constexpr float ARM = 1;  // so far beyond the shoulder a blow still reaches
    const World& world = *state.world;
    expectAtMost(args, 1);
    float ahead = USUAL_AHEAD;
    if (args.count() == 1) {
        const Options options(args, 0, {"ahead"});
        ahead = options.has("ahead") ? toMetres(options.placeOf("ahead"), options.get("ahead")) : ahead;
    }
    const TrackPath* const path = pathOf(world);
    countSearch(state, world);
    if (path == nullptr) {
        return giveBack(args, sol::lua_nil);
    }
    const Vec2f own = RR_vec3ToVec2(rider.machine.body.pos);
    const float own_dist = std::clamp(rider.info.t, 0.0f, 1.0f) * rider.info.node_length;
    PersonId nearest;
    float nearest_ahead = ahead, to_right = 0;
    int looked_up = 0;
    for (const auto [id, person] : world.people) {
        const Vec2f pos = RR_vec3ToVec2(person.body.pos);
        // The road is never shorter than the straight way.
        if (!person.isUpright() || RR_vec2DistanceSq(pos, own) > (nearest_ahead + FARTHEST_FROM_ROAD) * (nearest_ahead + FARTHEST_FROM_ROAD)) {
            continue;
        }
        looked_up++;
        const std::optional<RoadPlace> place = findRoadPlace(*path, pos, rider.info.node, own_dist + nearest_ahead);
        if (!place || place->dist < own_dist || place->dist - own_dist > nearest_ahead) {
            continue;
        }
        const PathNode& road = path->nodes[static_cast<std::size_t>(place->node)];
        if (place->offset < -roadWidth(road.left_width) - innerShoulder(road.left_shoulder) - ARM || place->offset > roadWidth(road.right_width) + innerShoulder(road.right_shoulder) + ARM) {
            continue;
        }
        nearest = id;
        nearest_ahead = place->dist - own_dist;
        to_right = place->offset - rider.path.road_offset;
    }
    state.sandbox.useSteps(looked_up);
    if (!nearest) {
        return giveBack(args, sol::lua_nil);
    }
    giveBack(args, personForLua(state, nearest));
    giveBack(args, nearest_ahead);
    giveBack(args, to_right);
    return 3;
}

constexpr RiderFunction PEOPLE_RIDER_FUNCTIONS[] = {
    {"setTarget", nullptr, nullptr, nullptr, false, riderSetTarget},
    {"target", nullptr, nullptr, riderTarget},
    {"ownTarget", nullptr, nullptr, riderOwnTarget},
    {"nearestPerson", nullptr, nullptr, riderNearestPerson, true},
};

}  // namespace

std::span<const RiderFunction> peopleRiderFunctions() { return PEOPLE_RIDER_FUNCTIONS; }
std::span<const GameFunction> peopleFunctions() { return PEOPLE_FUNCTIONS; }

sol::object personForLua(ScriptState& state, PersonId id) {
    return id ? thingForLua(state, state.people, "person", keyOf(id), PERSON_FUNCTIONS) : sol::make_object(state.sandbox.lua(), sol::lua_nil);
}
