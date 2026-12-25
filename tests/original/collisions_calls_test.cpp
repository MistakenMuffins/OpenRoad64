// Who meets whom and what a hit does: ours against the original's collide_game.c and draft.c, pair by pair
// and as whole steps of the race.
#include "attack_variations.hpp"
#include "collision_setups.hpp"
#include "game/physics/collisions.hpp"
#include "game/physics/draft.hpp"
#include "game/physics/hits.hpp"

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
    strikeAt(call, random, a, b);
    strikeAt(call, random, b, a);
}

// The one whose body it is strikes at the bike.
void strikeBike(Call& call, Random& random) {
    Rider& biker = riderOfBike(call, 0);
    Rider& victim = riderOfBody(call, 1);
    varyRider(call, random, victim);
    throwBike(random, biker.machine, victim.body.body.pos, 1);
    strikeAt(call, random, victim, biker);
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
        if (RR_randI(random, 2) == 0) {
            strikeAt(call, random, rider, rider);
        }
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

void varyBothBlows(Call& call, Random& random) {
    varyBoth(call, random);
    varyAttack(call, random, call.racer(0));
    varyAttack(call, random, call.racer(1));
    call.world().rules.mode = static_cast<GameMode>(RR_randI(random, 8));
    if (call.world().rules.mode == GameMode::COP) {
        call.world().riders.find({0, 1})->control = RiderControl::PLAYER;  // the original's cop is always the first one
    }
}

}  // namespace

// Variations are only tried for the outermost function, so those that call each other take turns.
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
        {.function = "RR_attackHitRacer", .ours = [](Call& call) { RR_attackHitRacer(call.ride(), call.racer(0), call.racer(1), call.real(2)); }, .variations = 100,
         .vary = varyBothBlows},
        {.function = "RR_racerJamWheel", .ours = [](Call& call) { RR_racerJamWheel(call.ride(), call.racer(0), call.racer(1)); }, .variations = 100,
         .vary = varyBothBlows, .least_calls = 0},
        {.function = "RR_racerNoteBikeBlow", .ours = [](Call& call) { RR_racerNoteBikeBlow(call.racer(0), call.racer(1)); }, .variations = 100,
         .vary = varyBothBlows, .least_calls = 0},
        {.function = "RR_racerNoteBump", .ours = [](Call& call) { RR_racerNoteBump(call.racer(0), call.racer(1)); }, .variations = 30,
         .vary = varyBoth},
    });
    result |= runCallTest("collisions_calls_test: pairs", {
        {.function = "RR_collideBikeBike", .ours = [](Call& call) { RR_collideBikeBike(call.ride(), riderOfBike(call, 0), riderOfBike(call, 1)); }, .variations = 10,
         .vary = [](Call& call, Random& random) { meet(call, random, riderOfBike(call, 0), riderOfBike(call, 1)); },
         .only_every = 97},
        {.function = "RR_collideBikeRider",
         .ours = [](Call& call) {
             Rider& biker = riderOfBike(call, 0);
             Rider& victim = riderOfBody(call, 1);
             RR_collideBikeRider(call.ride(), biker, victim);
         },
         .variations = 6,
         .vary = strikeBike,
         .only_every = 97},
        {.function = "RR_collideRiderRider",
         .ours = [](Call& call) {
             Rider& a = riderOfBody(call, 0);
             Rider& b = riderOfBody(call, 1);
             RR_collideRiderRider(call.ride(), a, b);
         },
         .variations = 10,
         .vary = [](Call& call, Random& random) { meet(call, random, riderOfBody(call, 0), riderOfBody(call, 1)); },
         .only_every = 97},
        {.function = "RR_nearestRacersReset", .ours = [](Call& call) { RR_nearestRacersReset(call.world()); }},
        {.function = "RR_bikeClearTops", .ours = [](Call& call) { RR_bikeClearTops(call.bike(0)); }, .only_every = 97},
    });
    result |= runCallTest("collisions_calls_test: without the original's bugs", {
        // Whoever began it gets the points, and what comes with them.
        {.function = "RR_racerRamRider", .ours = [](Call& call) { RR_racerRamRider(call.ride(), call.racer(0), call.racer(1), call.real(2)); }, .variations = 100,
         .vary = varyBothBlows, .without = OriginalBug::CHAIN_POINT_TO_LAST, .may_differ = {" score", " is_it", " busted", " racing", " race_time", "racers_left"}},
        {.function = "RR_collideRiderRider",
         .ours = [](Call& call) {
             Rider& a = riderOfBody(call, 0);
             Rider& b = riderOfBody(call, 1);
             RR_collideRiderRider(call.ride(), a, b);
         },
         .variations = 30,
         .vary = [](Call& call, Random& random) { meet(call, random, riderOfBody(call, 0), riderOfBody(call, 1)); },
         .only_every = 97, .without = OriginalBug::STRONG_RACES_PUSH_AS_USUAL, .may_differ = {" rider body.impulse", " rider body.ang_impulse"}},
        {.function = "RR_collideBikeRider",
         .ours = [](Call& call) {
             Rider& biker = riderOfBike(call, 0);
             Rider& victim = riderOfBody(call, 1);
             RR_collideBikeRider(call.ride(), biker, victim);
         },
         .variations = 6,
         .vary = strikeBike,
         .only_every = 97, .without = OriginalBug::WHEEL_JAMS_BLAME_NOBODY, .may_differ = {" blame.last_hitter"}},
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
         .vary = crowd},
    });
    result |= runCallTest("collisions_calls_test: a step", {
        {.function = "RR_collideAll",
         .ours = [](Call& call) {
             skipLaterThings(call);
             RR_collideAll(call.ride());
         },
         .variations = 4,
         .vary = crowd},
    });
    return result;
}
