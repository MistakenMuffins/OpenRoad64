#include "mods/lua_people.hpp"

#include <algorithm>
#include <cmath>
#include <optional>
#include <utility>
#include <vector>

#include "game/people/people.hpp"
#include "game/people/spawn.hpp"
#include "game/race/road_place.hpp"
#include "game/riders/cpu_attack.hpp"
#include "game/riders/orders.hpp"
#include "mods/lua_motion.hpp"
#include "mods/lua_things.hpp"

namespace {

constexpr int PEOPLE_PER_STEP = 10;     // looked through as fast as one of Lua's steps
constexpr int STEPS_PER_PERSON = 1000;  // to add one: it takes memory outside of Lua too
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
// Scripts count the original's people from 1, and the police after them.
int lookOf(int skin) { return skin >= FIRST_PERSON_SKIN ? skin - FIRST_PERSON_SKIN + 1 : skin - FIRST_POLICE_OUTFIT + PERSON_SKIN_COUNT + 1; }
int personLook(ScriptState& state, std::uint64_t key, const Args& args) {
    args.expectCount(0);
    return giveBack(args, lookOf(personOf(state, key, args).skin));
}
// Nothing if they make none.
int personAnimation(ScriptState& state, std::uint64_t key, const Args& args) {
    args.expectCount(0);
    const std::string& id = personOf(state, key, args).gesture.kind.text();
    return id.empty() ? giveBack(args, sol::lua_nil) : giveBack(args, id);
}
// How far along the track, and how far to the right of the road's middle.
int personDistance(ScriptState& state, std::uint64_t key, const Args& args) {
    args.expectCount(0);
    const Vec2f pos = RR_vec3ToVec2(personOf(state, key, args).body.pos);
    const TrackPath* const path = roadPathOf(*state.world);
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
    constexpr int LOOK_COUNT = PERSON_SKIN_COUNT + POLICE_OUTFIT_COUNT;
    if (!(look >= 1 && look <= LOOK_COUNT) || look != std::floor(look)) {
        fail("{} must be a whole number from 1 to {}, got {}", call.text(), LOOK_COUNT, describe(given));
    }
    const int index = static_cast<int>(look) - 1;
    return index < PERSON_SKIN_COUNT ? FIRST_PERSON_SKIN + index : FIRST_POLICE_OUTFIT + index - PERSON_SKIN_COUNT;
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
    args.expectAtMost(1);
    if (args.count() == 1) {
        const Options options(args, 0, {"heading", "runs"});
        heading = options.has("heading") ? toRadians(options.number("heading", -MOST_DEGREES, MOST_DEGREES)) : heading;
        runs = options.isOn("runs");
    }
    sendWalking(person, runs ? WalkKind::RUN : WalkKind::WALK, heading);
    return 0;
}
constexpr float LONGEST_STAND = 1e6f;  // seconds
int personStand(ScriptState& state, std::uint64_t key, const Args& args) {
    Person& person = personToChange(state, key, args);
    args.expectAtMost(1);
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
    args.expectAtMost(1);
    Vec3f push = RR_vec3Scale({std::cos(person.body.euler.z), std::sin(person.body.euler.z), 0}, A_LITTLE);
    if (args.count() == 1) {
        const Options options(args, 0, {"x", "y", "z"});
        push = {options.number("x", -FASTEST, FASTEST, 0), options.number("y", -FASTEST, FASTEST, 0), options.number("z", -FASTEST, FASTEST, 0)};
    }
    knockDown(person, push);
    return 0;
}
// Whether they make it now.
int personPlayAnimation(ScriptState& state, std::uint64_t key, const Args& args) {
    Person& person = personToChange(state, key, args);
    const TextId id = args.id("an animation's ID");
    if (state.changeable->content.gestures.kinds.find(id) == nullptr) {
        fail("{}: there is no animation '{}'", args.call().text(), id.text());
    }
    if (person.isUpright()) {
        startGesture(*state.changeable, person, id);
    }
    return giveBack(args, person.isUpright());
}
int personStopAnimation(ScriptState& state, std::uint64_t key, const Args& args) {
    args.expectCount(0);
    personToChange(state, key, args).gesture = {};
    return 0;
}
int personRemove(ScriptState& state, std::uint64_t key, const Args& args) {
    args.expectCount(0);
    personToChange(state, key, args);
    removePerson(*state.changeable, idOf<Person>(key));
    return 0;
}

constexpr ThingFunction PERSON_FUNCTIONS[] = {
    {"position", readMotion<personOf, givePosition<Person>>},
    {"setPosition", changeMotion<personToChange, changePosition<Person>>},
    {"velocity", readMotion<personOf, giveVelocity<Person>>},
    {"setVelocity", changeMotion<personToChange, changeVelocity<Person>>},
    {"heading", readMotion<personOf, giveHeading<Person>>},
    {"setHeading", changeMotion<personToChange, changeHeading<Person>>},
    {"spin", readMotion<personOf, giveSpin<Person>>},
    {"setSpin", changeMotion<personToChange, changeSpin<Person>>},
    {"speed", personSpeed},
    {"state", personState},
    {"isUpright", personIsUpright},
    {"health", personHealth},
    {"look", personLook},
    {"distance", personDistance},
    {"animation", personAnimation},
    {"isInRace", personIsInRace},
    {"setLook", personSetLook},
    {"walk", personWalk},
    {"stand", personStand},
    {"knockDown", personKnockDown},
    {"playAnimation", personPlayAnimation},
    {"stopAnimation", personStopAnimation},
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
    const Vec3f place = {readCoordinate(options, "x"), readCoordinate(options, "y"), options.number("z", -FARTHEST_ORDER, FARTHEST_ORDER, 0)};
    const float heading = toRadians(options.number("heading", -MOST_DEGREES, MOST_DEGREES, 0));
    const int skin = options.has("look") ? toSkin(options.placeOf("look"), options.get("look")) : FIRST_PERSON_SKIN + world.race.people_spawned % PERSON_SKIN_COUNT;
    const bool walks = options.isOn("walks");
    const bool runs = options.isOn("runs");
    const bool stays = options.isOn("stays");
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

int riderOwnTarget(ScriptState& state, const Rider& rider, const Args& args) { return giveBack(args, riderForLua(state, ownTargetOf(*state.world, rider))); }
// Whom they are after now, and whether a mod wants it so.
int riderTarget(ScriptState& state, const Rider& rider, const Args& args) {
    if (rider.orders.has_target) {
        giveBack(args, rider.orders.target.kind != AimKind::NOTHING ? aimForLua(state, rider.orders.target) : sol::make_object(args.lua(), false));
    } else {
        riderOwnTarget(state, rider, args);
    }
    giveBack(args, rider.orders.has_target);
    return 2;
}

// Whoever stands on the road or its shoulders ahead of them, where they can get to; how many metres ahead, and how many to the right.
int riderNearestPerson(ScriptState& state, const Rider& rider, const Args& args) {
    constexpr float USUAL_AHEAD = 100;
    const World& world = *state.world;
    args.expectAtMost(1);
    float ahead = USUAL_AHEAD;
    if (args.count() == 1) {
        const Options options(args, 0, {"ahead"});
        ahead = options.has("ahead") ? toMetres(options.placeOf("ahead"), options.get("ahead")) : ahead;
    }
    countSearch(state, world);
    SearchAhead search(world, rider, ahead);
    PersonId nearest;
    for (const auto [id, person] : world.people) {
        if (person.isUpright() && search.isNearer(RR_vec3ToVec2(person.body.pos))) {
            nearest = id;
        }
    }
    state.sandbox.useSteps(search.lookedUp());
    if (!nearest) {
        return giveBack(args, sol::lua_nil);
    }
    giveBack(args, personForLua(state, nearest));
    giveBack(args, search.ahead());
    giveBack(args, search.toRight());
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
