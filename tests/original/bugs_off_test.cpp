// What the switches of the original's bugs do: with one off, only what it is about differs from the
// original, in the same races.
#include "bike_variations.hpp"
#include "calls.hpp"
#include "game/physics/bike.hpp"

int main() {
    const std::vector<CallCheck> checks = {
        // The rear end (4) is looked for by its own direction now. That now and then changes the rear wheel
        // (1) too: its search starts at the triangle that the rear end found, and if that one was looked for
        // and found nothing, the wheel isn't looked for. The rest of the bike stays the same.
        {.function = "RR_bikeFindGround",
         .ours = [](Call& call) {
             skipOnVehicle(call);
             RR_bikeFindGround(call.ride(), call.bike(0));
         },
         .without = OriginalBug::REAR_GROUND_TEST,
         .may_differ = {"bike obj[4].", "bike depth[4]", "bike obj[1].", "bike depth[1]", "bike wheel[1].normal_axis"}},
        {.function = "RR_bikeReset",
         .ours = [](Call& call) { RR_bikeReset(call.ride(), call.bike(0), call.kind(call.bike(0))); },
         .without = OriginalBug::LONG_SLIDE_AFTER_RESET,
         .may_differ = {"bike params.max_slide_time"}},
        // At the start of a race the original has it right.
        {.function = "RR_bikeInit",
         .ours = [](Call& call) {
             call.owner(call.bike(0)).bike = bikeId(call.integer(2));
             call.bike(0).racer = {call.raw(1), 1};
             RR_bikeInit(call.ride(), call.bike(0), call.kind(call.bike(0)), false);
         },
         .without = OriginalBug::LONG_SLIDE_AFTER_RESET},
    };
    return runCallTest("bugs_off_test", checks);
}
