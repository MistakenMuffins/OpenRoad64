#include "mods/lua_tasks.hpp"

#include "game/riders/orders.hpp"
#include "mods/lua_things.hpp"

namespace {

// What a script can say about a task besides its aim. 0: as usual for the task.
struct TaskWishes {
    float distance = 0;
    float speed = 0;
    bool is_backward = false;
};

TaskWishes readWishes(const Args& args, int number, std::initializer_list<const char*> known) {
    TaskWishes wishes;
    if (args.count() > number + 1) {
        args.expectCount(number + 1);
    }
    if (args.count() <= number) {
        return wishes;
    }
    const Options options(args, number, known);
    const auto read = [&](const char* name, float most, float& value) {
        options.readPositive(name, value);
        if (!(value <= most)) {
            fail("{} must be at most {}, got {}", options.placeOf(name).text(), most, value);
        }
    };
    read("distance", FARTHEST_ORDER, wishes.distance);
    read("speed", FASTEST_ORDER, wishes.speed);
    wishes.is_backward = options.has("backward") && toBool(options.placeOf("backward"), "true or false", options.get("backward"));
    return wishes;
}

int begin(const World& world, Rider& rider, const Args& args, RideTask task, const Aim& aim = {}, const TaskWishes& wishes = {}) {
    if (rider.control != RiderControl::COMPUTER) {
        fail("{} is only for riders of the computer: {} is a player", args.call().text(), rider.name);
    }
    if (aim.kind == AimKind::RIDER && world.riders.find(aim.rider) == &rider) {
        fail("{}: {} can't be their own target", args.call().text(), rider.name);
    }
    // On the same side of the road as before, whoever only gets another aim: tasks.cpp turns them if it is behind them.
    const bool keeps_way = task != RideTask::PATROL && task != RideTask::NONE;
    giveTask(world, rider, task, aim, wishes.distance, keeps_way ? rider.orders.is_backward : wishes.is_backward);
    rider.orders.task_state.speed = wishes.speed;
    return 0;
}

int beginWithAim(const ScriptState& state, const World& world, Rider& rider, const Args& args, RideTask task, std::initializer_list<const char*> known) {
    if (args.count() == 0 || known.size() == 0) {
        args.expectCount(1);
    }
    const Aim aim = aimFromLua(state, args.call(), args[0]);
    return begin(world, rider, args, task, aim, known.size() > 0 ? readWishes(args, 1, known) : TaskWishes());
}

int follow(ScriptState& state, World& world, Rider& rider, const Args& args) { return beginWithAim(state, world, rider, args, RideTask::FOLLOW, {"distance"}); }
int chase(ScriptState& state, World& world, Rider& rider, const Args& args) { return beginWithAim(state, world, rider, args, RideTask::CHASE, {}); }
int overtake(ScriptState& state, World& world, Rider& rider, const Args& args) { return beginWithAim(state, world, rider, args, RideTask::OVERTAKE, {"distance"}); }
int flee(ScriptState& state, World& world, Rider& rider, const Args& args) { return beginWithAim(state, world, rider, args, RideTask::FLEE, {"distance"}); }
int goTo(ScriptState& state, World& world, Rider& rider, const Args& args) { return beginWithAim(state, world, rider, args, RideTask::GO_TO, {}); }

int turnRound(World& world, Rider& rider, const Args& args) {
    args.expectCount(0);
    return begin(world, rider, args, RideTask::TURN_ROUND);
}

int stop(World& world, Rider& rider, const Args& args) {
    args.expectCount(0);
    return begin(world, rider, args, RideTask::STOP);
}

int patrol(World& world, Rider& rider, const Args& args) { return begin(world, rider, args, RideTask::PATROL, {}, readWishes(args, 0, {"speed", "backward"})); }

int endTask(World& world, Rider& rider, const Args& args) {
    args.expectCount(0);
    return begin(world, rider, args, RideTask::NONE);
}

sol::object aimForLua(ScriptState& state, const Aim& aim) {
    const sol::state_view lua = state.sandbox.lua();
    // Whoever is somebody's aim was given by a script, so there is a table for them.
    const auto thing = [&](const LuaThings& things, std::uint64_t key) -> sol::object {
        const auto found = things.tables.find(key);
        return found != things.tables.end() ? sol::object(found->second) : sol::make_object(lua, sol::lua_nil);
    };
    switch (aim.kind) {
        case AimKind::RIDER: return riderForLua(state, aim.rider);
        case AimKind::PERSON: return thing(state.people, keyOf(aim.person));
        case AimKind::VEHICLE: return thing(state.vehicles, keyOf(aim.vehicle));
        case AimKind::PLACE: return state.sandbox.lua().create_table_with("x", aim.place.x, "y", aim.place.y, "z", aim.place.z);
        case AimKind::NOTHING: break;
    }
    return sol::make_object(lua, sol::lua_nil);
}

int task(ScriptState& state, const Rider& rider, const Args& args) {
    args.expectCount(0);
    const RiderOrders& orders = rider.orders;
    giveBack(args, enumToText(orders.task));
    giveBack(args, aimForLua(state, orders.aim));
    giveBack(args, orders.task_state.is_done);
    return 3;
}

int isBackward(const World&, const Rider& rider, const Args& args) {
    args.expectCount(0);
    return giveBack(args, rider.orders.is_backward);
}

constexpr RiderFunction TASK_RIDER_FUNCTIONS[] = {
    {"follow", nullptr, nullptr, nullptr, false, follow},
    {"chase", nullptr, nullptr, nullptr, false, chase},
    {"overtake", nullptr, nullptr, nullptr, false, overtake},
    {"flee", nullptr, nullptr, nullptr, false, flee},
    {"goTo", nullptr, nullptr, nullptr, false, goTo},
    {"turnRound", nullptr, turnRound},
    {"stop", nullptr, stop},
    {"patrol", nullptr, patrol},
    {"endTask", nullptr, endTask},
    {"task", nullptr, nullptr, task},
    {"isBackward", isBackward},
};

}  // namespace

std::span<const RiderFunction> taskRiderFunctions() { return TASK_RIDER_FUNCTIONS; }
std::span<const GameFunction> taskFunctions() { return {}; }
