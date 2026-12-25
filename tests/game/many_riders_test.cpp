// The collisions with far more riders than the original's 14: they must be looked at in the same order as
// its own way of doing it would (it goes through all squares again for each square), and quickly.
#include <chrono>
#include <cstring>

#include "../check_test.hpp"
#include "game/physics/collisions.hpp"
#include "game/physics/step_length.hpp"

namespace {

void addRiders(World& world, int count, float field) {
    Random random;
    random.seed = 5;
    const auto place = [&] { return RR_randF(random, 2 * field) - field; };
    for (int i = 0; i < count; i++) {
        const RiderId id = world.riders.add({});
        Rider& rider = *world.riders.find(id);
        rider.control = i % 3 == 0 ? RiderControl::PLAYER : RiderControl::COMPUTER;
        rider.order = (i * 7) % count;
        rider.body.max_health = rider.body.health = 100;
        rider.body.on_bike = i % 5 != 0;
        rider.machine.racer = rider.body.racer = id;
        rider.machine.tumbling = i % 7 == 0;
        rider.machine.state = i % 4 == 0 ? BikeState::AIRBORNE : BikeState::RIDING;
        const Vec3f position = {place(), place(), RR_randF(random, 1)};
        for (Body* body : {&rider.machine.body, &rider.body.body}) {
            body->params.mass = 300;
            body->params.radius = 0.4f;
            body->params.max_radius = 1.2f;
            body->params.inertia = {20, 60, 70};
            body->params.sphere_count = 3;
            for (int j = 0; j < 3; j++) {
                body->params.spheres[j] = {.middle = {static_cast<float>(j - 1) * 0.7f, 0, 0}, .radius = 0.4f};
            }
            body->pos = position;
            body->vel = body->vel_next = {place() * 0.2f, 20 + RR_randF(random, 20), 0};
            body->speed = RR_vec3Length(body->vel);
            body->step = RR_vec3Scale(body->vel, RaceRules{}.stepSeconds());
            body->pos_next = RR_vec3Add(body->pos, body->step);
        }
    }
}

// The original's grid, as simply as it is there. The world here has no width, so that its middle is square 0.
struct Node {
    Rider* rider;
    bool is_bike;
};
struct Square {
    int x, y;
    std::vector<Node> nodes;
};

void collide(Ride& ride, const Node& a, const Node& b) {
    if (a.is_bike && b.is_bike) {
        RR_collideBikeBike(ride, *a.rider, *b.rider);
    } else if (a.is_bike) {
        RR_collideBikeRider(ride, *a.rider, *b.rider);
    } else if (b.is_bike) {
        RR_collideBikeRider(ride, *b.rider, *a.rider);
    } else {
        RR_collideRiderRider(ride, *a.rider, *b.rider);
    }
}

void collideTheOriginalsWay(Ride& ride) {
    std::vector<Square> squares;
    const auto add = [&](const Vec3f& place, const Node& node) {
        const int x = static_cast<int>(place.x) >> 3;
        const int y = static_cast<int>(place.y) >> 3;
        for (Square& square : squares) {
            if (square.x == x && square.y == y) {
                square.nodes.insert(square.nodes.begin(), node);
                return;
            }
        }
        squares.push_back({x, y, {node}});
    };
    RR_nearestRacersReset(ride.world);
    for (auto [id, rider] : ride.world.riders) {
        add(rider.machine.body.pos_next, {&rider, true});
        add(rider.body.body.pos_next, {&rider, false});
    }
    for (const Square& square : squares) {
        for (std::size_t a = 0; a < square.nodes.size(); a++) {
            for (std::size_t b = a + 1; b < square.nodes.size(); b++) {
                collide(ride, square.nodes[a], square.nodes[b]);
            }
        }
        for (const Square& other : squares) {
            const bool is_left = other.y == square.y && other.x + 1 == square.x;
            const bool is_below = other.y + 1 == square.y && other.x + 1 >= square.x && other.x - 1 <= square.x;
            if (is_left || is_below) {
                for (const Node& a : square.nodes) {
                    for (const Node& b : other.nodes) {
                        collide(ride, a, b);
                    }
                }
            }
        }
    }
}

template <typename T>
bool isSame(const T& a, const T& b) {
    return std::memcmp(&a, &b, sizeof(T)) == 0;
}

bool isSameRace(const World& a, const World& b) {
    for (auto [id, rider] : a.riders) {
        const Rider& other = *b.riders.find(id);
        for (const auto& [one, two] : {std::pair{&rider.machine.body, &other.machine.body}, std::pair{&rider.body.body, &other.body.body}}) {
            if (!isSame(one->impulse, two->impulse) || !isSame(one->ang_impulse, two->ang_impulse) || !isSame(one->force, two->force)) {
                return false;
            }
        }
        if (rider.body.nearest != other.body.nearest || rider.body.next_nearest != other.body.next_nearest || rider.body.health != other.body.health ||
            rider.body.blame.racer != other.body.blame.racer || rider.body.blame.chain != other.body.blame.chain ||
            rider.body.blame.last_hitter != other.body.blame.last_hitter || rider.machine.drag_factor != other.machine.drag_factor) {
            return false;
        }
    }
    return true;
}

}  // namespace

int main() {
    using Clock = std::chrono::steady_clock;
    constexpr int COUNT = 1000;
    constexpr int STEPS = 20;
    const WorldMap map;
    std::vector<RideEvent> events;
    World ours;
    addRiders(ours, COUNT, 60);
    World reference = ours;
    Ride ride(ours, map, makeStepLength(RaceRules{}.stepSeconds()), events);
    RR_collideMovingAll(ride);
    const std::size_t event_count = events.size();
    Ride reference_ride(reference, map, makeStepLength(RaceRules{}.stepSeconds()), events);
    collideTheOriginalsWay(reference_ride);
    expect(event_count > COUNT, "a crowd of 1000 riders crashes into each other");
    expect(isSameRace(ours, reference), "and everybody gets the same pushes as from the original's own grid");

    // As in a race: not all in the same place.
    World race;
    addRiders(race, COUNT, 500);
    Ride race_ride(race, map, makeStepLength(RaceRules{}.stepSeconds()), events);
    const Clock::time_point start = Clock::now();
    for (int i = 0; i < STEPS; i++) {
        RR_collideAll(race_ride);
    }
    const double milliseconds = std::chrono::duration<double, std::milli>(Clock::now() - start).count() / STEPS;
    std::printf("1000 riders on a square kilometre: %.2f ms a step\n", milliseconds);
    expect(milliseconds < 8, "which takes less than half of a step's time");
    return finishTest("many_riders_test");
}
