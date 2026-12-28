#include "game/riders/orders.hpp"

#include <cmath>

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

bool hasLeft(const World& world, const Aim& aim) { return aim.kind != AimKind::NOTHING && aim.kind != AimKind::PLACE && bodyOf(world, aim) == nullptr; }

bool isWithin(float value, float most) { return std::abs(value) <= most; }  // not for NaN either
bool isWhole(const Aim& aim) { return isWithin(aim.place.x, FARTHEST_ORDER) && isWithin(aim.place.y, FARTHEST_ORDER) && isWithin(aim.place.z, FARTHEST_ORDER); }

}  // namespace

bool isThere(const World& world, const Aim& aim) {
    if (aim.kind == AimKind::RIDER) {
        const Rider* const rider = world.riders.find(aim.rider);
        return rider != nullptr && rider->is_active && !rider->is_out;
    }
    if (aim.kind == AimKind::PERSON) {
        const Person* const person = world.people.find(aim.person);
        return person != nullptr && person->isUpright();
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
    orders.task = task;
    orders.aim = aim;
    orders.distance = distance;
    orders.is_backward = is_backward;
    orders.task_step = world.step;
    orders.task_stage = 0;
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
        // A target that is gone: they choose for themselves again.
        if (hasLeft(world, orders.target)) {
            orders.target = {};
            orders.has_target = false;
        }
        if (hasLeft(world, orders.aim)) {
            giveTask(world, rider, RideTask::NONE);
        }
    }
}

bool isWhole(const RiderOrders& orders) {
    return isWithin(orders.offset, FARTHEST_ORDER) && orders.speed >= 0 && orders.speed <= FASTEST_ORDER && orders.most_speed >= 0 && orders.most_speed <= FASTEST_ORDER &&
           orders.distance >= 0 && orders.distance <= FARTHEST_ORDER && orders.task_stage >= 0 && orders.task_stage <= 1000 && isWhole(orders.target) && isWhole(orders.aim);
}
