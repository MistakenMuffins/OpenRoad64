#include "game/race/race_step.hpp"

#include <algorithm>
#include <cmath>

#include "game/core/angles.hpp"
#include "game/core/float_mode.hpp"
#include "game/core/numbers.hpp"
#include "game/physics/bike_step.hpp"
#include "game/physics/collisions.hpp"
#include "game/physics/forces.hpp"
#include "game/physics/rider_step.hpp"
#include "game/race/put_back.hpp"
#include "game/race/race.hpp"
#include "game/race/racer_info.hpp"
#include "game/race/rules.hpp"

bool startRace(World& world, const TextId& track, std::span<const NewRider> riders) {
    const auto has_bike = [&](const NewRider& rider) { return world.content.bikes.find(rider.bike) != nullptr; };
    if (!std::ranges::all_of(riders, has_bike) || !startRace(world, track)) {
        return false;
    }
    world.riders = {};  // so that the IDs begin at 0 again
    for (const NewRider& rider : riders) {
        const RiderId id = addRider(world, rider.name, rider.bike, rider.control);
        world.riders.find(id)->figure = rider.figure;
    }
    return true;
}

// From RR_raceUpdate in the decomp's src/race/race_frame.c. Props, vehicles and pickups move at the end of it, once
// they are here.
void stepRace(World& world, const WorldMap& map, std::span<const RiderInput> inputs, std::vector<RideEvent>& events) {
    const ConsoleFloats float_mode;
    Ride ride(world, map, makeStepLength(world.rules.stepSeconds()), events);
    world.step++;
    beginRaceStep(ride);
    collideAndPush(ride);
    for (auto [id, rider] : world.riders) {
        if (rider.is_active) {
            driveRider(ride, rider, id.index < inputs.size() ? inputs[id.index] : RiderInput{});
        }
    }
    moveRiders(ride);
    endRaceStep(ride);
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
        RR_bikeForces(ride, rider.machine);
        RR_riderGravityDrag(ride, rider.body);
    }
}

void driveRider(Ride& ride, Rider& rider, const RiderInput& input) {
    // Later, for the computer's riders: RR_cpuDrive, and RR_racerRunControls after the finish.
    if (!rider.info.finished) {
        RR_racerFollowPath(ride, rider);
    }
    applyControls(ride, rider, RR_racerPlayerControls(rider, input));
}

void applyControls(Ride& ride, Rider& rider, RideControls controls) {
    filterControls(ride, rider, controls);
    if (rider.body.daze_timer != 0) {
        RR_racerControlsRelease(rider, controls);
    }
    RR_bikeApplyControls(ride, rider, controls);
}

void moveRiders(Ride& ride) {
    ride.world.race.can_put_back = true;  // one rider a step
    for (auto [id, rider] : ride.world.riders) {
        if (rider.is_active) {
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

namespace {

// The sharpest bend of the riders' line in the next `dist` metres: 1 / radius.
float sharpestBend(const TrackPath& path, int seg, float dist) {
    float sharpest = 0;
    for (; seg < path.segCount() && dist > 0; seg++) {
        const PathSeg& piece = path.segs[static_cast<std::size_t>(seg)];
        if (piece.radius != 0) {
            sharpest = std::max(sharpest, 1 / std::fabs(piece.radius));
        }
        dist -= RR_vec2Distance(piece.curve.a, piece.curve.b);
    }
    return sharpest;
}

}  // namespace

RiderInput roadInput(const World& world, const Rider& rider, float offset) {
    constexpr float FULL_STICK = 80;
    constexpr float STICK_FOR_ANGLE = 250;
    constexpr float AIM_AHEAD = 0.7f;    // seconds
    constexpr float LEAST_AHEAD = 8;     // metres
    constexpr float GRIP = 0.9f;         // of its weight, that a bend may cost
    constexpr float BRAKE_AHEAD = 2;     // seconds
    RiderInput input;
    const TrackKind* const track = world.content.tracks.find(world.track);
    if (track == nullptr || !track->path || track->path->segs.empty()) {
        return input;
    }
    const TrackPath& path = *track->path;
    const Body& body = rider.machine.body;
    // The road's middle a little further on, and from there to the side.
    const float ahead = std::max(body.speed * AIM_AHEAD, LEAST_AHEAD);
    int node = 0;
    float t = 0;
    RR_racerInfoPlaceAt(path, rider.info.t * rider.info.node_length + ahead, rider.info, node, t);
    const Bezier2 curve = path.nodeCurve(node);
    const Vec2f middle = RR_bezier2Point(curve, t);
    const Vec2f along = RR_bezier2Tangent(curve, t);
    const Vec2f way = {middle.x + along.y * offset - body.pos.x, middle.y - along.x * offset - body.pos.y};
    const float turn = RR_angleDiff(RR_angleWrap(RR_atan2Fast(way.y, way.x)), body.euler.z);
    input.steer = static_cast<std::int8_t>(RR_clampF(-turn * STICK_FOR_ANGLE, -FULL_STICK, FULL_STICK));
    const float bend = sharpestBend(path, rider.path.seg, body.speed * BRAKE_AHEAD);
    const float most_speed_sq = GRIP * world.content.ride_tuning.gravity / std::max(bend, 0.001f);
    const float speed_sq = body.speed * body.speed;
    input.throttle = speed_sq < most_speed_sq ? 255 : 0;
    input.buttons.set(RideButton::BRAKE, speed_sq > most_speed_sq * 1.3f);
    return input;
}

RiderInput computerInput(const World& world, const Rider& rider) {
    constexpr std::uint32_t LANES = 5;
    constexpr float LANE_WIDTH = 2;
    const std::uint32_t lane = rider.machine.racer.index % LANES;
    return roadInput(world, rider, (static_cast<float>(lane) - (LANES - 1) / 2.0f) * LANE_WIDTH);
}

void stepOnline(World& world, const WorldMap& map, std::span<const RiderInput> players, std::vector<RideEvent>& events) {
    std::vector<RiderInput> inputs(players.begin(), players.end());
    inputs.resize(std::max<std::size_t>(inputs.size(), world.riders.slotCount()));
    {
        const ConsoleFloats float_mode;
        for (const auto [id, rider] : world.riders) {
            if (rider.control == RiderControl::COMPUTER) {
                inputs[id.index] = computerInput(world, rider);
            }
        }
    }
    stepRace(world, map, inputs, events);
}
