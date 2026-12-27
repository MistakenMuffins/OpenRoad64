// The people at the road, and what runs into them: ours against the original's traffic.c, collide.c and collide_game.c, in
// races with as many as the original's menu allows. How they come and go is in whole_ride_test.
#include <algorithm>

#include "collision_setups.hpp"
#include "game/people/people.hpp"
#include "game/physics/collide.hpp"
#include "game/physics/collisions.hpp"

namespace {

bool chance(Random& random, int percent) { return RR_randI(random, 100) < percent; }

// What they do, and how they lie or fly.
void varyPerson(Random& random, Person& person) {
    if (chance(random, 30)) {
        return;
    }
    person.state = static_cast<PersonState>(1 + RR_randI(random, PERSON_STATE_COUNT));
    person.new_state = person.state;
    person.walk_kind = chance(random, 50) ? WalkKind::WALK : WalkKind::RUN;
    person.state_time = RR_randF(random, 4);
    person.walk_timer = person.stand_timer = RR_randF(random, 4);
    person.anim_time = RR_randF(random, 1);
    person.health = person.isUpright() ? 100.0f : 0.0f;
    if (!person.isUpright()) {
        throwBody(random, person.body, person.body.pos_next, 1);
    }
}

void varyMoving(Call& call, Random& random) {
    Person& person = call.person(0);
    varyPerson(random, person);
    if (chance(random, 30)) {
        moveBody(person.body, {0, 0, RR_randF(random, 1.5f) - 0.5f});
    }
    if (chance(random, 50)) {
        const auto some = [&](float most) { return RR_randF(random, 2 * most) - most; };
        person.body.impulse = {some(500), some(500), some(300)};
    }
}

Vec3f placeAt(Random& random, const Person& person) {
    const auto some = [&](float most) { return RR_randF(random, 2 * most) - most; };
    return RR_vec3Add(person.body.pos_next, {some(1), some(1), some(0.8f)});
}

void bikeToPerson(Call& call, Random& random) {
    varyPerson(random, call.person(1));
    throwBike(random, call.bike(0), placeAt(random, call.person(1)), 0.5f);
}
// RR_bikeHitProp is only for those on their feet.
void bikeToUpright(Call& call, Random& random) {
    do {
        varyPerson(random, call.person(1));
    } while (!call.person(1).isUpright());
    throwBike(random, call.bike(0), placeAt(random, call.person(1)), 0.5f);
}
void riderToPerson(Call& call, Random& random) {
    ::Rider& rider = *call.world().riders.find(call.rider(0).racer);
    Person& person = call.person(1);
    varyRider(call, random, rider);
    varyPerson(random, person);
    throwBody(random, rider.body.body, placeAt(random, person), 0.7f);
    if (chance(random, 60)) {
        rider.body.attack.attacking = true;
        throwBody(random, rider.body.attack.body, placeAt(random, person), 0.5f);
    }
}
void personToPerson(Call& call, Random& random) {
    varyPerson(random, call.person(0));
    varyPerson(random, call.person(1));
    throwBody(random, call.person(0).body, placeAt(random, call.person(1)), 0.5f);
}
void personToVehicle(Call& call, Random& random) {
    const Vehicle& car = call.vehicle(1);
    varyPerson(random, call.person(0));
    const auto part = [&](float length) { return length * (RR_randF(random, 1.4f) - 0.7f); };
    Vec3f place = RR_vec3Add(car.body.pos_next, RR_vec3Scale(car.body.axes_next.x, part(car.length)));
    place = RR_vec3Add(place, RR_vec3Scale(car.body.axes_next.y, part(car.width)));
    place.z += RR_randF(random, 1.3f * car.height);
    throwBody(random, call.person(0).body, place, 0.7f);
}

// Riders and other people around each of them.
void crowd(Call& call, Random& random) {
    std::vector<Person*> people;
    for (auto [id, person] : call.world().people) {
        varyPerson(random, person);
        if (!people.empty() && chance(random, 40)) {
            throwBody(random, person.body, placeAt(random, *people.back()), 0.5f);
        }
        people.push_back(&person);
    }
    for (auto [id, rider] : call.world().riders) {
        if (rider.is_active && !people.empty() && chance(random, 50)) {
            const Vec3f place = placeAt(random, *people[static_cast<std::size_t>(RR_randI(random, static_cast<int>(people.size())))]);
            varyRider(call, random, rider);
            throwBike(random, rider.machine, place, 1);
            throwBody(random, rider.body.body, place, rider.body.on_bike ? 0.3f : 2);
        }
    }
}

// The original takes whoever left the world out of the race in RR_propUpdate, ours in movePeople.
void update(Call& call) {
    const PersonId id = call.personId(0);
    RR_propUpdate(call.ride(), call.person(0));
    if (call.person(0).off_world) {
        call.world().people.remove(id);
    }
}

// The original writes down how deep it takes the ends to be, ours only counts with it. Nobody reads it before they are looked
// for anew.
void addForces(Call& call) {
    constexpr float MOST = 0.15f;
    Person& person = call.person(0);
    RR_propForces(call.ride(), person);
    if (person.state == PersonState::DOWN) {
        for (float& depth : person.depth.values) {
            depth = std::min(depth, MOST);
        }
    }
}

::Rider& riderOf(Call& call) { return *call.world().riders.find(call.rider(0).racer); }

}  // namespace

// Variations are only tried for the outermost function, so those that call each other take turns.
int main() {
    std::vector<RaceSetup> races(standardRaces().begin(), standardRaces().end());
    for (RaceSetup& race : races) {
        race.people_per_km = 3;
        race.traffic_per_km = 9;
        race.left_out = {"RR_copSpawn", "RR_cpuAttack"};
    }
    // Four people stand together near the start, and four more at the finish.
    races.push_back({.name = "ped hunt", .track = 9, .mode = GameMode::PED_HUNT, .bike = 6, .traffic_per_km = 5, .people_per_km = 6, .driver = Driver::WILD, .seed = 9,
                     .multi_players = 2, .left_out = {"RR_copSpawn", "RR_cpuAttack"}});
    int result = runCallTest("people_calls_test", {
        {.function = "RR_propUpdate", .ours = update, .variations = 8, .vary = varyMoving, .only_every = 3},
    }, races);
    result |= runCallTest("people_calls_test: parts", {
        {.function = "RR_propForces", .ours = addForces, .variations = 8, .vary = varyMoving, .only_every = 7},
        {.function = "RR_propKeepOnGround", .ours = [](Call& call) { RR_propKeepOnGround(call.ride(), call.person(0)); }, .variations = 8, .vary = varyMoving, .only_every = 7},
        {.function = "RR_propFindGround", .ours = [](Call& call) { RR_propFindGround(call.ride(), call.person(0)); }, .variations = 8, .vary = varyMoving, .only_every = 7},
        {.function = "RR_bikeHitProp", .ours = [](Call& call) { call.result(RR_bikeHitProp(call.bike(0), call.person(1)).impulse); }, .variations = 40, .vary = bikeToUpright},
    }, races);
    result |= runCallTest("people_calls_test: pairs", {
        {.function = "RR_collideBikeProp", .ours = [](Call& call) { RR_collideBikeProp(call.ride(), call.bike(0), call.personId(1)); }, .variations = 40, .vary = bikeToPerson},
        {.function = "RR_collideRiderProp", .ours = [](Call& call) { RR_collideRiderProp(call.ride(), riderOf(call), call.personId(1)); }, .variations = 40, .vary = riderToPerson},
        {.function = "RR_collidePropProp", .ours = [](Call& call) { RR_collidePropProp(call.person(0), call.person(1)); }, .variations = 40, .vary = personToPerson},
        {.function = "RR_collidePropTraffic", .ours = [](Call& call) { RR_collidePropTraffic(call.ride(), call.personId(0), call.vehicleId(1)); }, .variations = 40, .vary = personToVehicle},
    }, races);
    result |= runCallTest("people_calls_test: a step's collisions", {
        {.function = "RR_collideMovingAll", .ours = [](Call& call) { RR_collideMovingAll(call.ride()); }, .variations = 8, .vary = crowd},
        {.function = "RR_collideStaticAll", .ours = [](Call& call) { RR_collideStaticAll(call.ride()); }, .variations = 2, .vary = crowd, .only_every = 7},
    }, races);
    return result;
}
