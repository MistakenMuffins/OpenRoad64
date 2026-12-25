// One step of a bike: ours against the original's bike.c.
#include "bike_variations.hpp"
#include "game/physics/bike_step.hpp"

namespace {

void varyBike(Call& call, Random& random) {
    varyRiding(random, call.bike(0));
    varyPlace(random, call.bike(0));
}

void varySpin(Call& call, Random& random) {
    Bike& bike = call.bike(0);
    varyBike(call, random);
    if (chance(random, 20)) {
        bike.body.ang_mom = RR_vec3Scale(bike.body.ang_mom, 20);
    }
}

void varyLean(Call& call, Random& random) {
    Bike& bike = call.bike(0);
    varyRiding(random, bike);
    bike.bank_angle = between(random, -PI, PI);
    bike.sin_bank_angle = consoleSin(bike.bank_angle);
    bike.cos_bank_angle = consoleCos(bike.bank_angle);
    bike.grip = between(random, 0.2f, 3);
    call.world().rules.level = static_cast<RaceLevel>(RR_randI(random, 8));
}

// Also the start, when the engines are off.
void varyStart(Call& call, Random& random) {
    varyBike(call, random);
    call.world().phase_seconds = between(random, 0, 2);
}

// Now and then so fast, or pushed so hard, that the bike crashes from it.
void varyStep(Call& call, Random& random) {
    varyStart(call, random);
    Body& body = call.bike(0).body;
    if (chance(random, 4)) {
        body.vel = RR_vec3Scale(body.vel, between(random, 2, 60));
    }
    if (chance(random, 4)) {
        body.force = RR_vec3Scale(body.force, between(random, 10, 1000));
    }
}

}  // namespace

int main() {
    const auto turning = [](const char* name, void (*function)(Bike&, const StepLength&)) {
        return CallCheck{.function = name,
                         .ours = [function](Call& call) { function(call.bike(0), call.ride().length); },
                         .variations = 5,
                         .vary = varySpin};
    };
    const auto aligning = [](const char* name, void (*function)(Bike&)) {
        return CallCheck{.function = name, .ours = [function](Call& call) { function(call.bike(0)); }, .variations = 20, .vary = varyBike};
    };
    // A call is only varied when nothing else that is compared here has made it. So whoever is called by others gets
    // a run without them.
    const int parts = runCallTest("bike_step_calls_test, parts", {
        turning("RR_bikeIntegrateAngular", RR_bikeIntegrateAngular),
        turning("RR_bikeIntegrateAngularSlow", RR_bikeIntegrateAngularSlow),
        turning("RR_bikeIntegrateAngularSkid", RR_bikeIntegrateAngularSkid),
        turning("RR_bikeIntegrateAngularGrip", RR_bikeIntegrateAngularGrip),
        aligning("RR_bikePitchToGround", RR_bikePitchToGround),
        aligning("RR_bikeAlignToTravel", [](Bike& bike) { RR_bikeAlignToTravel(bike); }),
        aligning("RR_bikeWheelieAlign", [](Bike& bike) { RR_bikeWheelieAlign(bike); }),
        {.function = "RR_bikeYawToVelocity",
         .ours = [](Call& call) { RR_bikeYawToVelocity(call.bike(0), call.real(1)); },
         .variations = 2,
         .vary = varyBike},
        {.function = "RR_bikeWheelSpinUpdate",
         .ours = [](Call& call) { RR_bikeWheelSpinUpdate(call.bike(0), call.wheel(1), call.ride().length); },
         .variations = 3,
         .vary = varyBike},
        {.function = "RR_bikeWheelStartSlide", .ours = [](Call& call) { RR_bikeWheelStartSlide(call.wheel(0)); }},
        {.function = "RR_bikeWheelUpdateGrip",
         .ours = [](Call& call) { RR_bikeWheelUpdateGrip(call.ride(), call.bike(0), call.wheel(1)); },
         .variations = 3,
         .vary = varyBike},
        {.function = "RR_bikeUpdateState",
         .ours = [](Call& call) { RR_bikeUpdateState(call.ride(), call.bike(0)); },
         .variations = 6,
         .vary = varyStart},
        {.function = "RR_bikeUpdateLeanLimits",
         .ours = [](Call& call) { RR_bikeUpdateLeanLimits(call.ride(), call.bike(0)); },
         .variations = 4,
         .vary = varyLean},
    });
    const int whole = runCallTest("bike_step_calls_test", {
        {.function = "RR_bikeUpdate",
         .ours = [](Call& call) {
             skipOnVehicle(call);
             RR_bikeUpdate(call.ride(), call.bike(0));
         },
         .variations = 6,
         .vary = varyStep},
    });
    return parts == 0 && whole == 0 ? 0 : 1;
}
