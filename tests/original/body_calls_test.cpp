// The rigid bodies: ours against the original's body.c.
#include "calls.hpp"
#include "game/physics/body.hpp"

namespace {

void changeBody(Call& call, Random& random) {
    Body& body = call.body(0);
    vary(random, body.pos, 20);
    vary(random, body.vel, 30);
    vary(random, body.accel, 20);
    vary(random, body.ang_vel, 3);
    vary(random, body.ang_mom, 200);
    vary(random, body.force, 4000);
    vary(random, body.torque, 2000);
    vary(random, body.impulse, 1000);
    vary(random, body.ang_impulse, 200);
    const int kind = RR_randI(random, 20);
    if (kind == 0) {
        body.vel = RR_vec3Scale(body.vel, 100);  // over the limit
    } else if (kind == 1) {
        body.pos = RR_vec3Scale(body.pos, 100);
    } else if (kind == 2) {
        body.vel = RR_vec3Scale(body.vel, 0.001f);  // almost at rest
        body.ang_mom = RR_vec3Scale(body.ang_mom, 0.001f);
    }
    body.at_rest = RR_randI(random, 6) == 0;
    body.no_rest = RR_randI(random, 3) == 0;
}

}  // namespace

int main() {
    return runCallTest("body_calls_test", {
        {.function = "RR_bodyClearForces", .ours = [](Call& call) { RR_bodyClearForces(call.body(0)); }},
        {.function = "RR_bodyClearImpulses", .ours = [](Call& call) { RR_bodyClearImpulses(call.body(0)); }},
        {.function = "RR_bodyPredictLinear",
         .ours = [](Call& call) { call.result(RR_bodyPredictLinear(call.body(0), call.ride().length)); },
         .variations = 2,
         .vary = changeBody},
        {.function = "RR_bodyPredictAngular",
         .ours = [](Call& call) { RR_bodyPredictAngular(call.body(0), call.ride().length); },
         .variations = 2,
         .vary = changeBody},
        {.function = "RR_bodyIntegrateLinear",
         .ours = [](Call& call) { call.result(RR_bodyIntegrateLinear(call.body(0), call.ride().length)); },
         .variations = 2,
         .vary = changeBody},
        {.function = "RR_bodyIntegrateAngular",
         .ours = [](Call& call) { RR_bodyIntegrateAngular(call.body(0), call.ride().length); },
         .variations = 2,
         .vary = changeBody},
        {.function = "RR_bodyStepDelta", .ours = [](Call& call) { RR_bodyStepDelta(call.body(0)); }},
        {.function = "RR_vec3AddMaxLength",
         .ours = [](Call& call) { call.vec3(2) = RR_vec3AddMaxLength(call.vec3(0), call.vec3(1)); },
         .variations = 1,
         .vary = [](Call& call, Random& random) {
             vary(random, call.vec3(0), 100);
             vary(random, call.vec3(1), 100);
         }},
    });
}
