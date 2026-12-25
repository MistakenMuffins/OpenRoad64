#include "game/physics/collisions.hpp"

#include <algorithm>
#include <array>
#include <cstddef>
#include <unordered_map>
#include <vector>

#include "game/core/numbers.hpp"
#include "game/physics/collide.hpp"
#include "game/physics/draft.hpp"
#include "game/physics/rider_step.hpp"

namespace {

constexpr float BUMP_MIN_IMPULSE = 100;  // the weakest hit that counts between riders
constexpr float RAM_MIN_IMPULSE = 40;    // the weakest of a landing bike that hurts
constexpr float BLAME_TIME = 2;          // seconds that a rider is to blame for whom he hit

constexpr float PLAYERS_REPEL_DISTANCE = 75;
constexpr float RACERS_REPEL_DISTANCE = 50;
constexpr float DRAFT_DISTANCE = 25;

constexpr float NEAREST_NOBODY = 10000;
constexpr float NEXT_NEAREST_NOBODY = 11000;

constexpr int MOVING_SQUARE_SHIFT = 3;       // the moving grid's squares are 8 metres wide
constexpr float STATIC_SQUARE_SIZE = 31.25f;  // and the static grid's this
constexpr float OBJECT_REACH = 10;           // placed objects are tested in the squares this near

// Sizes of objects are in centimetres.
constexpr float HALF_IN_METRES = 0.005f;
constexpr float IN_METRES = 0.01f;
constexpr float SQUARE_TO_CIRCLE = 1.41f;  // the radius around a square, from half its side
constexpr float YOUNG_TREE_HEIGHT = 2;
constexpr float YOUNG_TREE_HARDNESS = 0.33f;

// --- The grids ---

// A bike, or a rider's body, which is there even while he is on the bike.
struct Member {
    Rider* rider;
    bool is_bike;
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

// --- Blame ---

void setBlame(Rider& victim, RiderId racer, int chain) {
    for (Blame* blame : {&victim.machine.blame, &victim.body.blame}) {
        blame->racer = racer;
        blame->chain = chain;
    }
}
void setBlameTime(Rider& victim) {
    victim.machine.blame.time = BLAME_TIME;
    victim.body.blame.time = BLAME_TIME;
}
void setLastHitter(Rider& victim, RiderId hitter) {
    victim.machine.blame.last_hitter = hitter;
    victim.body.blame.last_hitter = hitter;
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

// What the static tests need of a wall or an object. `object_kind` is -1 for a wall.
void bikeHitsStatic(Ride& ride, Bike& bike, const Touch& touch, int object_kind) {
    if (touch.impulse > HARD_HIT) {
        bike.hit_hard = true;
    }
    sendHop(ride, bike, {}, touch);
    if (touch.is_scraping) {
        RideEvent sparks = touchEvent(RideEventKind::WALL_SPARKS, bike.body, bike.racer, {}, touch);
        sparks.place = touch.scrape_place;
        sparks.normal = touch.scrape_normal;
        sparks.object_kind = object_kind;
        ride.send(sparks);
    }
    if (touch.impulse > 0) {
        RideEvent hit = touchEvent(object_kind < 0 ? RideEventKind::HIT_WALL : RideEventKind::HIT_OBJECT, bike.body, bike.racer, {}, touch);
        hit.object_kind = object_kind;
        ride.send(hit);
    }
}

void riderHitsStatic(Ride& ride, const RiderBody& body, const Touch& touch, int object_kind) {
    if (touch.impulse > 0) {
        RideEvent hit = touchEvent(object_kind < 0 ? RideEventKind::RIDER_HIT_WALL : RideEventKind::RIDER_HIT_OBJECT, body.body, body.racer, {}, touch);
        hit.object_kind = object_kind;
        ride.send(hit);
    }
    // Later, with the attacks: a blow that touches something is used up.
}

// Everybody in the square against one thing.
template <class BikeTest, class BodyTest>
void collideSquare(Ride& ride, const SquareGrid::Square& square, int object_kind, BikeTest test_bike, BodyTest test_body) {
    forEachMember(square, [&](const Member& member) {
        if (member.is_bike) {
            bikeHitsStatic(ride, member.rider->machine, test_bike(member.rider->machine), object_kind);
        } else {
            riderHitsStatic(ride, member.rider->body, test_body(member.rider->body.body), object_kind);
        }
    });
}

// a and b are the lower corners of its front side.
Wall boxOf(const ObjectKind& kind, const Vec3f& position, const Quat& rotation) {
    const float half_width = static_cast<float>(kind.width_cm) * HALF_IN_METRES;
    const float half_depth = static_cast<float>(kind.depth_cm) * HALF_IN_METRES;
    Wall box;
    box.kind = WallKind::BOX;
    box.a = RR_vec3Add(RR_quatRotate(rotation, {-half_width, -half_depth, 0}), position);
    box.b = RR_vec3Add(RR_quatRotate(rotation, {half_width, -half_depth, 0}), position);
    box.height = static_cast<float>(kind.height_cm) * IN_METRES;
    box.thickness = static_cast<float>(kind.depth_cm) * IN_METRES;
    return box;
}

void collideWithBox(Ride& ride, const SquareGrid::Square& square, int object_kind, const Wall& box) {
    collideSquare(ride, square, object_kind, [&](Bike& bike) { return RR_bikeHitBox(ride, bike, box); },
                  [&](Body& body) { return RR_bodyHitBox(ride, body, box); });
}

void collideWithPost(Ride& ride, const SquareGrid::Square& square, int object_kind, const Post& post) {
    collideSquare(ride, square, object_kind, [&](Bike& bike) { return RR_bikeHitPost(bike, post); },
                  [&](Body& body) { return RR_bodyHitPost(body, post); });
}

void collideWithScenery(Ride& ride, const SquareGrid::Square& square, const SceneryItem& item) {
    const ObjectKind& kind = ride.ground.map.object_kinds[item.kind];
    if (kind.is_box) {
        collideWithBox(ride, square, item.kind, boxOf(kind, item.position, item.rotation));
        return;
    }
    const bool is_young_tree = kind.group == ObjectGroup::TREES && item.height < YOUNG_TREE_HEIGHT;
    collideWithPost(ride, square, item.kind,
                    {.place = item.position,
                     .radius = static_cast<float>(kind.width_cm) * SQUARE_TO_CIRCLE * HALF_IN_METRES,
                     .height = item.height,
                     .hardness = is_young_tree ? YOUNG_TREE_HARDNESS : 1.0f});
}

void collideWithWall(Ride& ride, const SquareGrid::Square& square, const Wall& wall) {
    constexpr int NO_OBJECT = -1;
    switch (wall.kind) {
        case WallKind::SHEET:
            collideSquare(ride, square, NO_OBJECT, [&](Bike& bike) { return RR_bikeHitWall(bike, wall); },
                          [&](Body& body) { return RR_bodyHitWall(body, wall); });
            break;
        case WallKind::BOX:
            collideSquare(ride, square, NO_OBJECT, [&](Bike& bike) { return RR_bikeHitWallBox(ride, bike, wall); },
                          [&](Body& body) { return RR_bodyHitBox(ride, body, wall); });
            break;
        case WallKind::TRIANGLE:
            collideSquare(ride, square, NO_OBJECT, [&](Bike& bike) { return RR_bodyHitTri(ride, bike.body, wall); },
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
    static int numberInCell(int square) { return square % WorldCell::SQUARES; }
    // Where the square begins, in metres.
    float cornerOf(int square) const {
        const float cell_corner = static_cast<float>(m_map.cell_size * (square / WorldCell::SQUARES) - m_half) * METRES_PER_UNIT;
        return cell_corner + static_cast<float>(numberInCell(square)) * STATIC_SQUARE_SIZE;
    }

private:
    static constexpr int OUTSIDE = -1;
    static constexpr float METRES_PER_UNIT = 1.0f / GROUND_UNITS_PER_METRE;

    int squareAt(float place) const {
        const float from_corner = place * GROUND_UNITS_PER_METRE + static_cast<float>(m_half);
        if (!(from_corner >= 0 && from_corner < static_cast<float>(m_map.width * m_map.cell_size))) {
            return OUTSIDE;
        }
        const int cell = wholePart(from_corner / static_cast<float>(m_map.cell_size));
        const int square = wholePart(from_corner - static_cast<float>(cell * m_map.cell_size)) * WorldCell::SQUARES / m_map.cell_size;
        return cell * WorldCell::SQUARES + square;
    }

    const WorldMap& m_map;
    int m_half;  // of the world's width, in ground units
    SquareGrid m_grid;
};

// Signs, against everybody in all squares near them.
void RR_collidePlacedRun(Ride& ride, const StaticSquares& grid) {
    for (const PlacedObject& object : ride.world.placed_objects) {
        const ObjectKind& kind = ride.ground.map.object_kinds[object.kind];
        if (kind.is_pickup) {
            continue;  // later
        }
        const Vec3f& place = object.position;
        const Wall box = boxOf(kind, place, object.rotation);
        const Post post = {.place = place,
                           .radius = static_cast<float>(kind.width_cm) * HALF_IN_METRES,
                           .height = static_cast<float>(kind.height_cm) * IN_METRES,
                           .hardness = 1};
        const auto is_near = [](float position, float corner) {
            return !(position + OBJECT_REACH < corner) && !(position - OBJECT_REACH > corner + STATIC_SQUARE_SIZE);
        };
        for (const SquareGrid::Square& square : grid.squares()) {
            if (!grid.cellOf(square).exists || !is_near(place.x, grid.cornerOf(square.x)) || !is_near(place.y, grid.cornerOf(square.y))) {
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

// Each square's scenery and then its walls, and at the end the signs.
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
}

// --- What moves ---

void collidePair(Ride& ride, const Member& a, const Member& b) {
    if (a.is_bike) {
        b.is_bike ? RR_collideBikeBike(ride, *a.rider, *b.rider) : RR_collideBikeRider(ride, *a.rider, *b.rider);
    } else {
        b.is_bike ? RR_collideBikeRider(ride, *b.rider, *a.rider) : RR_collideRiderRider(ride, *a.rider, *b.rider);
    }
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

// --- What a hit does ---

// It takes impulse^2 / 1000 of the health. If the attacker himself is out of control because of somebody
// else, that one is to blame, and the chain gets one longer.
// Later, with the scores: the racer events, the grudges and the points for a knockout. ORIGINAL BUG there: in a
// chain the points go to the attacker, although the event goes to the one to blame.
void RR_racerRamRider(Ride& ride, Rider& attacker, Rider& victim, float impulse) {
    constexpr float HEALTH_PER_IMPULSE_SQ = 0.001f;
    RiderBody& body = victim.body;
    if (!body.on_bike || !(body.health > 0)) {
        return;
    }
    if (impulse < body.max_health) {
        body.health -= impulse * impulse * HEALTH_PER_IMPULSE_SQ;
        if (body.health < 0) {
            body.health = 0;
        }
    } else {
        body.health = 0;
    }
    const RiderId attacker_id = attacker.machine.racer;
    const Blame to_blame = attacker.machine.blame;
    const bool is_chain = to_blame.racer && to_blame.racer != attacker_id;
    setLastHitter(victim, attacker_id);
    if (body.health == 0) {
        if (is_chain) {
            setBlame(victim, to_blame.racer, to_blame.chain + 1);
        } else {
            setBlame(victim, attacker_id, 0);
        }
        ride.send({.kind = RideEventKind::KNOCKED_OUT, .rider = body.racer, .other = attacker_id, .place = body.body.pos, .velocity = body.body.vel, .strength = impulse});
        return;
    }
    setBlameTime(victim);
    if (is_chain && to_blame.racer != body.racer) {
        setBlame(victim, to_blame.racer, to_blame.chain + 1);
    } else {
        setBlame(victim, {}, 0);
    }
}

void RR_racerNoteBump(const Rider& attacker, Rider& victim) {
    if (!victim.body.on_bike || !(victim.body.health > 0) || victim.machine.blame.racer) {
        return;
    }
    const RiderId attacker_id = attacker.machine.racer;
    const Blame& to_blame = attacker.machine.blame;
    setLastHitter(victim, attacker_id);
    setBlameTime(victim);
    if (!to_blame.racer) {
        setBlame(victim, {}, 0);
    } else if (to_blame.racer != attacker_id && to_blame.racer != victim.machine.racer) {
        setBlame(victim, to_blame.racer, to_blame.chain + 1);
    } else {
        setBlame(victim, attacker_id, 0);
    }
}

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
        // Later: they bear each other a grudge. ORIGINAL BUG there, see the decomp's RR_grudgeBump.
        RR_racerNoteBump(a, b);
        RR_racerNoteBump(b, a);
    }
    if (touch.impulse > 0) {
        ride.send(touchEvent(RideEventKind::BIKES_TOUCH, bike_a.body, bike_a.racer, bike_b.racer, touch));
    }
}

// Never his own rider while he is on it. It only hurts from a bike in the air or on its rear wheel.
void RR_collideBikeRider(Ride& ride, Rider& biker, Rider& victim) {
    Bike& bike = biker.machine;
    RiderBody& body = victim.body;
    if (&biker == &victim && body.on_bike) {
        return;
    }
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
        // Later: in a game of tag, one who is on foot passes it on.
    }
    // Later, with the attacks: his blow may land on the bike.
}

// Notes who is near for aiming, and pushes them apart with a quarter of their masses: on a bike a rider's
// body has the mass of both.
void RR_collideRiderRider(Ride& ride, Rider& a, Rider& b) {
    constexpr float MASS_PART = 0.25f;
    RiderBody& body_a = a.body;
    RiderBody& body_b = b.body;
    const float distance = RR_vec3Distance(body_a.body.pos, body_b.body.pos);
    noteNearest(body_a, body_b.racer, distance);
    noteNearest(body_b, body_a.racer, distance);
    if (!RR_bodyNearBody(body_a.body, body_b.body, distance)) {
        return;
    }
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
    // Later, with the attacks: their blows.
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
}

void RR_collideStaticAll(Ride& ride) {
    constexpr int LAST_HOP_STEP = 3;  // then it may hop again
    StaticSquares grid(ride.ground.map);
    for (auto [id, rider] : ride.world.riders) {
        if (!rider.is_active) {
            continue;
        }
        Bike& bike = rider.machine;
        RR_bikeClearTops(bike);
        bike.hit_hard = false;
        bike.hop_step = 0 < bike.hop_step && bike.hop_step < LAST_HOP_STEP ? bike.hop_step + 1 : 0;
        grid.add({&rider, true}, bike.body.pos_next);
        grid.add({&rider, false}, rider.body.body.pos_next);
    }
    RR_collideStaticRun(ride, grid);
}

void RR_collideMovingAll(Ride& ride) {
    const WorldMap& map = ride.ground.map;
    // ORIGINAL BUG without an effect: this is meant to be half of the world's width in metres, but is in ground
    // units. It only moves the squares' numbers.
    const float half = static_cast<float>(map.width * map.cell_size) * 0.5f;
    const auto squareAt = [&](float place) { return wholePart(place + half) >> MOVING_SQUARE_SHIFT; };
    RR_nearestRacersReset(ride.world);
    SquareGrid grid;
    for (auto [id, rider] : ride.world.riders) {
        if (rider.is_active) {
            const Vec3f& bike = rider.machine.body.pos_next;
            const Vec3f& body = rider.body.body.pos_next;
            grid.add(squareAt(bike.x), squareAt(bike.y), {&rider, true});
            grid.add(squareAt(body.x), squareAt(body.y), {&rider, false});
        }
    }
    RR_collideMovingRun(ride, grid);
}

void RR_collideAll(Ride& ride) {
    RR_collideStaticAll(ride);
    RR_collideMovingAll(ride);
    for (auto [id, rider] : ride.world.riders) {
        if (rider.is_active && rider.body.on_bike) {
            RR_riderImpulsesToBike(rider.body, rider.machine);
        }
    }
}
