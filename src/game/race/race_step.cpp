#include "game/race/race_step.hpp"

#include <algorithm>
#include <cmath>
#include <span>

#include "game/core/float_mode.hpp"
#include "game/things/moving_object.hpp"
#include "game/people/people.hpp"
#include "game/people/spawn.hpp"
#include "game/physics/bike_step.hpp"
#include "game/physics/collisions.hpp"
#include "game/physics/forces.hpp"
#include "game/physics/rider_step.hpp"
#include "game/race/police.hpp"
#include "game/race/put_back.hpp"
#include "game/race/race.hpp"
#include "game/race/racer_info.hpp"
#include "game/race/roam.hpp"
#include "game/race/rules.hpp"
#include "game/riders/cpu_drive.hpp"
#include "game/things/seats.hpp"
#include "game/traffic/spawn.hpp"
#include "game/traffic/traffic.hpp"
#include "game/weather_kinds.hpp"

bool startRace(World& world, const TextId& track, std::span<const NewRider> riders) {
    const auto has_bike = [&](const NewRider& rider) { return world.content.bikes.find(rider.bike) != nullptr; };
    if (!std::ranges::all_of(riders, has_bike) || !startRace(world, track)) {
        return false;
    }
    world.riders = {};  // so that the IDs begin at 0 again
    for (const NewRider& rider : riders) {
        const RiderId id = addRider(world, rider.name, rider.bike, rider.control);
        Rider& added = *world.riders.find(id);
        added.figure = rider.figure;
        added.character = rider.character;
    }
    return true;
}

namespace {

// The sun goes from its highest place down to its lowest and up again, always at the same speed.
void moveSun(Sky& sky, float seconds) {
    constexpr float HIGHEST = 45;  // degrees above the horizon, and as many below
    if (!(sky.day_minutes > 0)) {
        return;
    }
    const float degrees = 4 * HIGHEST * seconds / (sky.day_minutes * 60);
    sky.sun_height += sky.sun_rises ? degrees : -degrees;
    if (sky.sun_height >= HIGHEST) {
        sky.sun_rises = false;
    } else if (sky.sun_height <= -HIGHEST) {
        sky.sun_rises = true;
    }
}

// Another of the usual kinds, the same one on every PC. The race's own random numbers stay out of it: the weather is only seen.
void changeWeather(Sky& sky, std::uint32_t step, int steps_per_second) {
    if (!(sky.weather_minutes > 0)) {
        return;
    }
    const auto steps = static_cast<std::uint32_t>(std::max(std::lround(sky.weather_minutes * 60 * static_cast<float>(steps_per_second)), 1L));
    if (step % steps != 0) {
        return;
    }
    const std::span<const WeatherKind> kinds = weatherKinds();
    const auto now = std::ranges::find(kinds, sky.weather, &WeatherKind::weather);
    const auto count = static_cast<int>(kinds.size()) - (now != kinds.end() ? 1 : 0);
    // Mixed well: else the numbers of one race would come in a pattern, and only few kinds would ever be seen.
    std::uint32_t mixed = sky.weather_seed + step * 2654435761u;
    mixed = (mixed ^ mixed >> 15) * 2246822519u;
    mixed = (mixed ^ mixed >> 13) * 3266489917u;
    Random random = {mixed ^ mixed >> 16};
    int number = RR_randI(random, count);
    number += number >= now - kinds.begin() ? 1 : 0;  // without the one that is there now
    sky.weather = kinds[static_cast<std::size_t>(number)].weather;
}

// Those of the last step that he did. While the computer rides, buttons_before isn't always up to date.
RideButtons heldBy(const Rider& rider) { return rider.control == RiderControl::COMPUTER && !isSeated(rider) ? rider.cpu.held_buttons : rider.buttons_before; }

}  // namespace

// From RR_raceUpdate in the decomp's src/race/race_frame.c.
void stepRace(World& world, const WorldMap& map, std::span<const RiderInput> inputs, std::vector<RideEvent>& events) {
    const ConsoleFloats float_mode;
    Ride ride(world, map, makeStepLength(world.rules.stepSeconds()), events);
    world.step++;
    moveSun(world.sky, world.rules.stepSeconds());
    changeWeather(world.sky, world.step, world.rules.steps_per_second);
    beginRaceStep(ride);
    leaveSeats(ride);
    collideAndPush(ride);
    const RiderInput nothing;
    for (auto [id, rider] : world.riders) {
        const RiderInput& input = id.index < inputs.size() ? inputs[id.index] : nothing;
        rider.mod_buttons_before = std::exchange(rider.mod_buttons, rider.control == RiderControl::PLAYER ? input.mod_buttons : nothing.mod_buttons);
        rider.held = rider.control == RiderControl::PLAYER ? HeldSticks{input.steer, input.pitch, input.throttle} : HeldSticks();
        if (rider.is_active) {
            const RideButtons before = heldBy(rider);
            driveRider(ride, rider, input);
            if (isPressed(RideButton::LIGHTS, before, heldBy(rider))) {
                rider.has_lights = !rider.has_lights;
            }
        }
    }
    moveRiders(ride);
    movePeople(ride);
    leaveFarPeople(ride);
    moveTraffic(ride);
    leaveFarTraffic(ride);
    if (modeRules(world).roams) {
        leaveFarRoaming(ride);
    }
    moveObjects(ride);
    goAlongAll(ride);
    stepPolice(ride);
    endRaceStep(ride);
    stepGestures(world);
    stepCues(world);
    tidyOrders(world);
}

void collideAndPush(Ride& ride) {
    RR_collideAll(ride);
    const bool has_several_players = playerCount(ride.world) >= 2;
    for (auto [id, rider] : ride.world.riders) {
        if (!rider.is_active) {
            continue;
        }
        RR_racerRubberBand(ride, rider);
        if (has_several_players && rider.control == RiderControl::PLAYER) {
            RR_racerCatchUp(ride, rider);
        }
        if (isSeated(rider)) {
            continue;
        }
        RR_bikeForces(ride, rider.machine);
        RR_riderGravityDrag(ride, rider.body, rider.machine.values.gravity);
    }
}

void driveRider(Ride& ride, Rider& rider, const RiderInput& input) {
    if (isSeated(rider)) {
        driveFromSeat(ride, rider, input);
        return;
    }
    const bool is_in_race = !rider.info.finished && !rider.info.cop_finished;
    const bool roams = modeRules(ride.world).roams;
    if (rider.control == RiderControl::COMPUTER) {
        if (!is_in_race) {
            RR_racerRunControls(ride, rider);
            return;
        }
        if (roams && isSomebodys(rider) && !hasOwnWay(rider.orders) && !rider.orders.has_controls) {
            // The player isn't heard from. The computer would ride along the track, so the bike stands until they are back.
            RideControls controls;
            RR_racerNoControls(controls);
            applyControls(ride, rider, controls);
            return;
        }
        CpuRider self(ride, rider);
        if (!rider.cpu.is_ready) {
            takeOver(self);
        }
        if (rider.orders.has_controls) {
            followControls(self);
        } else {
            RR_cpuDrive(self);
        }
        return;
    }
    // A task can be there without the computer having ridden yet: both in the step before somebody took over.
    if (rider.cpu.is_ready || hasOwnWay(rider.orders)) {
        giveBack(ride, rider);
    }
    if (roams) {
        followNearestRoad(ride, rider);
    } else if (is_in_race) {
        RR_racerFollowPath(ride, rider);
    }
    applyControls(ride, rider, RR_racerPlayerControls(rider, input));
}

void moveRiders(Ride& ride) {
    ride.world.race.can_put_back = true;  // one rider a step
    for (auto [id, rider] : ride.world.riders) {
        if (isOutside(rider)) {
            RR_bikeUpdate(ride, rider.machine);
            RR_racerCheckRespawn(ride, rider);
            RR_riderUpdate(ride, rider);
        }
    }
    countDazes(ride);
}

// The original does it while it poses the figures (RR_ridersAnimate): with one view here, on a split screen before the
// next step, which comes to the same.
void countDazes(Ride& ride) {
    for (auto [id, rider] : ride.world.riders) {
        if (rider.body.blind_time != 0 || rider.body.stun_time != 0) {
            rider.body.daze_timer += ride.length.seconds;
        }
    }
}
