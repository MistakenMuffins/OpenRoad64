// Police cars by a mod's word: the declarations are in traffic.hpp. As one of the traffic a car can only chase whoever rides ahead of
// it, along with the race: that is Drive::chase() in traffic.cpp. For anything else it is taken over and does CarTask::CHASE, with the
// physics of a free car, and goes back to its lane when the chase is over.
#include <cmath>

#include "game/cars/beside_road.hpp"
#include "game/cars/car_driver.hpp"
#include "game/cars/free_cars.hpp"
#include "game/core/numbers.hpp"
#include "game/race/racer_info.hpp"
#include "game/traffic/traffic.hpp"

namespace {

constexpr float COMES_NEARER = 2;  // metres a second

const TrackPath* pathOf(const World& world) {
    const TrackKind* const track = world.content.tracks.find(world.track);
    return track != nullptr && track->path && !track->path->nodes.empty() ? track->path.get() : nullptr;
}

float speedAlong(const TrackPath& path, const Rider& rider) {
    const Vec2f along = RR_bezier2Tangent(path.nodeCurve(rider.info.node), RR_clampF(rider.info.t, 0, 1));
    return RR_vec2Dot(RR_vec3ToVec2(rider.machine.body.vel), along);
}

// So far behind that the original's cars go back to their lane.
bool isBehind(const World& world, const TrackPath& path, const Vehicle& car, const Rider& rider) {
    constexpr float BEHIND = 30;  // metres
    return gapAlong(path, car.dist, trackPosOf(world, rider).dist) < -BEHIND;
}

Aim aimAt(RiderId rider) { return {.kind = AimKind::RIDER, .rider = rider}; }

void chaseFreely(const World& world, Vehicle& car) {
    const bool goes_back = !car.is_free || car.state.duty.goes_back || car.orders.task == CarTask::REJOIN;
    if (!car.is_free) {
        const float chase_time = car.chase_time;
        const RiderId chased = car.chased;
        takeOver(world, car);
        car.chase = CarChase::CHOSEN;
        car.chased = chased;
        car.chase_time = chase_time;
    }
    car.state.duty = {.is_chasing = true, .goes_back = goes_back};
    giveTask(world, car, CarTask::CHASE, aimAt(car.chased));
}

// Whether the chase of a free car has come to its end in this step. By itself, that is: mods end it at any time.
void countChase(const World& world, Vehicle& car, float seconds) {
    const Rider* const rider = world.riders.find(car.chased);
    if (rider == nullptr || !rider->info.racing) {
        endChase(car, rider != nullptr && rider->info.busted ? ChaseEnd::CAUGHT : ChaseEnd::LOST);
        return;
    }
    car.chase_time -= seconds;
    if (!(car.chase_time > 0)) {
        car.chase_time = 0;
        endChase(car, ChaseEnd::GAVE_UP);
    }
}

}  // namespace

bool startChase(const World& world, Vehicle& car, RiderId rider) {
    const Rider* const wanted = world.riders.find(rider);
    if (car.kind != VehicleKind::POLICE_CAR || wanted == nullptr || !wanted->info.racing || !(world.rules.police.car_chase_seconds > 0)) {
        return false;
    }
    const TrackPath* const path = pathOf(world);
    car.chase = CarChase::CHOSEN;
    car.chased = rider;
    car.chase_time = world.rules.police.car_chase_seconds;
    car.state.duty.waited = 0;
    const bool rides_away = path != nullptr && isBehind(world, *path, car, *wanted) && speedAlong(*path, *wanted) < -COMES_NEARER;
    if (car.is_free || !(car.dir > 0) || rides_away) {
        chaseFreely(world, car);
    }
    return true;
}

void endChase(Vehicle& car, ChaseEnd how) {
    if (car.kind != VehicleKind::POLICE_CAR) {
        return;
    }
    car.chase = CarChase::NOBODY;
    car.chased = {};
    car.last_end = how;
    if (car.new_mode == DriveMode::OVERTAKE) {
        car.new_mode = DriveMode::LANE;
    }
}

RiderId chasedBy(const World& world, const Vehicle& car) {
    const RaceState& race = world.race;
    const auto front = static_cast<std::size_t>(race.front);
    if (car.chase != CarChase::USUAL) {
        return car.chase == CarChase::CHOSEN ? car.chased : RiderId();
    }
    const bool is_after_first =
        car.kind == VehicleKind::POLICE_CAR && !car.is_free && car.chase_time > 0 && car.new_mode == DriveMode::OVERTAKE && front < race.order.size();
    return is_after_first ? race.order[front].rider : RiderId();
}

bool hasSiren(const Vehicle& car) {
    constexpr int AMBULANCES = 8;  // one in so many
    if (car.siren != SirenChoice::USUAL) {
        return car.siren == SirenChoice::ON;
    }
    if (car.kind == VehicleKind::AMBULANCE) {
        return car.number % AMBULANCES == 0;
    }
    return car.kind == VehicleKind::POLICE_CAR && (car.is_free ? car.chase == CarChase::CHOSEN : car.mode == DriveMode::OVERTAKE);
}

// Whoever only comes from behind is waited for, as the original's cars do: they mostly are faster. Who stands there, or turns round,
// isn't.
void turnToChased(const World& world, const TrackPath& path, Vehicle& car, float seconds) {
    constexpr float WAITS = 5;  // seconds: from a standstill they are as fast as the car by then
    if (car.is_free || car.kind != VehicleKind::POLICE_CAR || car.chase != CarChase::CHOSEN || !(car.chase_time > 0) || world.race.phase != RacePhase::RACING) {
        return;
    }
    const Rider* const rider = world.riders.find(car.chased);
    if (rider == nullptr || !rider->info.racing) {
        return;  // chase() ends it
    }
    const bool stays_behind = isBehind(world, path, car, *rider) && speedAlong(path, *rider) < car.dir * car.body.speed + COMES_NEARER;
    float& waited = car.state.duty.waited;
    waited = stays_behind ? waited + seconds : 0;
    if (waited > WAITS || !(car.dir > 0)) {
        chaseFreely(world, car);
    }
}

void stepFreeChase(const World& world, Vehicle& car, float seconds) {
    CarDuty& duty = car.state.duty;
    if (!duty.is_chasing) {
        return;
    }
    const CarOrders& orders = car.orders;
    // Whom it is after may have left the race: then it has lost its aim by itself.
    const bool has_lost_aim = orders.task == CarTask::DRIVE && world.riders.find(car.chased) == nullptr;
    const bool does_chase = orders.task == CarTask::CHASE && (car.chase != CarChase::CHOSEN || orders.aim.rider == car.chased);
    if (!orders.has_controls && !does_chase && !has_lost_aim) {
        // A mod has told it something else meanwhile. It is the mod's now.
        if (car.chase == CarChase::CHOSEN) {
            endChase(car, ChaseEnd::CALLED_OFF);
        }
        duty = {};
        return;
    }
    if (car.chase == CarChase::CHOSEN) {
        countChase(world, car, seconds);
    }
    if (car.chase == CarChase::CHOSEN) {
        return;
    }
    const bool goes_back = duty.goes_back && !orders.has_controls;  // else somebody drives it
    duty = {};
    if (goes_back) {
        giveBack(world, car);
    } else {
        giveTask(world, car, CarTask::DRIVE);
    }
}
