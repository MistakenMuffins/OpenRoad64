// A bike and the ground, and crashes: ours against the original's bike.c.
#include <cstdio>

#include "bike_variations.hpp"
#include "game/core/float_mode.hpp"
#include "game/physics/bike_contacts.hpp"

namespace {

void varyBike(Call& call, Random& random) {
    varyRiding(random, call.bike(0));
    varyPlace(random, call.bike(0));
}

void varyContact(Call& call, Random& random) {
    Body& body = call.body(0);
    vary(random, body.vel, 10);
    vary(random, body.vel_next, 10);
    vary(random, body.ang_vel, 3);
    vary(random, body.ang_vel_next, 3);
    body.speed = between(random, 0, 40);
    vary(random, call.vec3(1), 0.5f);
    vary(random, call.vec3(2), 0.5f);
}

// Who hit whom, in every combination.
void varyBlame(Call& call, Random& random) {
    ::Rider& rider = call.racer(0);
    const RiderId self = rider.machine.racer;
    const RiderId others[] = {{}, self, {(self.index + 1) % 8, 1}, {(self.index + 2) % 8, 1}};
    rider.machine.blame = {others[RR_randI(random, 4)], others[RR_randI(random, 4)], 3, RR_randI(random, 5)};
}

// The original never calls it.
bool testAngleQuadrant() {
    const std::shared_ptr<const OriginalGame> game = originalGameForTests();
    if (!game) {
        return true;
    }
    OriginalRace race(*game, {.name = "none"});
    race.start();
    int differences = 0;
    constexpr int STEPS = 2000;
    for (int i = -STEPS; i <= STEPS; i++) {
        const float angle = PI * static_cast<float>(i) / STEPS;
        const int original = static_cast<s16>(race.console().callInt("RR_angleQuadrant", angle));
        differences += original != RR_angleQuadrant(angle);
    }
    std::printf("%-32s %8d calls by hand: %d differences\n", "RR_angleQuadrant", 2 * STEPS + 1, differences);
    return differences == 0;
}

// With the next step's place and speed, which no call in a race asks this one for.
bool testNextContactImpulse() {
    const std::shared_ptr<const OriginalGame> game = originalGameForTests();
    if (!game) {
        return true;
    }
    OriginalRace race(*game, {.name = "by hand"});
    race.start();
    for (int i = 0; i < 5 * race.setup().frames_per_second; i++) {
        race.step();
    }
    constexpr int TIMES = 5000;
    constexpr u32 NORMAL = Console::SCRATCH, ARM = NORMAL + 12;
    GameMemory& memory = race.memory();
    Cpu& cpu = race.console().cpu;
    const u32 address = cpu.read32(memory.racerAddress(0) + at::Racer::bike.offset) + at::Bike::body.offset;
    const auto write_vec3 = [&](u32 at, const Vec3f& v) {
        cpu.writeFloat(at, v.x);
        cpu.writeFloat(at + 4, v.y);
        cpu.writeFloat(at + 8, v.z);
    };
    const ConsoleFloats float_mode;
    Random random{.seed = 3};
    int differences = 0;
    int pushes = 0;
    for (int i = 0; i < TIMES; i++) {
        Body body;
        memory.readBody(address, body);
        body.vel_next = {between(random, -20, 20), between(random, -20, 20), between(random, -20, 20)};
        body.ang_vel_next = {between(random, -4, 4), between(random, -4, 4), between(random, -4, 4)};
        memory.writeBody(address, body);
        Vec3f normal = {between(random, -1, 1), between(random, -1, 1), between(random, 0.1f, 1)};
        RR_vec3Normalize(normal);
        const Vec3f arm = {between(random, -1, 1), between(random, -1, 1), between(random, -1, 1)};
        write_vec3(NORMAL, normal);
        write_vec3(ARM, arm);
        const float original = race.console().callFloat("RR_bodyContactImpulse", address, NORMAL, ARM, 1.2f, 1);
        differences += original != RR_bodyContactImpulse(body, normal, arm, 1.2f, true);
        pushes += original > 0;
    }
    std::printf("%-32s %8d calls by hand: %d differences (%d with a push)\n", "RR_bodyContactImpulse, next", TIMES, differences, pushes);
    return differences == 0 && pushes > 0;
}

}  // namespace

int main() {
    const bool is_right_by_hand = testAngleQuadrant() && testNextContactImpulse();
    // A call is only varied when nothing else that is compared here has made it. So whoever is called by others gets
    // a run without them.
    const int parts = runCallTest("bike_contacts_calls_test, parts", {
        {.function = "RR_bodyContactImpulse",
         .ours = [](Call& call) { call.result(RR_bodyContactImpulse(call.body(0), call.vec3(1), call.vec3(2), call.real(3), call.integer(4) != 0)); },
         .variations = 2,
         .vary = varyContact},
        {.function = "RR_bodyLimitImpulse",
         .ours = [](Call& call) {
             Vec3f& impulse = call.vec3(1);
             impulse = RR_bodyLimitImpulse(call.body(0), impulse, call.vec3(2), call.integer(3) != 0);
         },
         .variations = 20,
         .vary = varyContact},
        {.function = "RR_moveIntoRange",
         .ours = [](Call& call) {
             float& number = call.number(0);
             number = RR_moveIntoRange(number, call.real(1), call.real(2), call.real(3), call.real(4));
         },
         .variations = 20,
         .vary = [](Call& call, Random& random) { vary(random, call.number(0), pick(random, {1.0f, 10.0f, 100.0f})); }},
        {.function = "RR_racerCrashCount",
         .ours = [](Call& call) { RR_racerCrashCount(call.ride(), call.racer(0).machine); },
         .variations = 50,
         .vary = varyBlame},
        {.function = "RR_bikeLiftOutOfGround",
         .ours = [](Call& call) { RR_bikeLiftOutOfGround(call.bike(0), call.real(1), call.real(2), call.real(3)); },
         .variations = 6,
         .vary = varyBike},
    });
    const int whole = runCallTest("bike_contacts_calls_test", {
        {.function = "RR_bikeCrash",
         .ours = [](Call& call) { RR_bikeCrash(call.ride(), call.bike(0)); },
         .variations = 50,
         .vary = varyBike},
        {.function = "RR_bikeGroundContacts",
         .ours = [](Call& call) {
             skipOnVehicle(call);
             RR_bikeGroundContacts(call.ride(), call.bike(0));
         },
         .variations = 6,
         .vary = varyBike},
        {.function = "RR_bikeClampRoll",
         .ours = [](Call& call) { RR_bikeClampRoll(call.bike(0)); },
         .variations = 2,
         .vary = [](Call& call, Random& random) { call.bike(0).body.euler_next.x = between(random, -PI, PI); }},
        {.function = "RR_bikeDampSideImpulse",
         .ours = [](Call& call) { RR_bikeDampSideImpulse(call.bike(0)); },
         .variations = 2,
         .vary = varyBike},
    });
    return is_right_by_hand && parts == 0 && whole == 0 ? 0 : 1;
}
