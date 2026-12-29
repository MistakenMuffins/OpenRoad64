#include "game/physics/collisions.hpp"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdlib>
#include <unordered_map>
#include <vector>

#include "game/cars/car_body.hpp"
#include "game/core/numbers.hpp"
#include "game/people/people.hpp"
#include "game/physics/collide.hpp"
#include "game/physics/draft.hpp"
#include "game/physics/hits.hpp"
#include "game/physics/rider_step.hpp"
#include "game/physics/static_things.hpp"
#include "game/physics/weapons.hpp"
#include "game/race/grudges.hpp"
#include "game/race/score.hpp"
#include "game/race/spawn_plan.hpp"
#include "game/things/loose_object.hpp"
#include "game/things/object_shape.hpp"
#include "game/things/seats.hpp"
#include "game/things/taken_things.hpp"
#include "game/traffic/traffic.hpp"

namespace {

constexpr float BUMP_MIN_IMPULSE = 100;  // the weakest hit that counts between riders
constexpr float RAM_MIN_IMPULSE = 40;    // the weakest of a landing bike that hurts

constexpr float PLAYERS_REPEL_DISTANCE = 75;
constexpr float RACERS_REPEL_DISTANCE = 50;
constexpr float DRAFT_DISTANCE = 25;

constexpr float NEAREST_NOBODY = 10000;
constexpr float NEXT_NEAREST_NOBODY = 11000;

constexpr int MOVING_SQUARE_SHIFT = 3;       // the moving grid's squares are 8 metres wide
constexpr float OBJECT_REACH = 10;           // placed objects are tested in the squares this near

// --- The grids ---

// A bike, a rider's body, which is there even while they are on the bike, somebody on foot or a vehicle.
struct Member {
    enum class Kind : std::uint8_t { BIKE, BODY, PERSON, VEHICLE };
    Kind kind;
    Rider* rider = nullptr;
    PersonId person = {};
    VehicleId vehicle = {};
};

// Finds who is near whom. The squares are numbered in the order of their first use, and a square's
// members are looked at from the last to the first, as the original does.
class SquareGrid {
public:
    struct Square {
        int x = 0;
        int y = 0;
        std::vector<Member> members;  // the last one that was added comes first in all tests
    };

    void add(int x, int y, const Member& member) {
        const auto [place, is_new] = m_numbers.try_emplace(keyOf(x, y), m_squares.size());
        if (is_new) {
            m_squares.push_back({x, y, {}});
        }
        m_squares[place->second].members.push_back(member);
    }

    const std::vector<Square>& squares() const { return m_squares; }
    // Its number, or squares().size() if nobody is there.
    std::size_t find(int x, int y) const {
        const auto found = m_numbers.find(keyOf(x, y));
        return found == m_numbers.end() ? m_squares.size() : found->second;
    }

private:
    static std::uint64_t keyOf(int x, int y) {
        return static_cast<std::uint64_t>(static_cast<std::uint32_t>(x)) << 32 | static_cast<std::uint32_t>(y);
    }

    std::vector<Square> m_squares;
    std::unordered_map<std::uint64_t, std::size_t> m_numbers;  // only to look one up: its order is never used
};

template <class Function>
void forEachMember(const SquareGrid::Square& square, Function function) {
    std::for_each(square.members.rbegin(), square.members.rend(), function);
}

// --- Events ---

RideEvent touchEvent(RideEventKind kind, const Body& body, RiderId rider, RiderId other, const Touch& touch) {
    return {.kind = kind, .rider = rider, .other = other, .place = touch.place, .velocity = body.vel, .normal = touch.normal, .strength = touch.impulse};
}

void sendHop(Ride& ride, const Bike& bike, RiderId other, const Touch& touch) {
    if (touch.is_hop) {
        ride.send(touchEvent(RideEventKind::HOP, bike.body, bike.racer, other, touch));
    }
}

// --- What stands still ---

// What a bike or a body hits that isn't moved by it: a wall, unless one of these says what else.
struct Thing {
    int object_kind = -1;
    VehicleId vehicle = {};
    bool rings = false;  // a blow on it can be heard: in the original only on boxes and triangles
    ObjectId object = {};
};

RideEvent touchEvent(RideEventKind kind, const Body& body, RiderId rider, const Thing& thing, const Touch& touch) {
    RideEvent event = touchEvent(kind, body, rider, RiderId(), touch);
    event.object_kind = thing.object_kind;
    event.vehicle = thing.vehicle;
    event.object = thing.object;
    return event;
}

void bikeHitsThing(Ride& ride, Bike& bike, const Touch& touch, const Thing& thing) {
    const auto send = [&](RideEventKind kind) { ride.send(touchEvent(kind, bike.body, bike.racer, thing, touch)); };
    if (touch.impulse > HARD_HIT) {
        bike.hit_hard = true;
    }
    if (touch.is_hop) {
        send(RideEventKind::HOP);
    }
    if (touch.is_scraping) {
        RideEvent sparks = touchEvent(RideEventKind::WALL_SPARKS, bike.body, bike.racer, thing, touch);
        sparks.place = touch.scrape_place;
        sparks.normal = touch.scrape_normal;
        ride.send(sparks);
    }
    if (touch.impulse > 0) {
        send(thing.vehicle ? RideEventKind::HIT_VEHICLE : thing.object_kind < 0 ? RideEventKind::HIT_WALL : RideEventKind::HIT_OBJECT);
    }
}

template <class BodyTest>
void riderHitsThing(Ride& ride, RiderBody& body, const Thing& thing, BodyTest test_body) {
    const Touch touch = test_body(body.body);
    if (touch.impulse > 0) {
        const RideEventKind kind = thing.vehicle           ? RideEventKind::RIDER_HIT_VEHICLE
                                   : thing.object_kind < 0 ? RideEventKind::RIDER_HIT_WALL
                                                           : RideEventKind::RIDER_HIT_OBJECT;
        RideEvent hit = touchEvent(kind, body.body, body.racer, thing, touch);
        hit.is_silent = body.on_bike || !thing.vehicle;
        ride.send(hit);
    }
    // A blow that touches something is used up.
    RiderAttack& attack = body.attack;
    if (attack.blow_live && !attack.has_hit) {
        const Touch stopped = test_body(attack.body);
        if (stopped.impulse != 0) {
            attack.has_hit = true;
            RideEvent hit = touchEvent(RideEventKind::BLOW_ON_THING, attack.body, body.racer, thing, stopped);
            hit.weapon = attack.weapon;
            hit.move = attack.move;
            hit.is_silent = !thing.rings;
            hit.body_strength = touch.impulse;
            ride.send(hit);
        }
    }
}

// Everybody in the square against one thing.
template <class BikeTest, class BodyTest>
void collideSquare(Ride& ride, const SquareGrid::Square& square, const Thing& thing, BikeTest test_bike, BodyTest test_body) {
    forEachMember(square, [&](const Member& member) {
        if (member.kind == Member::Kind::BIKE) {
            bikeHitsThing(ride, member.rider->machine, test_bike(member.rider->machine), thing);
        } else if (member.kind == Member::Kind::BODY) {
            riderHitsThing(ride, member.rider->body, thing, test_body);
        } else {
            test_body(ride.world.people.find(member.person)->body);
        }
    });
}

void collideWithBox(Ride& ride, const SquareGrid::Square& square, int object_kind, const Wall& box) {
    collideSquare(ride, square, {.object_kind = object_kind, .rings = true}, [&](Bike& bike) { return RR_bikeHitBox(ride, bike, box); },
                  [&](Body& body) { return RR_bodyHitBox(ride, body, box); });
}

void collideWithPost(Ride& ride, const SquareGrid::Square& square, int object_kind, const Post& post) {
    collideSquare(ride, square, {.object_kind = object_kind}, [&](Bike& bike) { return RR_bikeHitPost(bike, post); },
                  [&](Body& body) { return RR_bodyHitPost(body, post); });
}

void collideWithScenery(Ride& ride, const SquareGrid::Square& square, const SceneryItem& item) {
    if (isTaken(ride.world, item)) {
        return;
    }
    const ObjectKind& kind = ride.ground.map.object_kinds[item.kind];
    if (kind.is_box) {
        collideWithBox(ride, square, item.kind, boxOf(kind, item.position, item.rotation, item.scale));
        return;
    }
    collideWithPost(ride, square, item.kind, postOf(kind, item));
}

void collideWithWall(Ride& ride, const SquareGrid::Square& square, const Wall& wall) {
    switch (wall.kind) {
        case WallKind::SHEET:
            collideSquare(ride, square, {}, [&](Bike& bike) { return RR_bikeHitWall(bike, wall); },
                          [&](Body& body) { return RR_bodyHitWall(body, wall); });
            break;
        case WallKind::BOX:
            collideSquare(ride, square, {.rings = true}, [&](Bike& bike) { return RR_bikeHitWallBox(ride, bike, wall); },
                          [&](Body& body) { return RR_bodyHitBox(ride, body, wall); });
            break;
        case WallKind::TRIANGLE:
            collideSquare(ride, square, {.rings = true}, [&](Bike& bike) { return RR_bodyHitTri(ride, bike.body, wall); },
                          [&](Body& body) { return RR_bodyHitTri(ride, body, wall); });
            break;
    }
}

// The track's cells, 8 by 8 squares in each. x and y of a SquareGrid::Square here count over the whole world.
class StaticSquares {
public:
    explicit StaticSquares(const WorldMap& map) : m_map(map), m_half(map.width * map.cell_size >> 1) {}

    // Nobody outside of the world touches anything. The original doesn't check that.
    void add(const Member& member, const Vec3f& place) {
        const int x = squareAt(place.x);
        const int y = squareAt(place.y);
        if (x != OUTSIDE && y != OUTSIDE) {
            m_grid.add(x, y, member);
        }
    }

    const std::vector<SquareGrid::Square>& squares() const { return m_grid.squares(); }
    const WorldCell& cellOf(const SquareGrid::Square& square) const { return m_map.cell(square.x / WorldCell::SQUARES, square.y / WorldCell::SQUARES); }
    // Whether there is a cell at that place.
    bool isInWorld(const Vec3f& place) const {
        const int x = squareAt(place.x);
        const int y = squareAt(place.y);
        return x != OUTSIDE && y != OUTSIDE && m_map.cell(x / WorldCell::SQUARES, y / WorldCell::SQUARES).exists;
    }
    static int numberInCell(int square) { return square % WorldCell::SQUARES; }
    // Where the square begins, in metres.
    float cornerOf(int square) const {
        const float cell_corner = static_cast<float>(m_map.cell_size * (square / WorldCell::SQUARES) - m_half) * METRES_PER_UNIT;
        return cell_corner + static_cast<float>(numberInCell(square)) * STATIC_SQUARE_SIZE;
    }

private:
    static constexpr int OUTSIDE = NO_STATIC_SQUARE;
    static constexpr float METRES_PER_UNIT = 1.0f / GROUND_UNITS_PER_METRE;

    int squareAt(float place) const { return staticSquareAt(m_map, place); }

    const WorldMap& m_map;
    int m_half;  // of the world's width, in ground units
    SquareGrid m_grid;
};

// Whether something at that place, which is in the world itself, can touch somebody in the square.
bool isNearSquare(const StaticSquares& grid, const SquareGrid::Square& square, const Vec3f& place, float reach = OBJECT_REACH) {
    const auto is_near = [reach](float position, float corner) {
        return !(position + reach < corner) && !(position - reach > corner + STATIC_SQUARE_SIZE);
    };
    return grid.cellOf(square).exists && is_near(place.x, grid.cornerOf(square.x)) && is_near(place.y, grid.cornerOf(square.y));
}

// Two who touch the same one in one step both get it.
void touchPickups(Ride& ride, const StaticSquares& grid) {
    std::vector<PickupPlace> left;
    for (PickupPlace& pickup : ride.world.race.pickups) {
        const bool is_there = grid.isInWorld(pickup.position);
        bool is_taken = false;
        for (const SquareGrid::Square& square : grid.squares()) {
            if (is_there && isNearSquare(grid, square, pickup.position)) {
                forEachMember(square, [&](const Member& member) {
                    is_taken = (member.kind == Member::Kind::BODY && RR_riderTouchPickup(ride, *member.rider, pickup)) || is_taken;
                });
            }
        }
        if (!is_taken) {
            left.push_back(pickup);
        }
    }
    ride.world.race.pickups = std::move(left);
}

// Signs, against everybody in all squares near them.
void RR_collidePlacedRun(Ride& ride, const StaticSquares& grid) {
    for (const PlacedObject& object : ride.world.placed_objects) {
        const ObjectKind& kind = ride.ground.map.object_kinds[object.kind];
        if (kind.is_pickup || !grid.isInWorld(object.position)) {
            continue;  // pickups that can be taken are in RaceState::pickups
        }
        const Vec3f& place = object.position;
        const Wall box = boxOf(kind, place, object.rotation);
        const Post post = postOf(kind, object);
        for (const SquareGrid::Square& square : grid.squares()) {
            if (!isNearSquare(grid, square, place)) {
                continue;
            }
            if (kind.is_box) {
                collideWithBox(ride, square, object.kind, box);
            } else {
                collideWithPost(ride, square, object.kind, post);
            }
        }
    }
}

// --- Objects of mods ---

// Seen from the object as long as this lives: its movement is taken off the body's, so it stands still.
class FromObject {
public:
    FromObject(Body& body, const MovingObject& object) : m_body(body), m_step(RR_vec3Sub(object.pos_next, object.pos)), m_vel(object.vel) { move(RR_vec3Negate(m_step), RR_vec3Negate(m_vel)); }
    ~FromObject() { move(m_step, m_vel); }
    FromObject(const FromObject&) = delete;
    FromObject& operator=(const FromObject&) = delete;

private:
    void move(const Vec3f& step, const Vec3f& vel) {
        m_body.step = RR_vec3Add(m_body.step, step);
        m_body.pos_next = RR_vec3Add(m_body.pos_next, step);
        m_body.vel = RR_vec3Add(m_body.vel, vel);
        m_body.vel_next = RR_vec3Add(m_body.vel_next, vel);
        m_body.spheres_ready = false;
    }

    Body& m_body;
    Vec3f m_step, m_vel;
};

// A loose one takes only a part of the speed, the less the lighter it is, and gets as much itself.
template <class Test>
Touch hitObject(MovingObject& object, const ObjectKind& kind, Body& body, Test test) {
    const Vec3f impulse = body.impulse, ang_impulse = body.ang_impulse;
    Touch touch;
    {
        const FromObject seen(body, object);
        touch = test();
    }
    if (object.is_loose && touch.impulse > 0) {
        const float mass = massOf(kind, object);
        const float share = mass / (mass + body.params.mass);
        body.impulse = RR_vec3Lerp(impulse, body.impulse, share);
        body.ang_impulse = RR_vec3Lerp(ang_impulse, body.ang_impulse, share);
        touch.impulse *= share;
        pushLoose(kind, object, touch.place, RR_vec3Scale(touch.normal, -touch.impulse));
    }
    return touch;
}

void collideWithObject(Ride& ride, const StaticSquares& grid, ObjectId id) {
    constexpr float BIKE_REACH = 4;  // metres
    MovingObject& object = *ride.world.objects.find(id);
    const ObjectKind& kind = ride.ground.map.object_kinds[static_cast<std::size_t>(object.kind)];
    if (!canBeHit(object, kind)) {
        return;
    }
    const float reach = RR_maxF(reachOf(kind, object) + BIKE_REACH, OBJECT_REACH) + RR_vec3Distance(object.pos, object.pos_next);
    const Wall box = boxOf(kind, object, object.pos);
    const Post post = postOf(kind, object, object.pos);
    for (const SquareGrid::Square& square : grid.squares()) {
        if (isNearSquare(grid, square, object.pos, reach)) {
            collideSquare(ride, square, {.object_kind = object.kind, .rings = kind.is_box, .object = id},
                          [&](Bike& bike) { return hitObject(object, kind, bike.body, [&] { return kind.is_box ? RR_bikeHitBox(ride, bike, box) : RR_bikeHitPost(bike, post); }); },
                          [&](Body& body) { return hitObject(object, kind, body, [&] { return kind.is_box ? RR_bodyHitBox(ride, body, box) : RR_bodyHitPost(body, post); }); });
        }
    }
}

// Each square's scenery and then its walls, then the signs and at the end what mods have put there.
void RR_collideStaticRun(Ride& ride, const StaticSquares& grid) {
    for (const SquareGrid::Square& square : grid.squares()) {
        const WorldCell& cell = grid.cellOf(square);
        if (!cell.exists) {
            continue;
        }
        const CellSquare& things = cell.square(StaticSquares::numberInCell(square.x), StaticSquares::numberInCell(square.y));
        for (std::uint32_t i = 0; i < things.scenery.count; i++) {
            collideWithScenery(ride, square, cell.scenery[cell.scenery_numbers[things.scenery.first + i]]);
        }
        for (std::uint32_t i = 0; i < things.walls.count; i++) {
            collideWithWall(ride, square, cell.walls[cell.wall_numbers[things.walls.first + i]]);
        }
    }
    RR_collidePlacedRun(ride, grid);
    for (const ObjectId id : byAge(ride.world.objects)) {
        collideWithObject(ride, grid, id);
    }
    touchPickups(ride, grid);
}

// --- What moves ---

void collidePair(Ride& ride, const Member& a, const Member& b) {
    using enum Member::Kind;
    if (a.kind > b.kind) {
        collidePair(ride, b, a);
    } else if (a.kind == BIKE) {
        switch (b.kind) {
            case BIKE: RR_collideBikeBike(ride, *a.rider, *b.rider); break;
            case BODY: RR_collideBikeRider(ride, *a.rider, *b.rider); break;
            case PERSON: RR_collideBikeProp(ride, a.rider->machine, b.person); break;
            case VEHICLE: RR_collideBikeTraffic(ride, a.rider->machine, b.vehicle); break;
        }
    } else if (a.kind == BODY) {
        switch (b.kind) {
            case BODY: RR_collideRiderRider(ride, *a.rider, *b.rider); break;
            case PERSON: RR_collideRiderProp(ride, *a.rider, b.person); break;
            case VEHICLE: RR_collideRiderTraffic(ride, *a.rider, b.vehicle); break;
            case BIKE: break;
        }
    } else if (a.kind == PERSON) {
        SlotList<Person>& people = ride.world.people;
        b.kind == PERSON ? RR_collidePropProp(*people.find(a.person), *people.find(b.person)) : RR_collidePropTraffic(ride, a.person, b.vehicle);
    }
    // Vehicles don't collide here: the traffic keeps out of each other's way (RR_trafficUpdate), and free cars look for whatever they
    // hit while they move (cars/car_solids.hpp).
}

// Each square: the pairs in it, then its members against those of the squares to its left and the three below
// it. So each pair of squares comes up once.
void RR_collideMovingRun(Ride& ride, const SquareGrid& grid) {
    const std::vector<SquareGrid::Square>& squares = grid.squares();
    for (const SquareGrid::Square& square : squares) {
        const std::vector<Member>& members = square.members;
        for (std::size_t a = members.size(); a-- > 0;) {
            for (std::size_t b = a; b-- > 0;) {
                collidePair(ride, members[a], members[b]);
            }
        }
        // The original goes through all squares to find these four, so they come in the order of their numbers.
        std::array<std::size_t, 4> neighbours = {grid.find(square.x - 1, square.y), grid.find(square.x - 1, square.y - 1),
                                                 grid.find(square.x, square.y - 1), grid.find(square.x + 1, square.y - 1)};
        std::ranges::sort(neighbours);
        for (const std::size_t neighbour : neighbours) {
            if (neighbour == squares.size()) {
                break;
            }
            forEachMember(square, [&](const Member& a) {
                forEachMember(squares[neighbour], [&](const Member& b) { collidePair(ride, a, b); });
            });
        }
    }
}

void noteNearest(RiderBody& body, RiderId other, float distance) {
    if (distance < body.nearest_distance) {
        body.next_nearest_distance = body.nearest_distance;
        body.nearest_distance = distance;
        body.next_nearest = body.nearest;
        body.nearest = other;
    } else if (distance < body.next_nearest_distance) {
        body.next_nearest_distance = distance;
        body.next_nearest = other;
    }
}

}  // namespace

// --- One pair ---

// They also feel each other without touching: the one further back is kept off a little, and one may ride in
// the other's slipstream. If only one has crashed, the other may hop over it.
void RR_collideBikeBike(Ride& ride, Rider& a, Rider& b) {
    Bike& bike_a = a.machine;
    Bike& bike_b = b.machine;
    Vec3f way = RR_vec3Sub(bike_a.body.pos, bike_b.body.pos);
    const float distance = RR_vec3Normalize(way);
    if (a.control == RiderControl::PLAYER && b.control == RiderControl::PLAYER) {
        if (distance < PLAYERS_REPEL_DISTANCE) {
            RR_playersRepel(a, b, way, distance);
        }
    } else if (distance < RACERS_REPEL_DISTANCE) {
        RR_racersRepel(a, b, way, distance);
    }
    if (distance < DRAFT_DISTANCE) {
        RR_racersDraft(a, b, way, distance);
    }
    if (!RR_bikeNearBike(bike_a.body, bike_b.body, way, distance)) {
        return;
    }
    Touch touch;
    if (bike_b.tumbling && !bike_a.tumbling) {
        touch = RR_bikeHitBody(bike_a, bike_b.body);
        sendHop(ride, bike_a, bike_b.racer, touch);
    } else if (bike_a.tumbling && !bike_b.tumbling) {
        touch = RR_bikeHitBody(bike_b, bike_a.body);
        sendHop(ride, bike_b, bike_a.racer, touch);
    } else {
        touch = RR_bodyHitBody(bike_a.body, bike_b.body);
    }
    if (touch.impulse > BUMP_MIN_IMPULSE) {
        RR_grudgeBump(ride, a, b);
        RR_racerNoteBump(a, b);
        RR_racerNoteBump(b, a);
    }
    if (touch.impulse > 0) {
        ride.send(touchEvent(RideEventKind::BIKES_TOUCH, bike_a.body, bike_a.racer, bike_b.racer, touch));
    }
}

namespace {

// Only a bike in the air or on its rear wheel hurts him.
void rideInto(Ride& ride, Rider& biker, Rider& victim) {
    Bike& bike = biker.machine;
    RiderBody& body = victim.body;
    Vec3f way = RR_vec3Sub(bike.body.pos, body.body.pos);
    const float distance = RR_vec3Normalize(way);
    if (!RR_bikeNearRider(bike.body, body.body, way, distance)) {
        return;
    }
    const Touch touch = RR_bikeHitBody(bike, body.body);
    sendHop(ride, bike, body.racer, touch);
    if (touch.impulse > 0) {
        ride.send(touchEvent(RideEventKind::HIT_RIDER, bike.body, bike.racer, body.racer, touch));
    }
    const bool lands_on_him = bike.state == BikeState::AIRBORNE || bike.state == BikeState::WHEELIE;
    if (lands_on_him && touch.impulse > RAM_MIN_IMPULSE) {
        RR_racerRamRider(ride, biker, victim, touch.impulse);
        if (touch.impulse > BUMP_MIN_IMPULSE) {
            RR_racerNoteBump(victim, biker);
        }
        if (!body.on_bike) {
            RR_tagPass(ride, biker, victim);
        }
    }
}

}  // namespace

// Never his own rider while he is on it.
void RR_collideBikeRider(Ride& ride, Rider& biker, Rider& rider) {
    if (&biker != &rider || !rider.body.on_bike) {
        rideInto(ride, biker, rider);
    }
    if (&biker != &rider) {
        blowOnBike(ride, rider, biker);
    }
}

// Notes who is near for aiming, and pushes them apart with a quarter of their masses: on a bike a rider's
// body has the mass of both. Then their blows.
void RR_collideRiderRider(Ride& ride, Rider& a, Rider& b) {
    constexpr float MASS_PART = 0.25f;
    RiderBody& body_a = a.body;
    RiderBody& body_b = b.body;
    const float distance = RR_vec3Distance(body_a.body.pos, body_b.body.pos);
    noteNearest(body_a, body_b.racer, distance);
    noteNearest(body_b, body_a.racer, distance);
    if (RR_bodyNearBody(body_a.body, body_b.body, distance)) {
        body_a.body.params.mass *= MASS_PART;
        body_b.body.params.mass *= MASS_PART;
        const Touch touch = RR_bodyHitBody(body_a.body, body_b.body);
        if (touch.impulse > 0) {
            if (touch.impulse > BUMP_MIN_IMPULSE) {
                RR_racerNoteBump(a, b);
                RR_racerNoteBump(b, a);
            }
            RR_racerRamRider(ride, a, b, 0);
            RR_racerRamRider(ride, b, a, 0);
            ride.send(touchEvent(RideEventKind::RIDERS_TOUCH, body_a.body, body_a.racer, body_b.racer, touch));
        }
        body_a.body.params.mass *= 1 / MASS_PART;
        body_b.body.params.mass *= 1 / MASS_PART;
    }
    blowsBetween(ride, a, b);
}

namespace {

Thing thingOf(const World& world, VehicleId id) { return {world.vehicles.find(id)->object_kind, id}; }

// A free car feels what hits it. Whoever hit it bounced off as from something that can't move; it gets the part of that push that goes
// with its own weight.
void pushBack(Vehicle& vehicle, const Body& body, const Touch& touch) {
    if (vehicle.is_free && touch.impulse > 0) {
        const float mass = tuningOf(vehicle).mass;
        const Vec3f way = touch.is_hop ? Vec3f{0, 0, -1} : RR_vec3Negate(touch.normal);
        pushCar(vehicle, touch.place, RR_vec3Scale(way, touch.impulse * mass / (mass + body.params.mass)));
    }
}

}  // namespace

void RR_collideBikeTraffic(Ride& ride, Bike& bike, VehicleId id) {
    const Touch touch = RR_bikeHitVehicle(ride, bike, id);
    bikeHitsThing(ride, bike, touch, thingOf(ride.world, id));
    pushBack(*ride.world.vehicles.find(id), bike.body, touch);
}

void RR_collideRiderTraffic(Ride& ride, Rider& rider, VehicleId id) {
    Vehicle& vehicle = *ride.world.vehicles.find(id);
    const auto first_event = ride.events.size();
    riderHitsThing(ride, rider.body, thingOf(ride.world, id), [&](Body& body) {
        const Touch touch = RR_bodyHitVehicle(ride, body, vehicle);
        // On the bike it is the bike that weighs.
        if (!rider.body.on_bike) {
            pushBack(vehicle, body, touch);
        }
        return touch;
    });
    if (!rider.body.on_bike && first_event < ride.events.size()) {
        const RideEvent touch = ride.events[first_event];
        if (touch.kind == RideEventKind::RIDER_HIT_VEHICLE && touch.strength > HARD_HIT) {
            RideEvent roadkill = touch;
            roadkill.kind = RideEventKind::ROADKILL;
            ride.send(roadkill);
        }
    }
}

// --- People on foot ---

// Whoever is hit harder than they weigh falls. If the bike has crashed, it counts for whoever is to blame for that.
void RR_collideBikeProp(Ride& ride, Bike& bike, PersonId id) {
    Person& person = *ride.world.people.find(id);
    Vec3f way = RR_vec3Sub(bike.body.pos, person.body.pos);
    way.z = 0;
    const float distance = RR_vec3Normalize(way);
    if (!RR_bikeNearProp(bike.body, person.body, way, distance)) {
        return;
    }
    const bool is_upright = person.isUpright();
    const Touch touch = is_upright ? RR_bikeHitProp(bike, person) : RR_bikeHitBody(bike, person.body);
    sendHop(ride, bike, RiderId(), touch);
    if (is_upright && touch.impulse > 0) {
        RideEvent hit = touchEvent(RideEventKind::HIT_PERSON, bike.body, bike.racer, RiderId(), touch);
        hit.person = id;
        ride.send(hit);
    }
    if (touch.impulse > person.body.params.mass) {
        if (Rider* const rider = ride.world.riders.find(bike.tumbling ? bike.blame.racer : bike.racer)) {
            RR_racerRunOverProp(ride, *rider, id, touch.impulse);
        }
    }
}

// A blow, and then their bodies. Left as it is: while a blow can hit, the bodies count as near by where the weapon is.
void RR_collideRiderProp(Ride& ride, Rider& rider, PersonId id) {
    Person& person = *ride.world.people.find(id);
    Body& body = rider.body.body;
    float distance = RR_vec3Distance(body.pos, person.body.pos);
    if (canStrike(ride, rider)) {
        distance = RR_vec3Distance(rider.body.attack.body.pos, person.body.pos);
        strikePerson(ride, rider, id);
    }
    if (!RR_bodyNearBody(body, person.body, distance)) {
        return;
    }
    if (const Touch touch = RR_bodyHitBody(body, person.body); touch.impulse > person.body.params.mass) {
        RR_racerRunOverProp(ride, rider, id, touch.impulse);
    }
}

void RR_collidePropProp(Person& a, Person& b) {
    const bool both_stand = a.state == PersonState::STANDING && b.state == PersonState::STANDING;
    if (!both_stand && RR_bodyNearBody(a.body, b.body, RR_vec3Distance(a.body.pos, b.body.pos))) {
        RR_bodyHitBody(a.body, b.body);
    }
}

// Nobody gets points for it.
void RR_collidePropTraffic(Ride& ride, PersonId id, VehicleId vehicle_id) {
    Person& person = *ride.world.people.find(id);
    Vehicle& vehicle = *ride.world.vehicles.find(vehicle_id);
    const Touch touch = RR_bodyHitVehicle(ride, person.body, vehicle);
    pushBack(vehicle, person.body, touch);
    if (!(touch.impulse > person.body.params.mass)) {
        return;
    }
    if (person.health > 0) {
        RideEvent hit = touchEvent(RideEventKind::PERSON_HIT_BY_VEHICLE, person.body, RiderId(), RiderId(), touch);
        hit.person = id;
        hit.vehicle = vehicle_id;
        hit.object_kind = vehicle.object_kind;
        ride.send(hit);
    }
    person.health = 0;
    person.new_state = PersonState::DOWN;
}

// --- A step ---

void RR_nearestRacersReset(World& world) {
    for (auto [id, rider] : world.riders) {
        if (rider.is_active) {
            rider.body.nearest = {};
            rider.body.nearest_distance = NEAREST_NOBODY;
            rider.body.next_nearest = {};
            rider.body.next_nearest_distance = NEXT_NEAREST_NOBODY;
        }
    }
}

void RR_bikeClearTops(Bike& bike) {
    bike.on_top = {};
    bike.vehicle_under = {};
}

void RR_collideStaticAll(Ride& ride) {
    constexpr int LAST_HOP_STEP = 3;  // then it may hop again
    StaticSquares grid(ride.ground.map);
    for (auto [id, rider] : ride.world.riders) {
        if (!isOutside(rider)) {
            continue;
        }
        Bike& bike = rider.machine;
        RR_bikeClearTops(bike);
        bike.hit_hard = false;
        bike.hop_step = 0 < bike.hop_step && bike.hop_step < LAST_HOP_STEP ? bike.hop_step + 1 : 0;
        grid.add({Member::Kind::BIKE, &rider}, bike.body.pos_next);
        grid.add({Member::Kind::BODY, &rider}, rider.body.body.pos_next);
    }
    for (const PersonId id : byAge(ride.world.people)) {
        const Person& person = *ride.world.people.find(id);
        if (!person.isUpright()) {
            grid.add({.kind = Member::Kind::PERSON, .person = id}, person.body.pos_next);
        }
    }
    RR_collideStaticRun(ride, grid);
}

namespace {

// ORIGINAL BUG without an effect: `half` is meant to be half of the world's width in metres, but is in ground units. It only moves the
// squares' numbers.
int movingSquareAt(const WorldMap& map, float place) {
    const float half = static_cast<float>(map.width * map.cell_size) * 0.5f;
    return wholePart(place + half) >> MOVING_SQUARE_SHIFT;
}

// The original looks for what a bike can touch one square further, which is enough for its cars and trucks. Of a mod's vehicle that is
// longer the ends reach beyond that.
void collideFarEnds(Ride& ride) {
    constexpr float SQUARE = 1 << MOVING_SQUARE_SHIFT;
    constexpr float ROOM = 5;  // metres, for the other one and for how far both move in a step
    for (const VehicleId id : byAge(ride.world.vehicles)) {
        const Vehicle& vehicle = *ride.world.vehicles.find(id);
        const float reach = (vehicle.length + vehicle.width) * 0.5f + ROOM;
        if (vehicle.added < 0 || !vehicle.is_driving || reach < SQUARE) {
            continue;
        }
        const Vec3f place = vehicle.body.pos;
        const auto collideIfFar = [&](const Member& other, const Vec3f& pos) {
            const auto isNextTo = [&](float a, float b) { return std::abs(movingSquareAt(ride.ground.map, a) - movingSquareAt(ride.ground.map, b)) <= 1; };
            const bool is_done = isNextTo(place.x, pos.x) && isNextTo(place.y, pos.y);
            if (!is_done && RR_vec3DistanceSq(place, pos) < reach * reach) {
                collidePair(ride, other, {.kind = Member::Kind::VEHICLE, .vehicle = id});
            }
        };
        for (auto [rider_id, rider] : ride.world.riders) {
            if (isOutside(rider)) {
                collideIfFar({Member::Kind::BIKE, &rider}, rider.machine.body.pos_next);
                collideIfFar({Member::Kind::BODY, &rider}, rider.body.body.pos_next);
            }
        }
        for (const PersonId person : byAge(ride.world.people)) {
            collideIfFar({.kind = Member::Kind::PERSON, .person = person}, ride.world.people.find(person)->body.pos_next);
        }
    }
}

}  // namespace

void RR_collideMovingAll(Ride& ride) {
    const WorldMap& map = ride.ground.map;
    const auto squareAt = [&](float place) { return movingSquareAt(map, place); };
    RR_nearestRacersReset(ride.world);
    SquareGrid grid;
    for (auto [id, rider] : ride.world.riders) {
        if (isOutside(rider)) {
            const Vec3f& bike = rider.machine.body.pos_next;
            const Vec3f& body = rider.body.body.pos_next;
            grid.add(squareAt(bike.x), squareAt(bike.y), {Member::Kind::BIKE, &rider});
            grid.add(squareAt(body.x), squareAt(body.y), {Member::Kind::BODY, &rider});
        }
    }
    for (const PersonId id : byAge(ride.world.people)) {
        const Vec3f& body = ride.world.people.find(id)->body.pos_next;
        grid.add(squareAt(body.x), squareAt(body.y), {.kind = Member::Kind::PERSON, .person = id});
    }
    for (const VehicleId id : byAge(ride.world.vehicles)) {
        const Vehicle& vehicle = *ride.world.vehicles.find(id);
        if (vehicle.is_driving) {
            grid.add(squareAt(vehicle.body.pos.x), squareAt(vehicle.body.pos.y), {.kind = Member::Kind::VEHICLE, .vehicle = id});
        }
    }
    RR_collideMovingRun(ride, grid);
    collideFarEnds(ride);
}

void RR_collideAll(Ride& ride) {
    RR_collideStaticAll(ride);
    RR_collideMovingAll(ride);
    for (auto [id, rider] : ride.world.riders) {
        if (isOutside(rider) && rider.body.on_bike) {
            RR_riderImpulsesToBike(rider.body, rider.machine);
        }
    }
}
