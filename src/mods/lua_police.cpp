#include "mods/lua_police.hpp"

#include <algorithm>
#include <string>
#include <vector>

#include "game/race/live_changes.hpp"
#include "game/race/patrol.hpp"
#include "game/race/police.hpp"
#include "mods/lua_things.hpp"
#include "mods/lua_vehicles.hpp"

namespace {

constexpr std::int64_t STEPS_PER_COP = 1000;  // it takes memory outside of Lua too

// Along the track. An error if the race doesn't know it yet.
float distanceOf(const World& world, const CallName& call, RiderId id) {
    const auto found = std::ranges::find(world.race.order, id, &TrackPos::rider);
    if (found == world.race.order.end()) {
        fail("{}: this rider has no place on the track yet", call.text());
    }
    return found->dist;
}

// --- race ---

// Where: `distance`, or `ahead` metres before `near`, or else as the usual ones come.
float readPlace(const ScriptState& state, const World& world, const Options& options) {
    if (options.has("distance")) {
        if (options.has("near") || options.has("ahead")) {
            fail("{}: either `distance`, or `near` and `ahead`, not both", options.placeOf("distance").text());
        }
        return options.number("distance", 0, FARTHEST_ORDER);
    }
    const float ahead = options.number("ahead", -FARTHEST_ORDER, FARTHEST_ORDER, world.rules.police.ahead);
    if (options.has("near")) {
        const CallName place = options.placeOf("near");
        return distanceOf(world, place, toRider(state, place, options.get("near"))) + ahead;
    }
    const auto leader = static_cast<std::size_t>(world.race.leader);
    return (leader < world.race.order.size() ? world.race.order[leader].dist : 0) + ahead;
}

int raceAddPolice(ScriptState& state, const Args& args) {
    World& world = raceToChange(state, args.call());
    args.expectCount(1);
    const Options options(args, 0, {"distance", "near", "ahead", "waiting", "patrol", "speed", "backward", "profile", "bike"});
    PoliceCall call;
    const bool patrols = options.isOn("patrol");
    const bool is_waiting = options.isOn("waiting");
    if (patrols && is_waiting) {
        fail("{}: either `waiting` or `patrol`, not both", args.call().text());
    }
    if (!patrols && (options.has("speed") || options.has("backward"))) {
        fail("{} goes with patrol = true", options.placeOf(options.has("speed") ? "speed" : "backward").text());
    }
    call.duty = patrols ? PoliceDuty::PATROL : is_waiting ? PoliceDuty::WAITING : PoliceDuty::NONE;
    call.speed = options.number("speed", 1, 100, 0);
    call.is_backward = options.isOn("backward");
    call.dist = readPlace(state, world, options);
    if (options.has("profile")) {
        call.profile = toId(options.placeOf("profile"), "a rider's ID", options.get("profile"));
        if (world.content.riders.profiles.find(*call.profile) == nullptr) {
            fail("{}: there is no rider '{}'", options.placeOf("profile").text(), call.profile->text());
        }
    }
    if (options.has("bike")) {
        call.bike = toId(options.placeOf("bike"), "a bike's ID", options.get("bike"));
        if (world.content.bikes.find(*call.bike) == nullptr) {
            fail("{}: there is no bike '{}'", options.placeOf("bike").text(), call.bike->text());
        }
    }
    state.sandbox.useSteps(STEPS_PER_COP);
    return giveBack(args, riderForLua(state, callPolice(world, call)));
}

int raceRemovePolice(ScriptState& state, const Args& args) {
    World& world = raceToChange(state, args.call());
    const RiderId id = toRider(state, args.call(), args.only());
    if (!isComputersPolice(*world.riders.find(id))) {
        fail("{} needs one of the computer's police", args.call().text());
    }
    removePolice(world, id);
    return 0;
}

int racePoliceRules(ScriptState& state, const Args& args) {
    args.expectCount(0);
    const PoliceRules& rules = raceFor(state, args.call()).rules.police;
    sol::table list = state.sandbox.lua().create_table();
    for (const auto& rule : POLICE_COUNTS) {
        list.raw_set(rule.name, rules.*rule.member);
    }
    for (const auto& rule : POLICE_NUMBERS) {
        list.raw_set(rule.name, rules.*rule.member);
    }
    return giveBack(args, list);
}

int raceSetPoliceRules(ScriptState& state, const Args& args) {
    World& world = raceToChange(state, args.call());
    args.expectCount(1);
    const Options options(args, 0, {"most_riders", "most_cars", "per_km", "ahead", "back_after", "chase_seconds", "car_share", "car_chase_seconds", "car_speed"});
    PoliceRules rules = world.rules.police;
    for (const auto& rule : POLICE_COUNTS) {
        if (options.has(rule.name)) {
            const float number = options.number(rule.name, 0, static_cast<float>(rule.most));
            if (number != std::floor(number)) {
                fail("{} must be a whole number, got {}", options.placeOf(rule.name).text(), number);
            }
            rules.*rule.member = static_cast<int>(number);
        }
    }
    for (const auto& rule : POLICE_NUMBERS) {
        if (options.has(rule.name)) {
            rules.*rule.member = options.number(rule.name, 0, rule.most);
        }
    }
    if (rules.most_riders > world.rules.police.most_riders) {
        state.sandbox.useSteps(STEPS_PER_COP * (rules.most_riders - world.rules.police.most_riders));
    }
    setPoliceRules(world, rules);
    return 0;
}

// --- events ---

int eventsOnPoliceSight(ScriptState& state, const Args& args) { return addHandler(state, args, RaceEvent::POLICE_SIGHT); }
int eventsOnChaseStart(ScriptState& state, const Args& args) { return addHandler(state, args, RaceEvent::CHASE_START); }
int eventsOnChaseEnd(ScriptState& state, const Args& args) { return addHandler(state, args, RaceEvent::CHASE_END); }

constexpr GameFunction POLICE_FUNCTIONS[] = {
    {"race", "addPolice", raceAddPolice},
    {"race", "removePolice", raceRemovePolice},
    {"race", "policeRules", racePoliceRules},
    {"race", "setPoliceRules", raceSetPoliceRules},
    {"events", "onPoliceSight", eventsOnPoliceSight},
    {"events", "onChaseStart", eventsOnChaseStart},
    {"events", "onChaseEnd", eventsOnChaseEnd},
};

// --- Riders ---

void expectComputersPolice(const Rider& rider, const Args& args) {
    if (!isComputersPolice(rider)) {
        fail("{} only works for the computer's police, and {} isn't one of them", args.call().text(), rider.name);
    }
}

// Whether they do.
int riderStartChase(ScriptState& state, World& world, Rider& rider, const Args& args) {
    expectComputersPolice(rider, args);
    if (args.count() == 0) {
        return giveBack(args, startChase(world, rider));
    }
    const RiderId wanted = toRider(state, args.call(), args.only());
    if (wanted == rider.machine.racer) {
        fail("{}: they can't chase themselves", args.call().text());
    }
    return giveBack(args, startChase(world, rider, wanted));
}
int riderEndChase(World& world, Rider& rider, const Args& args) {
    args.expectCount(0);
    expectComputersPolice(rider, args);
    endChase(world, rider);
    return 0;
}
int riderIsChasing(const World& world, const Rider& rider, const Args& args) { return giveBack(args, static_cast<bool>(chasedBy(world, rider))); }
int riderChaseTarget(ScriptState& state, const Rider& rider, const Args& args) { return giveBack(args, riderForLua(state, chasedBy(*state.world, rider))); }

int riderPoliceDuty(const World& world, const Rider& rider, const Args& args) {
    PoliceDuty duty = PoliceDuty::NONE;
    if (isComputersPolice(rider) && isOnRoad(rider)) {
        duty = chasedBy(world, rider) ? PoliceDuty::CHASE : rider.police.duty == PoliceDuty::PATROL ? PoliceDuty::PATROL : PoliceDuty::WAITING;
    }
    return giveBack(args, enumToText(duty));
}

int riderSetSiren(World&, Rider& rider, const Args& args) {
    const sol::object choice = args.only();
    if (!rider.info.is_cop) {
        fail("{} only works for the police, and {} isn't", args.call().text(), rider.name);
    }
    if (choice.get_type() == sol::type::lua_nil) {
        rider.police.siren = SirenChoice::USUAL;
    } else {
        rider.police.siren = toBool(args.call(), "true, false or nil", choice) ? SirenChoice::ON : SirenChoice::OFF;
    }
    return 0;
}
int riderHasSiren(const World&, const Rider& rider, const Args& args) { return giveBack(args, rider.is_active && rider.info.is_cop && wantsSiren(rider)); }

constexpr RiderFunction POLICE_RIDER_FUNCTIONS[] = {
    {"startChase", nullptr, nullptr, nullptr, false, riderStartChase},
    {"endChase", nullptr, riderEndChase},
    {"isChasing", riderIsChasing},
    {"chaseTarget", nullptr, nullptr, riderChaseTarget},
    {"policeDuty", riderPoliceDuty},
    {"setSiren", nullptr, riderSetSiren},
    {"hasSiren", riderHasSiren},
};

}  // namespace

std::span<const RiderFunction> policeRiderFunctions() { return POLICE_RIDER_FUNCTIONS; }
std::span<const GameFunction> policeFunctions() { return POLICE_FUNCTIONS; }

sol::table policeEventForLua(ScriptState& state, const PoliceEvent& event) {
    sol::table table = state.sandbox.lua().create_table_with("police", riderForLua(state, event.cop), "vehicle", vehicleForLua(state, event.car), "rider", riderForLua(state, event.rider));
    const Rider* const rider = state.world->riders.find(event.rider);
    table.raw_set("speed", rider != nullptr ? rider->machine.body.speed : 0.0f);
    if (event.kind == PoliceEventKind::CHASE_END) {
        table.raw_set("reason", enumToText(event.end));
    }
    return table;
}
