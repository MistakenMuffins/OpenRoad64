// The forces on a bike: ours against the original's contact.c, and the parts of bike.c about the tires, the
// engine and the brake.
#include "forces_variations.hpp"
#include "game/physics/forces.hpp"

namespace {

template <typename Function>
CallCheck forState(const char* name, Function function, int variations) {
    return {.function = name, .ours = [function](Call& call) { function(call.ride(), call.bike(0)); }, .variations = variations, .vary = inThisState};
}

}  // namespace

int main() {
    return runCallTest("forces_calls_test", {
        {.function = "RR_bikeForces",
         .ours = [](Call& call) { RR_bikeForces(call.ride(), call.bike(0)); },
         .variations = 12,
         .vary = inAnyState,
         .only_every = 3},
        forState("RR_bikeForcesStopped", RR_bikeForcesStopped, 6),
        forState("RR_bikeForcesRiding", RR_bikeForcesRiding, 3),
        forState("RR_bikeForcesRearSlide", RR_bikeForcesRearSlide, 20),
        forState("RR_bikeForcesFrontSlide", RR_bikeForcesFrontSlide, 20),
        forState("RR_bikeForcesSliding", RR_bikeForcesSliding, 20),
        forState("RR_bikeForcesBurnout", RR_bikeForcesBurnout, 20),
        forState("RR_bikeForcesWheelie", RR_bikeForcesWheelie, 10),
        forState("RR_bikeForcesStoppie", RR_bikeForcesStoppie, 20),
        forState("RR_bikeForcesWheelieSlide", RR_bikeForcesWheelieSlide, 50),
        forState("RR_bikeForcesStoppieSlide", RR_bikeForcesStoppieSlide, 50),
        forState("RR_bikeForcesDown", RR_bikeForcesDown, 5),
        {.function = "RR_groundSpringForce",
         .ours = [](Call& call) { call.result(RR_groundSpringForce(call.ride(), call.realFirst(0), call.vec3(1), call.real(2))); },
         .only_every = 5},

        {.function = "RR_bikeBrakeTorque",
         .ours = [](Call& call) { call.result(RR_bikeBrakeTorque(call.bike(0))); },
         .variations = 3,
         .vary = inThisState,
         .only_every = 5},
        {.function = "RR_bikeEngineTorque",
         .ours = [](Call& call) { call.result(RR_bikeEngineTorque(call.bike(0))); },
         .variations = 10,
         .vary = inThisState,
         .only_every = 5},
        {.function = "RR_bikeDriveForce",
         .ours = [](Call& call) { call.result(RR_bikeDriveForce(call.bike(0))); },
         .variations = 3,
         .vary = inThisState,
         .only_every = 5},
        {.function = "RR_bikeClearForces", .ours = [](Call& call) { RR_bikeClearForces(call.bike(0)); }, .only_every = 5},
        {.function = "RR_bikeWheelAddForce",
         .ours = [](Call& call) { RR_bikeWheelAddForce(call.bike(0), call.wheel(1)); },
         .variations = 1,
         .vary = anyWheelForce,
         .only_every = 5},
        {.function = "RR_bikeWheelAddTorque",
         .ours = [](Call& call) { RR_bikeWheelAddTorque(call.bike(0), call.wheel(1)); },
         .variations = 1,
         .vary = anyWheelForce,
         .only_every = 5},
        {.function = "RR_bikeWheelGrip",
         .ours = [](Call& call) {
             const TireGrip grip = RR_bikeWheelGrip(call.ride(), call.bike(0), call.wheel(1));
             call.number(2) = grip.force;
             call.number(3) = grip.limit;
             call.result(grip.friction);
         },
         .variations = 4,
         .vary = anyWheelForce,
         .only_every = 5},
        {.function = "RR_bikeWheelRollForces",
         .ours = [](Call& call) { RR_bikeWheelRollForces(call.ride(), call.bike(0), call.wheel(1)); },
         .variations = 8,
         .vary = anyWheelForce,
         .only_every = 5},
        {.function = "RR_bikeWheelSlideEnd",
         .ours = [](Call& call) { RR_bikeWheelSlideEnd(call.ride(), call.bike(0), call.wheel(1)); },
         .variations = 20,
         .vary = anyWheelForce},
        {.function = "RR_bodyInertiaAbout",
         .ours = [](Call& call) { call.result(RR_bodyInertiaAbout(call.body(0), call.vec3(1), (call.integer(2) & 0xFFFF) != 0)); },
         .only_every = 10},
    });
}
