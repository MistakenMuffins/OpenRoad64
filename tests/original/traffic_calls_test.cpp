// The vehicles, and what runs into them: ours against the original's traffic.c, collide.c, collide_game.c and lane.c, in
// races with as many as the original's menu allows. How they come and go is in whole_ride_test.
#include "collision_setups.hpp"
#include "game/physics/bike_contacts.hpp"
#include "game/physics/collide.hpp"
#include "game/physics/collisions.hpp"
#include "game/riders/cpu_drive.hpp"
#include "game/riders/lane.hpp"
#include "game/traffic/spawn.hpp"
#include "game/traffic/traffic.hpp"

namespace {

bool chance(Random& random, int percent) { return RR_randI(random, 100) < percent; }

// --- Variations ---

// Moves a vehicle along its road, or beside it.
void shift(Random& random, Vehicle& car, float along, float beside) {
    const Vec3f way = RR_vec3Add(RR_vec3Scale(car.body.axes_next.x, along), RR_vec3Scale(car.body.axes_next.y, beside));
    moveBody(car.body, way);
    car.dist += along * car.dir;
    if (chance(random, 30)) {
        car.body.pos_next.z += RR_randF(random, 2) - 1;
    }
}

// Its mode, speed and place in the lane, with others close by.
void varyDriving(Call& call, Random& random) {
    World& world = call.world();
    Vehicle& car = call.vehicle(0);
    const auto change = [&](Vehicle& changed) {
        changed.mode = static_cast<DriveMode>(1 + RR_randI(random, DRIVE_MODE_COUNT));
        changed.new_mode = chance(random, 70) ? changed.mode : static_cast<DriveMode>(1 + RR_randI(random, DRIVE_MODE_COUNT));
        changed.body.speed = RR_randF(random, 45);
        changed.body.speed_next = changed.body.speed;
        changed.target_speed = RR_randF(random, 45);
        changed.offset = RR_randF(random, 12) - 6;
        changed.lane_side = chance(random, 80) ? changed.lane_side : -changed.lane_side;
        changed.chase_time = changed.kind == VehicleKind::POLICE_CAR && chance(random, 70) ? RR_randF(random, 60) : 0;
    };
    change(car);
    for (auto [id, other] : world.vehicles) {
        if (&other != &car && chance(random, 60)) {
            change(other);
            other.dist = car.dist + RR_randF(random, 80) - 40;
            other.body.pos = RR_vec3Add(car.body.pos, RR_vec3Scale(car.body.axes.x, (other.dist - car.dist) * car.dir));
            other.body.pos_next = other.body.pos;
        }
    }
    RR_trafficSort(world);
    for (auto [id, rider] : world.riders) {
        if (rider.is_active && chance(random, 30)) {
            moveBike(rider.machine, RR_vec3Sub(RR_vec3Add(car.body.pos, RR_vec3Scale(car.body.axes.x, RR_randF(random, 80) - 30)), rider.machine.body.pos));
            rider.info.node = car.node;
            rider.info.t = car.t;
        }
    }
}

// A place in the box of a vehicle, or next to it.
Vec3f placeAt(Random& random, const Vehicle& car) {
    const auto part = [&](float length) { return length * (RR_randF(random, 1.4f) - 0.7f); };
    Vec3f place = RR_vec3Add(car.body.pos_next, RR_vec3Scale(car.body.axes_next.x, part(car.length)));
    place = RR_vec3Add(place, RR_vec3Scale(car.body.axes_next.y, part(car.width)));
    place.z += RR_randF(random, 1.3f * car.height);
    return place;
}

void bikeToVehicle(Call& call, Random& random) { throwBike(random, call.bike(0), placeAt(random, call.vehicle(1)), 1); }
void bodyToVehicle(Call& call, Random& random) { throwBody(random, call.body(0), placeAt(random, call.vehicle(1)), 0.7f); }
void riderToVehicle(Call& call, Random& random) {
    ::Rider& rider = *call.world().riders.find(call.rider(0).racer);
    varyRider(call, random, rider);
    throwBody(random, rider.body.body, placeAt(random, call.vehicle(1)), 0.7f);
    if (chance(random, 40)) {
        rider.body.attack.attacking = true;
        throwBody(random, rider.body.attack.body, placeAt(random, call.vehicle(1)), 0.5f);
    }
}

// Riders among the vehicles.
void crowd(Call& call, Random& random) {
    std::vector<Vehicle*> cars;
    for (auto [id, car] : call.world().vehicles) {
        cars.push_back(&car);
        if (chance(random, 30)) {
            shift(random, car, RR_randF(random, 30) - 15, RR_randF(random, 6) - 3);
        }
    }
    for (auto [id, rider] : call.world().riders) {
        if (rider.is_active && !cars.empty() && chance(random, 50)) {
            const Vec3f place = placeAt(random, *cars[static_cast<std::size_t>(RR_randI(random, static_cast<int>(cars.size())))]);
            varyRider(call, random, rider);
            throwBike(random, rider.machine, place, 1);
            throwBody(random, rider.body.body, place, rider.body.on_bike ? 0.3f : 2);
        }
    }
}

// The bike already stands on or in a vehicle.
void ontoVehicle(Call& call, Random& random) {
    Bike& bike = call.bike(0);
    for (auto [id, car] : call.world().vehicles) {
        if (chance(random, 30)) {
            throwBike(random, bike, placeAt(random, car), 0.5f);
            for (std::size_t i = 0; i < BIKE_POINT_COUNT; i++) {
                bike.vehicle_under.values[i] = chance(random, 60) ? id : VehicleId();
            }
            return;
        }
    }
}

// Vehicles in the way of a computer rider.
void varyAvoiding(Call& call, Random& random) {
    constexpr int MOST_BESIDE = 3;  // they only avoid four, and the ignored one is to be looked at too
    ::Rider& rider = call.racer(0);
    const float dist = RR_racerInfoDist(call.ride(), rider);
    const bool is_side_by_side = chance(random, 25);  // and wider, so that the whole road is often blocked
    const DriveStyle* const drive = call.world().content.riders.drive_styles.find(rider.character.drive);
    int beside = 0;
    for (auto [id, car] : call.world().vehicles) {
        if (is_side_by_side) {
            // The one that he doesn't avoid comes last: on a blocked road he rides at that one then.
            const bool is_ignored = drive != nullptr && car.number % drive->ignored_traffic == static_cast<int>(rider.machine.racer.index) + 8;
            const bool is_beside = !is_ignored && beside < MOST_BESIDE;
            car.dist = dist + (is_beside ? 10.0f : is_ignored ? 30.0f : 500.0f) + RR_randF(random, 20);
            car.offset = static_cast<float>(beside % 3) * 8.0f - 12.0f + RR_randF(random, 8);
            car.body.speed = RR_randF(random, 10);
            car.width += RR_randF(random, 6);
            beside += is_beside ? 1 : 0;
        } else if (chance(random, 60)) {
            car.dist = dist + RR_randF(random, 120) - 20;
            car.offset = RR_randF(random, 10) - 5;
            car.body.speed = RR_randF(random, 40);
        }
    }
    RR_trafficSort(call.world());
}

CpuRider computerRider(Call& call) {
    ::Rider& rider = call.racer(0);
    if (rider.control != RiderControl::COMPUTER) {
        call.skip("a player");
    }
    return {call.ride(), rider};
}

CallCheck without(OriginalBug bug, CallCheck check, std::vector<std::string> may_differ) {
    check.without = bug;
    check.may_differ = std::move(may_differ);
    return check;
}

}  // namespace

// Variations are only tried for the outermost function, so those that call each other take turns.
int main() {
    std::vector<RaceSetup> races(standardRaces().begin(), standardRaces().end());
    for (RaceSetup& race : races) {
        race.traffic_per_km = 9;
        race.left_out = {"RR_copSpawn", "RR_propSpawn"};
    }
    const CallCheck pick_offset = {
        .function = "RR_cpuPickOffset",
        .ours = [](Call& call) {
            CpuRider self = computerRider(call);
            RR_cpuPickOffset(self);
        },
        .variations = 20, .vary = varyAvoiding, .only_every = 31};
    int result = runCallTest("traffic_calls_test", {
        {.function = "RR_trafficUpdate", .ours = [](Call& call) { RR_trafficUpdate(call.ride(), call.vehicle(0)); }, .variations = 6, .vary = varyDriving, .only_every = 3},
        {.function = "RR_trafficSort", .ours = [](Call& call) { RR_trafficSort(call.world()); }, .only_every = 7},
        {.function = "RR_bikeGroundContacts", .ours = [](Call& call) { RR_bikeGroundContacts(call.ride(), call.bike(0)); }, .variations = 6, .vary = ontoVehicle, .only_every = 7},
        pick_offset,
    }, races);
    result |= runCallTest("traffic_calls_test: hits", {
        {.function = "RR_bikeHitVehicle", .ours = [](Call& call) { call.result(RR_bikeHitVehicle(call.ride(), call.bike(0), call.vehicleId(1)).impulse); }, .variations = 40, .vary = bikeToVehicle},
        {.function = "RR_bodyHitVehicle", .ours = [](Call& call) { call.result(RR_bodyHitVehicle(call.ride(), call.body(0), call.vehicle(1)).impulse); }, .variations = 40, .vary = bodyToVehicle},
    }, races);
    result |= runCallTest("traffic_calls_test: pairs", {
        {.function = "RR_collideBikeTraffic", .ours = [](Call& call) { RR_collideBikeTraffic(call.ride(), call.bike(0), call.vehicleId(1)); }, .variations = 40, .vary = bikeToVehicle},
        {.function = "RR_collideRiderTraffic",
         .ours = [](Call& call) { RR_collideRiderTraffic(call.ride(), *call.world().riders.find(call.rider(0).racer), call.vehicleId(1)); },
         .variations = 40, .vary = riderToVehicle},
    }, races);
    result |= runCallTest("traffic_calls_test: a step's parts", {
        {.function = "RR_collideMovingAll", .ours = [](Call& call) { RR_collideMovingAll(call.ride()); }, .variations = 8, .vary = crowd},
    }, races);
    result |= runCallTest("traffic_calls_test: without the original's bugs", {
        without(OriginalBug::FRONT_END_SINKS_IN_VEHICLES,
                {.function = "RR_bikeGroundContacts", .ours = [](Call& call) { RR_bikeGroundContacts(call.ride(), call.bike(0)); }, .variations = 6, .vary = ontoVehicle, .only_every = 7},
                // It can make the bike crash: then the rider comes off, and somebody is to blame for it.
                {" bike ", " rider launch_me", " rider blame.racer", "the random seed"}),
    }, races);
    // Only with lots of vehicles do their numbers get to those that somebody doesn't avoid.
    for (RaceSetup& race : races) {
        race.traffic_per_km = 60;
    }
    result |= runCallTest("traffic_calls_test: lots of vehicles", {pick_offset}, races);
    return result;
}
