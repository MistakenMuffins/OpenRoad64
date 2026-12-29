#include "game/riders/orders.hpp"

#include <cmath>

#include "game/cars/free_cars.hpp"
#include "game/world.hpp"

namespace {

// Null if there is no such one any more.
const Body* bodyOf(const World& world, const Aim& aim) {
    switch (aim.kind) {
        case AimKind::RIDER: {
            const Rider* const rider = world.riders.find(aim.rider);
            return rider != nullptr ? &rider->body.body : nullptr;
        }
        case AimKind::PERSON: {
            const Person* const person = world.people.find(aim.person);
            return person != nullptr ? &person->body : nullptr;
        }
        case AimKind::VEHICLE: {
            const Vehicle* const vehicle = world.vehicles.find(aim.vehicle);
            return vehicle != nullptr ? &vehicle->body : nullptr;
        }
        case AimKind::NOTHING:
        case AimKind::PLACE: break;
    }
    return nullptr;
}

// Whoever goes for them has done it, or can't any more: people never get up again, and who is out doesn't come back.
bool isOver(const World& world, const Aim& target) {
    if (target.kind == AimKind::PERSON) {
        return !isThere(world, target);
    }
    const Rider* const rider = target.kind == AimKind::RIDER ? world.riders.find(target.rider) : nullptr;
    return hasLeft(world, target) || (rider != nullptr && rider->is_out);
}

bool isWithin(float value, float most) { return std::abs(value) <= most; }  // not for NaN either
bool isSame(const Aim& a, const Aim& b) {
    return a.kind == b.kind && a.rider == b.rider && a.person == b.person && a.vehicle == b.vehicle && RR_vec3DistanceSq(a.place, b.place) == 0;
}

}  // namespace

bool hasLeft(const World& world, const Aim& aim) { return aim.kind != AimKind::NOTHING && aim.kind != AimKind::PLACE && bodyOf(world, aim) == nullptr; }
bool isWhole(const Aim& aim) { return isWithin(aim.place.x, FARTHEST_ORDER) && isWithin(aim.place.y, FARTHEST_ORDER) && isWithin(aim.place.z, FARTHEST_ORDER); }

bool isThere(const World& world, const Aim& aim) {
    if (aim.kind == AimKind::RIDER) {
        const Rider* const rider = world.riders.find(aim.rider);
        return rider != nullptr && rider->is_active && !rider->is_out;
    }
    if (aim.kind == AimKind::PERSON) {
        const Person* const person = world.people.find(aim.person);
        return person != nullptr && person->state != PersonState::DOWN;  // but in the air, as they are when they jump aside
    }
    return aim.kind == AimKind::PLACE || bodyOf(world, aim) != nullptr;
}

Vec3f placeOf(const World& world, const Aim& aim) {
    const Body* const body = bodyOf(world, aim);
    return body != nullptr ? body->pos : aim.place;
}

Vec3f speedOf(const World& world, const Aim& aim) {
    const Body* const body = bodyOf(world, aim);
    return body != nullptr ? body->vel : Vec3f();
}

void giveTask(const World& world, Rider& rider, RideTask task, const Aim& aim, float distance, bool is_backward) {
    RiderOrders& orders = rider.orders;
    TaskState& state = orders.task_state;
    if (task == RideTask::TURN_ROUND) {
        if (orders.task == RideTask::TURN_ROUND) {
            return;  // they are turning already
        }
        state.next_task = orders.task;
        state.next_aim = orders.aim;
        state.next_distance = orders.distance;
        state.next_speed = state.speed;
        is_backward = !orders.is_backward;
    } else {
        state.next_task = RideTask::NONE;
        state.next_aim = {};
    }
    // A script may give the same task again in each step. Whoever has turned round for its aim, or is about to, goes on with that.
    if (isSame(orders.aim, aim)) {
        is_backward = task == orders.task && aim.kind != AimKind::NOTHING ? orders.is_backward : is_backward;
    } else {
        state.aim_node = -1;
        state.goes_straight = state.has_no_way = false;
    }
    orders.task = task;
    orders.aim = aim;
    orders.distance = distance;
    orders.is_backward = is_backward;
    orders.task_step = world.step;
    state.speed = 0;
    state.is_done = false;
}

void goOnAfterTurn(const World& world, Rider& rider) {
    const RiderOrders& orders = rider.orders;
    const TaskState before = orders.task_state;
    giveTask(world, rider, before.next_task, before.next_aim, before.next_distance, orders.is_backward);
    rider.orders.task_state.speed = before.next_speed;
}

void clearOrders(const World& world, Rider& rider) {
    giveTask(world, rider, RideTask::NONE);
    RiderOrders none;
    none.task_step = rider.orders.task_step;
    none.task_state = rider.orders.task_state;
    rider.orders = none;
}

RideButtons withOrders(const World& world, const Rider& rider, RideButtons own) {
    const RiderOrders& orders = rider.orders;
    RideButtons added = orders.held | orders.pressed | (orders.has_controls ? orders.buttons : RideButtons());
    for (int i = 0; i < RIDE_BUTTON_COUNT; i++) {
        if (world.step <= orders.press_until[static_cast<std::size_t>(i)]) {
            added.set(static_cast<RideButton>(i), true);
        }
    }
    if (rider.machine.tumbling) {
        added.set(RideButton::TAUNT, false);  // it would keep them on the ground for as long as it is ordered
    }
    const RideButtons all = own | added;
    return all ^ (all & orders.kept_off);
}

void tidyOrders(World& world) {
    for (auto [id, rider] : world.riders) {
        RiderOrders& orders = rider.orders;
        orders.pressed = {};
        // Then they choose for themselves again.
        if (isOver(world, orders.target)) {
            orders.target = {};
            orders.has_target = false;
        }
        if (hasLeft(world, orders.aim)) {
            giveTask(world, rider, RideTask::NONE);
        }
        if (hasLeft(world, orders.task_state.next_aim)) {
            orders.task_state.next_task = RideTask::NONE;
            orders.task_state.next_aim = {};
        }
    }
    tidyCarOrders(world);
}

namespace {

// Its place on the path is for world_parts.cpp, which knows the path.
bool isWhole(const TaskState& state) {
    constexpr float LONGEST = 1e6f;  // seconds
    constexpr int MOST_ROUNDS = 100000;
    const auto is_up_to = [](float number, float most) { return number >= 0 && number <= most; };
    return is_up_to(state.speed, FASTEST_ORDER) && is_up_to(state.next_speed, FASTEST_ORDER) && is_up_to(state.next_distance, FARTHEST_ORDER) && is_up_to(state.aim_t, 1) &&
           is_up_to(state.turn_time, LONGEST) && is_up_to(state.stuck_time, LONGEST) && state.turn_side >= -1 && state.turn_side <= 1 && state.rounds_back >= 0 &&
           state.rounds_back <= MOST_ROUNDS && isWhole(state.next_aim);
}

}  // namespace

bool isWhole(const RiderOrders& orders) {
    return isWithin(orders.offset, FARTHEST_ORDER) && orders.speed >= 0 && orders.speed <= FASTEST_ORDER && orders.most_speed >= 0 && orders.most_speed <= FASTEST_ORDER &&
           orders.distance >= 0 && orders.distance <= FARTHEST_ORDER && isWhole(orders.task_state) && isWhole(orders.target) && isWhole(orders.aim);
}
