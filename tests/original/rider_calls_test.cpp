// A rider's body, on his bike and thrown off it: ours against the original's rider.c.
#include "calls.hpp"
#include "game/physics/rider_step.hpp"

namespace {


bool oneIn(Random& random, int number) { return RR_randI(random, number) == 0; }

::Rider& whose(Call& call, const RiderBody& body) { return *call.world().riders.find(body.racer); }

// Later, with the attacks: a stun gun's sparks take random numbers from the race, wherever the cameras are.
void skipWeaponEffect(Call& call) {
    if (call.memory().console().cpu.read32(call.raw(0) + at::Rider::weapon_effect.offset) != 0) {
        call.skip("a weapon's sparks");
    }
}

void changeBody(Random& random, Body& body) {
    vary(random, body.vel, 6);
    vary(random, body.vel_next, 6);
    vary(random, body.ang_vel, 2);
    vary(random, body.ang_vel_next, 4);
    vary(random, body.ang_mom, 60);
    vary(random, body.force, 800);
    vary(random, body.torque, 400);
    if (oneIn(random, 3)) {
        vary(random, body.impulse, 400);
        vary(random, body.ang_impulse, 100);
    }
    if (oneIn(random, 3)) {
        body.vel = RR_vec3Scale(body.vel, 0.05f);
        body.ang_mom = RR_vec3Scale(body.ang_mom, 0.05f);
        body.ang_vel_next = RR_vec3Scale(body.ang_vel_next, 0.05f);
    }
    body.speed = RR_vec3Length(body.vel);
    body.speed_next = RR_vec3Length(body.vel_next);
    body.at_rest = oneIn(random, 5);
    body.no_rest = oneIn(random, 3);
}

void changeRider(Call& call, RiderBody& rider, Random& random) {
    call.world().random.seed = random.seed;
    RR_randI(random, 2);
    changeBody(random, rider.body);
    // Higher and lower, and now and then to quite another place: also below a bridge or off the world.
    const float distance = oneIn(random, 6) ? 200.0f : 2.0f;
    const Vec3f step = {RR_randF(random, 2 * distance) - distance, RR_randF(random, 2 * distance) - distance, RR_randF(random, 1.5f) - 0.75f};
    rider.body.pos = RR_vec3Add(rider.body.pos, step);
    rider.body.pos_next = RR_vec3Add(rider.body.pos_next, step);
    for (int i = 0; i < static_cast<int>(RIDER_END_COUNT); i++) {
        rider.depth.values[i] = RR_randF(random, 0.8f) - 0.5f;
        rider.obj.values[i].now.surface = static_cast<Surface>(RR_randI(random, SURFACE_COUNT));
    }
    rider.state = oneIn(random, 2) ? RiderState::GROUND : RiderState::AIR;
    rider.new_state = rider.state;
    rider.fall_pose = static_cast<FallPose>(RR_randI(random, 5));
    rider.lying = oneIn(random, 3);
    rider.daze_timer = RR_randF(random, 3);
    rider.blind_time = oneIn(random, 3) ? RR_randF(random, 3) : 0;
    rider.stun_time = oneIn(random, 3) ? RR_randF(random, 3) : 0;
    if (oneIn(random, 4)) {
        rider.health = 0;
    }
    rider.launch_me = oneIn(random, 6);
    if (oneIn(random, 50)) {
        rider.body.axes_next.z = {};  // then the equations for his two ends have no answer
    }
}

void changeOne(Call& call, Random& random) { changeRider(call, call.rider(0), random); }

// Also riders who are on the ground in the race, as each only depends on what is written there.
void changeUpdate(Call& call, Random& random) {
    RiderBody& rider = call.rider(0);
    Bike& bike = whose(call, rider).machine;
    if (rider.on_bike) {
        call.world().random.seed = random.seed;
        RR_randI(random, 2);
        vary(random, bike.body.vel, oneIn(random, 3) ? 40.0f : 5.0f);
        vary(random, bike.body.ang_vel, 2);
        vary(random, rider.body.impulse, 300);
        rider.launch_me = oneIn(random, 6);
        rider.health = oneIn(random, 6) ? 0 : RR_randF(random, 1200);
        rider.daze_timer = RR_randF(random, 3);
        rider.blind_time = oneIn(random, 3) ? RR_randF(random, 3) : 0;
        rider.stun_time = oneIn(random, 3) ? RR_randF(random, 3) : 0;
        bike.slide_timer = oneIn(random, 3) ? 1.0f : 0.0f;
        if (oneIn(random, 3)) {
            bike.blame.racer = {};
        }
    } else {
        changeRider(call, rider, random);
    }
}

void changeBoth(Call& call, Random& random) {
    RiderBody& rider = call.rider(1);
    Bike& bike = whose(call, rider).machine;
    vary(random, bike.body.ang_vel, 3);
    vary(random, rider.body.impulse, 500);
    vary(random, rider.body.ang_impulse, 200);
    vary(random, rider.body.vel, 5);
    vary(random, bike.body.impulse, 500);
    vary(random, bike.body.force, 500);
    bike.hop_step = oneIn(random, 4) ? 1 : 0;
}

}  // namespace

int main() {
    return runCallTest("rider_calls_test", {
        {.function = "RR_riderUpdate",
         .ours = [](Call& call) {
             skipWeaponEffect(call);
             RR_riderUpdate(call.ride(), whose(call, call.rider(0)));
         },
         .variations = 6,
         .vary = changeUpdate,
         .only_every = 2},
        {.function = "RR_riderGravityDrag",
         .ours = [](Call& call) { RR_riderGravityDrag(call.ride(), call.rider(0)); },
         .variations = 6,
         .vary = changeOne,
         .only_every = 2},
        {.function = "RR_riderGroundForces",
         .ours = [](Call& call) { RR_riderGroundForces(call.ride(), call.rider(0)); },
         .variations = 20,
         .vary = changeOne},
        {.function = "RR_riderGroundForcesOneEnd",
         .ours = [](Call& call) { RR_riderGroundForcesOneEnd(call.ride(), call.rider(0)); },
         .variations = 20,
         .vary = changeOne},
        {.function = "RR_riderGroundContacts",
         .ours = [](Call& call) { RR_riderGroundContacts(call.ride(), call.rider(0)); },
         .variations = 20,
         .vary = changeOne},
        {.function = "RR_riderGroundHeights",
         .ours = [](Call& call) { RR_riderGroundHeights(call.ride(), call.rider(0)); },
         .variations = 6,
         .vary = changeOne,
         .only_every = 2},
        {.function = "RR_riderSpheresLying", .ours = [](Call& call) { RR_riderSpheresLying(call.body(0)); }},
        {.function = "RR_riderImpulsesToBike",
         .ours = [](Call& call) { RR_riderImpulsesToBike(call.rider(0), call.bike(1)); },
         .variations = 2,
         .vary = [](Call& call, Random& random) {
             vary(random, call.rider(0).body.impulse, 500);
             vary(random, call.rider(0).body.ang_impulse, 200);
             vary(random, call.bike(1).body.impulse, 500);
             call.bike(1).hop_step = oneIn(random, 4) ? 1 : 0;
         },
         .only_every = 2},
        {.function = "RR_bikeRiderGetOff",
         .ours = [](Call& call) { RR_bikeRiderGetOff(call.ride(), whose(call, call.rider(1))); },
         .variations = 50,
         .vary = changeBoth},
        {.function = "RR_bikeRiderSplitMass",
         .ours = [](Call& call) { RR_bikeRiderSplitMass(call.ride(), whose(call, call.rider(1))); },
         .variations = 20,
         .vary = changeBoth},
        {.function = "RR_bikeRiderGetOn", .ours = [](Call& call) { RR_bikeRiderGetOn(call.ride(), whose(call, call.rider(1))); }},
        {.function = "RR_bikeRiderMergeMass", .ours = [](Call& call) { RR_bikeRiderMergeMass(call.bike(0), call.rider(1)); }},
        {.function = "RR_riderReset", .ours = [](Call& call) { RR_riderReset(call.rider(0)); }},
        {.function = "RR_riderBodyReset", .ours = [](Call& call) { RR_riderBodyReset(call.body(0), static_cast<SeatKind>(call.integer(1))); }},
        {.function = "RR_riderBodyParams", .ours = [](Call& call) { RR_riderBodyParams(call.body(0), static_cast<SeatKind>(call.integer(1))); }},
        {.function = "RR_riderInit", .ours = [](Call& call) {
             // The original also notes whose it is; ours knows it by then.
             RiderBody& rider = call.rider(0);
             rider.racer = call.memory().riderAt(call.memory().racerAddress(call.integer(1)));
             RR_riderInit(rider);
         }},
    });
}
