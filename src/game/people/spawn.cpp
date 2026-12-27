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
    if (static_cast<int>(world.people.size()) >= mostPeople(world)) {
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

void spawnPeople(Ride& ride, float leader_dist) {
    constexpr float AHEAD = 350;
    RR_eventRepeat(ride.world.race.people_plan, leader_dist, [&] { RR_propSpawn(ride, AHEAD + leader_dist); });
}

void leaveFarPeople(Ride& ride) {
    SlotList<Person>& people = ride.world.people;
    if (ride.path.nodes.empty() || people.empty()) {
        return;
    }
    const NearCells near(ride);
    for (const auto [id, person] : people) {
        if (!near.has(person.body.pos)) {
            people.remove(id);
        }
    }
}
