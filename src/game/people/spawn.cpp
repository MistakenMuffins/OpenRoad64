#include "game/people/spawn.hpp"

#include <algorithm>

#include "game/core/angles.hpp"
#include "game/core/numbers.hpp"
#include "game/people/people.hpp"
#include "game/race/near_cells.hpp"
#include "game/race/racer_info.hpp"
#include "game/race/rules.hpp"
#include "game/race/spawn_plan.hpp"

namespace {

// RR_propBodyInit: 50 kg, three balls in a row from the feet to the head.
BodyParams personBody() {
    BodyParams params;
    params.mass = 50;
    params.radius = 0.3f;
    params.max_radius = 0.9f;
    params.inertia = {28, 28, 7};
    params.inv_inertia = {0.035714287f, 0.035714287f, 0.14285715f};
    params.friction_kind = FrictionKind::PERSON;
    params.drag_scale = 0.25f;
    params.sphere_count = 3;
    params.spheres = {{{{0, 0, 0}, 0.3f}, {{0, 0, -0.6f}, 0.3f}, {{0, 0, 0.6f}, 0.3f}}};
    return params;
}

// The original has room for 20. Here the same for each player.
int mostPeople(const World& world) { return 20 * std::max(playerCount(world), 1); }

int spawnedPeople(const World& world) {
    int count = 0;
    for (const auto [id, person] : world.people) {
        count += person.is_kept ? 0 : 1;
    }
    return count;
}

}  // namespace

void RR_propPlace(Ride& ride, Person& person, float dist) {
    const TrackPath& path = ride.path;
    RacerInfo start;
    RR_racerInfoReset(path, start);
    int node = 0;
    float t = 0;
    RR_racerInfoPlaceAt(path, dist, start, node, t);
    const Bezier2 curve = path.nodeCurve(node);
    const Vec2f tangent = RR_bezier2Tangent(curve, t);
    const Vec2f normal = RR_bezier2Normal(curve, t);
    const PathNode& road = path.nodes[static_cast<std::size_t>(node + 1)];
    const auto beside = [](float width, std::uint8_t shoulder) {
        return width * 0.15f + RR_minF(0.5f, innerShoulder(shoulder) * 0.5f);
    };
    const int roll = RR_randI(ride.world.random, 100);
    const float to_right = roll < 40 ? beside(road.right_width, road.right_shoulder) : roll < 80 ? -beside(road.left_width, road.left_shoulder) : 0;
    const Vec2f pos = RR_bezier2Point(curve, t);
    person.body.pos = {pos.x - to_right * normal.x, pos.y - to_right * normal.y, 0};
    person.body.euler.z = RR_angleWrap(RR_atan2Fast(tangent.y, tangent.x));
}

void RR_propSpawn(Ride& ride, float dist) {
    World& world = ride.world;
    if (spawnedPeople(world) >= mostPeople(world)) {
        return;
    }
    Person person;
    person.number = world.race.people_spawned++;
    person.skin = RR_randI(world.random, PERSON_SKIN_COUNT) + FIRST_PERSON_SKIN;
    person.body.params = personBody();
    RR_propPlace(ride, person, dist);
    putNumbered(world.people, person);
}

void planPeople(Ride& ride) {
    const float length = ride.path.path_length;
    const auto count = static_cast<unsigned>(wholePart(length * 0.001f * ride.world.rules.people_per_km));
    ride.world.race.people_plan = spreadOver(length, count, 350, 150, ride.world.random);
}

void placeFirstPeople(Ride& ride) {
    constexpr float AHEAD = 20;  // of the end of the path's first piece, and a metre between two
    const int count = modeRules(ride.world).people_at_start;
    if (count == 0 || ride.path.nodes.empty()) {
        return;
    }
    const float first_length = RR_bezier2LengthRough(ride.path.nodeCurve(0));
    for (int i = 0; i < count; i++) {
        RR_propSpawn(ride, first_length + AHEAD + static_cast<float>(i));
    }
}

void spawnPeopleAtFinish(Ride& ride, float front_dist, float leader_dist) {
    constexpr float NEAR = 400;
    RaceState& race = ride.world.race;
    const int count = modeRules(ride.world).people_at_finish;
    if (count == 0 || race.has_finish_people || race.phase != RacePhase::RACING) {
        return;
    }
    // ORIGINAL BUG: they come with the first rider, whoever that is. Far from every player they are taken out again at once,
    // so players who are behind find nobody at the finish.
    const bool is_early = ride.has(OriginalBug::FINISH_PEOPLE_COME_EARLY);
    if (!is_early && race.is_over) {
        return;  // nobody else gets there
    }
    const float dist = is_early ? front_dist : leader_dist;
    if (!(finishDist(ride.path, ride.world.rules.mode) - NEAR < dist)) {
        return;
    }
    race.has_finish_people = true;
    for (int i = 0; i < count; i++) {
        RR_propSpawn(ride, ride.path.path_length);
    }
}

void spawnPeople(Ride& ride, float leader_dist) {
    constexpr float AHEAD = 350;
    RR_eventRepeat(ride.world.race.people_plan, leader_dist, [&] { RR_propSpawn(ride, AHEAD + leader_dist); });
}

void leaveFarPeople(Ride& ride) {
    SlotList<Person>& people = ride.world.people;
    if (ride.path.nodes.empty() || people.empty() || modeRules(ride.world).roams) {
        return;  // leaveFarRoaming()
    }
    const NearCells near(ride.world, ride.path, ride.ground.map);
    for (const auto [id, person] : people) {
        if (!person.is_kept && !near.has(person.body.pos)) {
            people.remove(id);
        }
    }
}

PersonId addPerson(World& world, const Vec3f& place, float heading, int skin) {
    if (skin < FIRST_PERSON_SKIN || skin >= FIRST_PERSON_SKIN + PERSON_SKIN_COUNT) {
        return {};
    }
    Person person;
    person.number = world.race.people_spawned++;
    person.is_kept = true;
    person.skin = skin;
    person.body.params = personBody();
    person.body.pos = {place.x, place.y, place.z + person.height * 0.5f};
    person.body.euler.z = RR_angleWrap(heading);
    person.body.quat = RR_eulerToQuat(person.body.euler);
    return putNumbered(world.people, person);
}

PersonId addRoamingPerson(World& world, const Vec3f& place, float heading) {
    const PersonId id = addPerson(world, place, heading, RR_randI(world.random, PERSON_SKIN_COUNT) + FIRST_PERSON_SKIN);
    world.people.find(id)->is_kept = false;
    return id;
}

// As if they came back from where there is none: then RR_propKeepOnGround doesn't ask how deep it is.
void putOnGround(Person& person) { person.off_world = true; }

void removePerson(World& world, PersonId id) { world.people.remove(id); }
