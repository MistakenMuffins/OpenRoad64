// Who meets whom and what a hit does: ours against the original's collide_game.c and draft.c, pair by pair
// and as whole steps of the race.
#include "collision_setups.hpp"
#include "game/physics/collisions.hpp"
#include "game/physics/draft.hpp"

namespace {

Rider& riderOfBike(Call& call, int argument) { return call.owner(call.bike(argument)); }
Rider& riderOfBody(Call& call, int argument) { return *call.world().riders.find(call.rider(argument).racer); }

// A pair is brought together.
void meet(Call& call, Random& random, Rider& a, Rider& b) {
    const float most = RR_randI(random, 3) == 0 ? 20.0f : 1.0f;
    throwBike(random, a.machine, b.machine.body.pos, most);
    throwBody(random, a.body.body, b.body.body.pos, most);
    b.machine.tumbling = RR_randI(random, 3) == 0;
    varyRider(call, random, a);
    varyRider(call, random, b);
}

// Some riders are thrown at each other, and others at walls and other things.
void crowd(Call& call, Random& random) {
    const Vec3f meeting_place = placeAtSomething(call, random);
    const int share = 10 + RR_randI(random, 80);
    for (auto [id, rider] : call.world().riders) {
        if (!rider.is_active || RR_randI(random, 100) >= share) {
            continue;
        }
        const Vec3f place = RR_randI(random, 2) == 0 ? meeting_place : placeAtSomething(call, random);
        const float most = RR_randI(random, 3) == 0 ? 12.0f : 2.0f;
        varyRider(call, random, rider);
        throwBike(random, rider.machine, place, most);
        throwBody(random, rider.body.body, rider.body.on_bike ? rider.machine.body.pos : place, rider.body.on_bike ? 0.3f : most);
    }
}

// Who meets his own bike has always fallen off it.
void varyBoth(Call& call, Random& random) {
    Rider& attacker = call.racer(0);
    Rider& victim = call.racer(1);
    varyRider(call, random, attacker);
    varyRider(call, random, victim);
    if (&attacker == &victim) {
        victim.body.on_bike = false;
    }
}

void skipStrike(Call& call, Rider& a, Rider& b) {
    Cpu& cpu = call.memory().console().cpu;
    for (const Rider* rider : {&a, &b}) {
        const u32 body = cpu.read32(call.memory().racerAddress(static_cast<int>(rider->body.racer.index)) + at::Racer::rider.offset);
        if (cpu.read16(body + at::Rider::blow_live.offset) != 0 && cpu.read16(body + at::Rider::has_hit.offset) == 0) {
            call.skip("somebody strikes");
        }
    }
}

}  // namespace

// Variations are only tried for the outermost function, so those that call each other take turns.
constexpr const char* TAUNT_TIME = " cpu taunt_time";  // RR_grudgeBump puts it off, which comes with the attacks

int main() {
    int result = runCallTest("collisions_calls_test: hits", {
        {.function = "RR_racersDraft", .ours = [](Call& call) { RR_racersDraft(call.racer(0), call.racer(1), call.vec3(2), call.real(3)); }, .variations = 2,
         .vary = [](Call& call, Random& random) { vary(random, call.racer(RR_randI(random, 2)).machine.body.vel, 20); },
         .only_every = 41},
        {.function = "RR_racersRepel", .ours = [](Call& call) { RR_racersRepel(call.racer(0), call.racer(1), call.vec3(2), call.real(3)); }, .variations = 2,
         .vary = [](Call& call, Random& random) { varyRider(call, random, call.racer(RR_randI(random, 2))); },
         .only_every = 41},
        {.function = "RR_racerRamRider", .ours = [](Call& call) { RR_racerRamRider(call.ride(), call.racer(0), call.racer(1), call.real(2)); }, .variations = 30,
         .vary = varyBoth},
        {.function = "RR_racerNoteBump", .ours = [](Call& call) { RR_racerNoteBump(call.racer(0), call.racer(1)); }, .variations = 30,
         .vary = varyBoth},
    });
    result |= runCallTest("collisions_calls_test: pairs", {
        {.function = "RR_collideBikeBike", .ours = [](Call& call) { RR_collideBikeBike(call.ride(), riderOfBike(call, 0), riderOfBike(call, 1)); }, .variations = 10,
         .vary = [](Call& call, Random& random) { meet(call, random, riderOfBike(call, 0), riderOfBike(call, 1)); },
         .only_every = 97,
         .changed_later = TAUNT_TIME},
        {.function = "RR_collideBikeRider",
         .ours = [](Call& call) {
             Rider& biker = riderOfBike(call, 0);
             Rider& victim = riderOfBody(call, 1);
             skipStrike(call, victim, victim);
             RR_collideBikeRider(call.ride(), biker, victim);
         },
         .variations = 6,
         .vary = [](Call& call, Random& random) {
             Rider& biker = riderOfBike(call, 0);
             Rider& victim = riderOfBody(call, 1);
             varyRider(call, random, victim);
             throwBike(random, biker.machine, victim.body.body.pos, 1);
         },
         .only_every = 97},
        {.function = "RR_collideRiderRider",
         .ours = [](Call& call) {
             Rider& a = riderOfBody(call, 0);
             Rider& b = riderOfBody(call, 1);
             skipStrike(call, a, b);
             RR_collideRiderRider(call.ride(), a, b);
         },
         .variations = 10,
         .vary = [](Call& call, Random& random) { meet(call, random, riderOfBody(call, 0), riderOfBody(call, 1)); },
         .only_every = 97},
        {.function = "RR_nearestRacersReset", .ours = [](Call& call) { RR_nearestRacersReset(call.world()); }},
        {.function = "RR_bikeClearTops", .ours = [](Call& call) { RR_bikeClearTops(call.bike(0)); }, .only_every = 97},
    });
    result |= runCallTest("collisions_calls_test: a step's parts", {
        {.function = "RR_collideStaticAll",
         .ours = [](Call& call) {
             skipLaterThings(call);
             RR_collideStaticAll(call.ride());
         },
         .variations = 4,
         .vary = crowd},
        {.function = "RR_collideMovingAll",
         .ours = [](Call& call) {
             skipLaterThings(call);
             RR_collideMovingAll(call.ride());
         },
         .variations = 4,
         .vary = crowd,
         .changed_later = TAUNT_TIME},
    });
    result |= runCallTest("collisions_calls_test: a step", {
        {.function = "RR_collideAll",
         .ours = [](Call& call) {
             skipLaterThings(call);
             RR_collideAll(call.ride());
         },
         .variations = 4,
         .vary = crowd,
         .changed_later = TAUNT_TIME},
    });
    return result;
}
