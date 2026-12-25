// What the switches of the original's bugs in the forces on bikes and riders do: with one off, only what it
// is about differs from the original.
#include "../check_test.hpp"
#include "forces_variations.hpp"
#include "game/core/float_mode.hpp"
#include "game/physics/bike_controls.hpp"
#include "game/physics/bike_step.hpp"
#include "game/physics/forces.hpp"
#include "game/physics/rider_step.hpp"

namespace {

using Members = std::vector<std::string>;

template <typename Function>
CallCheck forBike(const char* name, Function function, OriginalBug bug, Members may_differ) {
    return {.function = name,
            .ours = [function](Call& call) { function(call.ride(), call.bike(0)); },
            .variations = 10,
            .vary = inThisState,
            .without = bug,
            .may_differ = std::move(may_differ)};
}

CallCheck forRollForces(OriginalBug bug, Members may_differ) {
    return {.function = "RR_bikeWheelRollForces",
            .ours = [](Call& call) { RR_bikeWheelRollForces(call.ride(), call.bike(0), call.wheel(1)); },
            .variations = 10,
            .vary = anyWheelForce,
            .only_every = 5,
            .without = bug,
            .may_differ = std::move(may_differ)};
}

CallCheck forGroundForces(OriginalBug bug) {
    return {.function = "RR_riderGroundForces",
            .ours = [](Call& call) { RR_riderGroundForces(call.ride(), call.rider(0)); },
            .without = bug,
            .may_differ = {"rider body.force", "rider body.torque"}};
}

// How many of 2 seconds the rear wheel spins when somebody who stands gives full throttle. Our code alone rides.
float spinAtStart(const OriginalGame& game, int bike, bool with_brake, bool with_bug) {
    OriginalRace race(game, {.name = "standing start", .track = 0, .bike = bike, .riders = 1, .police = 0});
    race.drive = [] { return Controller{}; };
    race.start();
    for (int i = 0; i < 6 * race.setup().frames_per_second; i++) {
        race.step();
    }
    const ConsoleFloats float_mode;
    RaceCopy copy = race.memory().makeCopy();
    race.memory().read(copy);
    World& world = copy.world;
    world.bugs = OriginalBugs::defaults(BugScope::IN_RACE);
    world.bugs.set(OriginalBug::NO_BURNOUT_FROM_STANDING, with_bug);
    ::Rider& rider = *world.riders.find({0, 1});
    std::vector<RideEvent> events;
    Ride ride(world, race.memory().map(), race.memory().stepLength(), events);
    RiderInput input;
    input.throttle = 255;
    input.buttons.set(RideButton::BRAKE, with_brake);
    float seconds = 0;
    bool has_started = false;
    for (int i = 0; i < 2 * race.setup().frames_per_second; i++) {
        RR_bikeForces(ride, rider.machine);
        RR_riderGravityDrag(ride, rider.body);
        RR_bikeApplyControls(ride, rider, RR_racerPlayerControls(rider, input));
        RR_bikeUpdate(ride, rider.machine);
        RR_riderUpdate(ride, rider);
        seconds += rider.machine.wheel[WheelPlace::REAR].state == WheelState::SLIDING ? ride.length.seconds : 0;
        has_started = has_started || rider.machine.body.speed > 5;
    }
    std::printf("bike %d %s%s: spins for %.2f s, then %.1f m/s, state %d\n", bike, with_brake ? "held by the brake, " : "", with_bug ? "with the bug" : "without it",
                seconds, rider.machine.body.speed, static_cast<int>(rider.machine.state));
    expect(has_started != with_brake && rider.body.on_bike, with_brake ? "the brake holds the bike" : "the bike rides off");
    return seconds;
}

void testStandingStart() {
    const std::shared_ptr<const OriginalGame> game = originalGameForTests();
    if (!game) {
        return;
    }
    float with_bug = 0;
    float without = 0;
    for (const int bike : {0, 9, 14, 25}) {
        for (const bool with_brake : {false, true}) {
            with_bug += spinAtStart(*game, bike, with_brake, true);
            without += spinAtStart(*game, bike, with_brake, false);
        }
    }
    expect(with_bug == 0, "in the original no rear wheel spins at the start");
    expect(without > 0, "without that bug it does, against the brake");
}

}  // namespace

int main() {
    testStandingStart();
    // A function can only be compared once in each run, so there are four of them, with only some of the races.
    std::vector<RaceSetup> races;
    for (const RaceSetup& race : standardRaces()) {
        if (race.name == "wild" || race.name == "dawdler" || race.name == "insanity, with traffic") {
            races.push_back(race);
        }
    }
    const Members catches = {"].force", "random seed"};
    const std::vector<CallCheck> runs[] = {
        {
            // Its other loads can also be too much for the tires.
            {.function = "RR_bikeForcesRiding",
             .ours = [](Call& call) { RR_bikeForcesRiding(call.ride(), call.bike(0)); },
             .without = OriginalBug::FRONT_LOAD_ON_SLOPES,
             .may_differ = {"].force", "].sliding_fract", "].slide_timer"}},
            forBike("RR_bikeForcesSliding", RR_bikeForcesSliding, OriginalBug::STRONG_PULL_BECOMES_PUSH, {"].force"}),
            forBike("RR_bikeForcesRearSlide", RR_bikeForcesRearSlide, OriginalBug::SLIDES_CATCH_ANYWHERE, catches),
            forBike("RR_bikeForcesFrontSlide", RR_bikeForcesFrontSlide, OriginalBug::SLIDES_CATCH_ANYWHERE, catches),
            // It can stay where it is, or start.
            forBike("RR_bikeForcesStopped", RR_bikeForcesStopped, OriginalBug::STANDING_BRAKE_TOO_STRONG,
                    {"body.force", "body.torque", "body.vel", "body.speed", "body.flags", "].new_state", "].vel", "].speed_next", "].omega"}),
            forBike("RR_bikeForcesBurnout", RR_bikeForcesBurnout, OriginalBug::LEANING_BURNOUT_PUSH, {"].force"}),
            forRollForces(OriginalBug::OVERLOADED_TIRES_HOLD, {"].new_state", "].sliding_fract", "].slide_timer", "].force", "bike wheel_force"}),
            {.function = "RR_bikeWheelSlideEnd",
             .ours = [](Call& call) { RR_bikeWheelSlideEnd(call.ride(), call.bike(0), call.wheel(1)); },
             .variations = 20,
             .vary = anyWheelForce,
             .without = OriginalBug::SLIDE_END_ON_SLOPES,
             .may_differ = {"].new_state", "].omega", "].sliding_fract", "].jammed", "].jam_timer"}},
            forGroundForces(OriginalBug::RIDERS_SLIDE_AS_ON_ROAD),
            {.function = "RR_bikeRiderGetOff",
             .ours = [](Call& call) { RR_bikeRiderGetOff(call.ride(), *call.world().riders.find(call.rider(1).racer)); },
             .without = OriginalBug::FALLING_CHANGES_SPIN,
             .may_differ = {"rider body.ang_mom"}},
        },
        {
            forBike("RR_bikeForcesStopped", RR_bikeForcesStopped, OriginalBug::NO_BURNOUT_FROM_STANDING, {"bike wheel[1].new_state"}),
            forBike("RR_bikeForcesBurnout", RR_bikeForcesBurnout, OriginalBug::LEANING_BURNOUT_SIDE_SIGN, {"bike wheel[0].force"}),
            forRollForces(OriginalBug::SLIPPING_TIRES_TURN_LESS, {"bike wheel_force"}),
            forGroundForces(OriginalBug::RIDERS_PITCH_HARDER),
        },
        {
            forBike("RR_bikeForcesBurnout", RR_bikeForcesBurnout, OriginalBug::BURNOUT_SIDE_FORCE, {"bike wheel[0].force"}),
            forRollForces(OriginalBug::SLIPPING_TIRES_CARRY_LESS, {"].force"}),
        },
        {
            forBike("RR_bikeForcesBurnout", RR_bikeForcesBurnout, OriginalBug::STRONG_PULL_BECOMES_PUSH, {"].force"}),
        },
    };
    int failed = finishTest("standing start");
    for (const std::vector<CallCheck>& run : runs) {
        failed += runCallTest("forces_bugs_off_test", run, races);
    }
    return failed == 0 ? 0 : 1;
}
