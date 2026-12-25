// What the switches of the original's bugs in the bike's step do: with one off, only what it is about differs from
// the original.
#include <cstdio>

#include "../check_test.hpp"
#include "bike_variations.hpp"
#include "game/core/float_mode.hpp"
#include "game/physics/bike_contacts.hpp"
#include "game/physics/bike_step.hpp"

namespace {

void varyBike(Call& call, Random& random) {
    varyRiding(random, call.bike(0));
    varyPlace(random, call.bike(0));
}

void varyBank(Call& call, Random& random) {
    Bike& bike = call.bike(0);
    bike.bank_angle = between(random, -1.5f, 1.5f);
    bike.sin_bank_angle = consoleSin(bike.bank_angle);
    bike.cos_bank_angle = consoleCos(bike.bank_angle);
}

void varyStanding(Call& call, Random& random) {
    varyBike(call, random);
    call.bike(0).state = BikeState::STOPPED;
}

// The only pushes that the bug makes too weak.
bool isPushedRight(const Bike& bike) {
    return bike.state == BikeState::STOPPED && RR_vec3Dot(bike.normal_axis, bike.body.ang_impulse) <= -bike.body.params.inertia.z * 1.5f;
}

// How far a standing bike turns to the left in a tenth of a second after a push from the side.
float turnFrom(OriginalRace& race, float push, bool with_bug) {
    const ConsoleFloats float_mode;
    RaceCopy copy = race.memory().makeCopy();
    race.memory().read(copy);
    World& world = copy.world;
    world.bugs = OriginalBugs::defaults(BugScope::IN_RACE);
    world.bugs.set(OriginalBug::STANDING_SPIN_ONE_WAY, with_bug);
    Bike& bike = world.riders.find({0, 1})->machine;
    std::vector<RideEvent> events;
    Ride ride(world, race.memory().map(), race.memory().stepLength(), events);
    expect(bike.state == BikeState::STOPPED, "it stands");
    bike.body.ang_impulse = RR_vec3Scale(bike.normal_axis, push * bike.body.params.inertia.z);
    const float before = bike.body.euler.z;
    RR_bikeUpdate(ride, bike);
    return RR_angleDiff(bike.body.euler.z, before);
}

void testStandingSpin() {
    const std::shared_ptr<const OriginalGame> game = originalGameForTests();
    if (!game) {
        return;
    }
    OriginalRace race(*game, {.name = "standing", .riders = 1, .police = 0});
    race.drive = [] { return Controller{}; };
    race.start();
    for (int i = 0; i < 2 * race.setup().frames_per_second; i++) {
        race.step();
    }
    const float turns[] = {turnFrom(race, 4, true), turnFrom(race, -4, true), turnFrom(race, 4, false), turnFrom(race, -4, false)};
    std::printf("a standing bike pushed left and right turns by %g and %g, without the bug by %g and %g\n", turns[0], turns[1], turns[2], turns[3]);
    expect(turns[0] > 0 && turns[1] == 0, "in the original only to the left");
    expect(turns[2] == turns[0] && turns[3] < 0, "without the bug to both sides");
}

}  // namespace

int main() {
    testStandingSpin();
    // Without RR_bikeUpdate, which calls them: else they wouldn't be varied.
    const int parts = runCallTest("bike_bugs_off_test, parts", {
        {.function = "RR_bikeGroundContacts",
         .ours = [](Call& call) {
             skipOnVehicle(call);
             RR_bikeGroundContacts(call.ride(), call.bike(0));
         },
         .variations = 2,
         .vary = varyBike,
         .without = OriginalBug::HITS_WITHOUT_FRICTION,
         .may_differ = {"bike body.impulse", "bike body.ang_impulse"}},
        {.function = "RR_bikeUpdateLeanLimits",
         .ours = [](Call& call) { RR_bikeUpdateLeanLimits(call.ride(), call.bike(0)); },
         .variations = 4,
         .vary = varyBank,
         .without = OriginalBug::STEEP_GROUND_LEAN,
         .may_differ = {"bike safe_center", "bike safe_angle", "bike max_turn_angle"}},
        {.function = "RR_bikeUpdateState",
         .ours = [](Call& call) { RR_bikeUpdateState(call.ride(), call.bike(0)); },
         .variations = 2,
         .vary = varyBike,
         .without = OriginalBug::JAMS_END_EARLY,
         .may_differ = {"].jam_timer", "].jammed"}},
    });
    const int whole = runCallTest("bike_bugs_off_test", {
        // Everything about the bike differs after such a push, and nothing after any other.
        {.function = "RR_bikeUpdate",
         .ours = [](Call& call) {
             skipOnVehicle(call);
             if (isPushedRight(call.bike(0))) {
                 call.skip("pushed to the right");
             }
             RR_bikeUpdate(call.ride(), call.bike(0));
         },
         .variations = 2,
         .vary = varyStanding,
         .without = OriginalBug::STANDING_SPIN_ONE_WAY},
    });
    return finishTest("bike_bugs_off_test, by hand") == 0 && parts == 0 && whole == 0 ? 0 : 1;
}
