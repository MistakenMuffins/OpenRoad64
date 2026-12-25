// Setting a bike up, its axes and the ground below it: ours against the original's bike.c.
#include "calls.hpp"
#include "game/physics/bike.hpp"

namespace {

void moveBike(Call& call, Random& random) {
    Bike& bike = call.bike(0);
    Body& body = bike.body;
    const float distance = RR_randI(random, 4) == 0 ? 300.0f : 3.0f;
    const Vec3f step = {RR_randF(random, 2 * distance) - distance, RR_randF(random, 2 * distance) - distance, RR_randF(random, 6) - 3};
    body.pos_next = RR_vec3Add(body.pos_next, step);
    vary(random, body.ang_vel, 2);
    vary(random, body.vel_next, 5);
    vary(random, body.euler_next.z, 1);
    vary(random, bike.terrain_pitch, 0.5f);
    for (BikeWheel& wheel : bike.wheel) {
        wheel.pos_next = RR_vec3Add(wheel.pos_next, step);
        vary(random, wheel.normal_axis, 0.3f);
        wheel.state = static_cast<WheelState>(RR_randI(random, 4));
    }
    bike.front_pos = RR_vec3Add(bike.front_pos, step);
    bike.rear_pos = RR_vec3Add(bike.rear_pos, step);
    vary(random, bike.front_arm, 0.5f);
    vary(random, bike.rear_arm, 0.5f);
    bike.state = static_cast<BikeState>(RR_randI(random, 14));
    bike.water_depth = RR_randI(random, 3) == 0 ? RR_randF(random, 2) : 0;
    bike.hop_step = RR_randI(random, 4) == 0 ? RR_randI(random, 4) : 0;
    bike.off_world = RR_randI(random, 12) == 0;
    for (int i = 0; i < static_cast<int>(BIKE_POINT_COUNT); i++) {
        bike.on_top.values[i] = RR_randI(random, 5) == 0;
        bike.top.values[i] = body.pos_next.z + RR_randF(random, 4) - 2;
    }
}

void changeRules(Call& call, Random& random) {
    call.world().rules.level = static_cast<RaceLevel>(RR_randI(random, 8));
    call.world().rules.mode = static_cast<GameMode>(RR_randI(random, 8));
    call.bike(0).health = RR_randF(random, 100);
}

bool isCop(Call& call, u32 racer) {
    Cpu& cpu = call.memory().console().cpu;
    return cpu.read16(cpu.read32(call.memory().racerAddress(static_cast<int>(racer)) + at::Racer::info.offset) + at::RacerInfo::is_cop.offset) != 0;
}

// Later, with the traffic.
void skipOnVehicle(Call& call) {
    for (u32 i = 0; i < BIKE_POINT_COUNT; i++) {
        if (call.memory().console().cpu.read32(call.raw(0) + at::Bike::vehicle_under.offset + 4 * i) != 0) {
            call.skip("on a vehicle");
        }
    }
}

}  // namespace

int main() {
    return runCallTest("bike_calls_test", {
        {.function = "RR_bikeUpdateAxes",
         .ours = [](Call& call) { RR_bikeUpdateAxes(call.bike(0)); },
         .variations = 2,
         .vary = moveBike},
        {.function = "RR_bikeFindGround",
         .ours = [](Call& call) {
             skipOnVehicle(call);
             RR_bikeFindGround(call.ride(), call.bike(0));
         },
         .variations = 3,
         .vary = moveBike},
        {.function = "RR_bikeReset",
         .ours = [](Call& call) { RR_bikeReset(call.ride(), call.bike(0), call.kind(call.bike(0))); },
         .variations = 20,
         .vary = changeRules},
        {.function = "RR_bikeInit",
         .ours = [](Call& call) {
             // The original sets the kind and whose bike it is itself; our rider already has both by then.
             call.owner(call.bike(0)).bike = bikeId(call.integer(2));
             call.bike(0).racer = {call.raw(1), 1};
             RR_bikeInit(call.ride(), call.bike(0), call.kind(call.bike(0)), isCop(call, call.raw(1)));
         }},
        {.function = "RR_bikePlace",
         .ours = [](Call& call) { RR_bikePlace(call.ride(), call.bike(0), call.vec2(1), call.real(2), call.real(3)); },
         .variations = 40,
         .vary = [](Call& call, Random& random) {
             vary(random, call.vec2(1).x, 100);
             vary(random, call.vec2(1).y, 100);
         }},
    });
}
