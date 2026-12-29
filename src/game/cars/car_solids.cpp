#include "game/cars/car_solids.hpp"

#include <algorithm>
#include <cmath>

#include "game/core/numbers.hpp"
#include "game/physics/static_things.hpp"
#include "game/things/object_shape.hpp"
#include "game/things/taken_things.hpp"

namespace {

constexpr float CURB = 0.3f;         // what is lower than this over the car's floor, its wheels roll over
constexpr float SLOP = 0.01f;        // so deep in each other two stay, or they would let go of each other in each step
constexpr float MOST_SHIFT = 0.3f;   // metres that it is put out of something in one part of a step
constexpr float BOUNCE = 0.12f;      // of the speed against something that it comes back with
constexpr float BOUNCE_SPEED = 1;    // from here on, in metres a second
constexpr float SCRAPE = 0.25f;      // friction of the body along a wall
constexpr float ON_TOP = 0.7f;       // so far below something's top it is lifted on it instead of pushed away
constexpr float FLOOR_NORMAL = 0.5f;  // a triangle whose normal points up or down more than this is a roof or a floor, not a wall

constexpr Vec3f UP = {0, 0, 1};

constexpr Vec2f leftOf(const Vec2f& way) { return {-way.y, way.x}; }
constexpr Vec2f plus(const Vec2f& place, const Vec2f& way, float times) { return {place.x + way.x * times, place.y + way.y * times}; }

struct Range {
    float from = 0, to = 0;
};

// The car seen from above, and how high its floor is at each place of it.
struct Footprint {
    Vec2f middle;
    Vec2f front, left;
    float half_length = 0, half_width = 0;
    float floor = 0;  // in the middle
    float height = 0;
    Vec2f rise;

    explicit Footprint(const CarBody& car) {
        const Axes& axes = car.axes;
        const Vec3f center = car.placeOf({0, 0, car.shape.height * 0.5f});
        middle = RR_vec3ToVec2(center);
        front = RR_vec3ToVec2(axes.x);
        if (RR_vec2Dot(front, front) < 0.05f) {
            front = RR_vec3ToVec2(axes.z);  // it stands on its nose or its tail
        }
        RR_vec2Normalize(front);
        left = leftOf(front);
        // Leaning no more than a hill does it is as large as on level ground, and its floor goes up with the hill. Lying it is the
        // box around it. In between it changes from one to the other bit by bit: else it could be deep in a wall all at once.
        constexpr float HILL = 0.85f, OVER = 0.5f;  // Axes::z.z
        const float lies = RR_clampF((HILL - axes.z.z) / (HILL - OVER), 0, 1);
        const auto partly = [&](float upright, float lying) { return upright + (lying - upright) * lies; };
        const auto reachAlong = [&](const Vec3f& way) {
            return std::fabs(RR_vec3Dot(axes.x, way)) * car.shape.half_length + std::fabs(RR_vec3Dot(axes.y, way)) * car.shape.half_width +
                   std::fabs(RR_vec3Dot(axes.z, way)) * car.shape.height * 0.5f;
        };
        half_length = partly(car.shape.half_length, reachAlong({front.x, front.y, 0}));
        half_width = partly(car.shape.half_width, reachAlong({left.x, left.y, 0}));
        height = partly(car.shape.height, reachAlong(UP) * 2);
        floor = center.z - height * 0.5f;
        if (axes.z.z > OVER) {
            rise = {-axes.z.x / axes.z.z * (1 - lies), -axes.z.y / axes.z.z * (1 - lies)};
        }
    }
    float reach() const { return half_length + half_width; }
    Range along(const Vec2f& way) const {
        const float at = RR_vec2Dot(middle, way);
        const float half = half_length * std::fabs(RR_vec2Dot(front, way)) + half_width * std::fabs(RR_vec2Dot(left, way));
        return {at - half, at + half};
    }
    // The place of it that is next to `place`.
    Vec2f nearest(const Vec2f& place) const {
        const Vec2f way = RR_vec2Sub(place, middle);
        const Vec2f on_length = plus(middle, front, RR_clampF(RR_vec2Dot(way, front), -half_length, half_length));
        return plus(on_length, left, RR_clampF(RR_vec2Dot(way, left), -half_width, half_width));
    }
    float floorAt(const Vec2f& place) const { return floor + RR_vec2Dot(RR_vec2Sub(place, middle), rise); }
    std::array<Vec2f, 4> corners() const {
        const auto corner = [&](float end, float side) { return plus(plus(middle, front, half_length * end), left, half_width * side); };
        return {corner(1, 1), corner(1, -1), corner(-1, -1), corner(-1, 1)};
    }
};

// Where the two touch, and the shortest way out for the car.
struct SolidTouch {
    Vec3f normal;
    float depth = 0;
    std::array<Vec3f, 2> places;
    int place_count = 0;
};

struct FlatTouch {
    Vec2f normal;
    float depth = 0;
    float cost = 0;
};

Range alongWay(const Solid& solid, const Vec2f& way) {
    Range range = {RR_vec2Dot(solid.corners[0], way), RR_vec2Dot(solid.corners[0], way)};
    for (int i = 1; i < solid.corner_count; i++) {
        const float at = RR_vec2Dot(solid.corners[static_cast<std::size_t>(i)], way);
        range = {RR_minF(range.from, at), RR_maxF(range.to, at)};
    }
    return range;
}

// A round one.
std::optional<FlatTouch> touchRound(const Footprint& car, const Solid& solid) {
    const Vec2f& middle = solid.corners[0];
    Vec2f way = RR_vec2Sub(car.nearest(middle), middle);
    const float distance = RR_vec2Normalize(way);
    if (distance >= solid.radius) {
        return std::nullopt;
    }
    if (distance > 0) {
        return FlatTouch{way, solid.radius - distance, 0};
    }
    // Its middle is in the car: out at the nearest side.
    const Vec2f from_car = RR_vec2Sub(middle, car.middle);
    const float along = RR_vec2Dot(from_car, car.front);
    const float across = RR_vec2Dot(from_car, car.left);
    const float out_end = car.half_length - std::fabs(along);
    const float out_side = car.half_width - std::fabs(across);
    const Vec2f& side = out_end < out_side ? car.front : car.left;
    const float sign = (out_end < out_side ? along : across) > 0 ? -1.0f : 1.0f;
    return FlatTouch{{side.x * sign, side.y * sign}, RR_minF(out_end, out_side) + solid.radius, 0};
}

// Two shapes without dents are apart if they are along one of their sides' normals, and else the one along which they overlap least
// is the way out.
std::optional<FlatTouch> touchCorners(const Footprint& car, const Solid& solid) {
    // Of two ways that are nearly the same the one off the thing's own side is better: else the ends of walls that follow each other
    // stop a car that slides along them.
    constexpr float CAR_SIDE_COST = 0.25f;
    constexpr float SHORT_SIDE = 0.05f;
    FlatTouch best;
    best.cost = 1e9f;
    const auto isApart = [&](const Vec2f& way, float extra_cost) {
        const Range own = car.along(way);
        const Range other = alongWay(solid, way);
        const float forward = other.to - own.from;
        const float back = own.to - other.from;
        if (forward <= 0 || back <= 0) {
            return true;
        }
        const float depth = RR_minF(forward, back);
        if (depth + extra_cost < best.cost) {
            best = {forward <= back ? way : Vec2f{-way.x, -way.y}, depth, depth + extra_cost};
        }
        return false;
    };
    if (isApart(car.front, CAR_SIDE_COST) || isApart(car.left, CAR_SIDE_COST)) {
        return std::nullopt;
    }
    for (int i = 0; i < solid.corner_count; i++) {
        const int next = i + 1 == solid.corner_count ? 0 : i + 1;
        Vec2f side = RR_vec2Sub(solid.corners[static_cast<std::size_t>(next)], solid.corners[static_cast<std::size_t>(i)]);
        if (RR_vec2Normalize(side) > SHORT_SIDE && isApart(leftOf(side), 0)) {
            return std::nullopt;
        }
        if (solid.corner_count == 2) {
            break;
        }
    }
    return best;
}

// The part along `across` of those corners that reach the farthest along `way`.
template <typename Corners>
Range farthestPart(const Corners& corners, int count, const Vec2f& way, const Vec2f& across) {
    constexpr float NEARLY = 0.08f;
    float farthest = -1e9f;
    for (int i = 0; i < count; i++) {
        farthest = RR_maxF(farthest, RR_vec2Dot(corners[static_cast<std::size_t>(i)], way));
    }
    Range part = {1e9f, -1e9f};
    for (int i = 0; i < count; i++) {
        const Vec2f& corner = corners[static_cast<std::size_t>(i)];
        if (RR_vec2Dot(corner, way) >= farthest - NEARLY) {
            const float at = RR_vec2Dot(corner, across);
            part = {RR_minF(part.from, at), RR_maxF(part.to, at)};
        }
    }
    return part;
}

// Side against side they touch along a line, whose two ends count; else in one point.
void findPlaces(const Footprint& car, const Solid& solid, const FlatTouch& flat, float z, SolidTouch& touch) {
    const auto put = [&](const Vec2f& place) { touch.places[static_cast<std::size_t>(touch.place_count++)] = {place.x, place.y, z}; };
    if (solid.corner_count == 1) {
        put(car.nearest(solid.corners[0]));
        return;
    }
    const Vec2f across = leftOf(flat.normal);
    const Range own = farthestPart(car.corners(), 4, {-flat.normal.x, -flat.normal.y}, across);
    const Range other = farthestPart(solid.corners, solid.corner_count, flat.normal, across);
    const float from = RR_maxF(own.from, other.from);
    const float to = RR_minF(own.to, other.to);
    const float edge = car.along(flat.normal).from;
    const auto placeAt = [&](float at) { return Vec2f{flat.normal.x * edge + across.x * at, flat.normal.y * edge + across.y * at}; };
    if (from + 0.2f < to) {
        put(placeAt(from));
        put(placeAt(to));
    } else {
        // A corner in a side: whichever of the two is the shorter part.
        const Range& part = own.to - own.from < other.to - other.from ? own : other;
        put(placeAt(RR_clampF((part.from + part.to) * 0.5f, own.from, own.to)));
    }
}

// The place of a shape that is next to `place`, which may be in it already.
Vec2f nearestIn(const Solid& solid, Vec2f place) {
    if (solid.corner_count == 1) {
        Vec2f way = RR_vec2Sub(place, solid.corners[0]);
        return RR_vec2Normalize(way) > solid.radius ? plus(solid.corners[0], way, solid.radius) : place;
    }
    for (int i = 0; i < solid.corner_count; i++) {
        const Vec2f& from = solid.corners[static_cast<std::size_t>(i)];
        Vec2f side = RR_vec2Sub(solid.corners[static_cast<std::size_t>((i + 1) % solid.corner_count)], from);
        RR_vec2Normalize(side);
        // Its middle is on the inner side of each.
        const Vec2f out = RR_vec2Dot(leftOf(side), RR_vec2Sub(solid.middle, from)) > 0 ? Vec2f{side.y, -side.x} : leftOf(side);
        place = plus(place, out, -RR_maxF(RR_vec2Dot(RR_vec2Sub(place, from), out), 0));
    }
    return place;
}

std::optional<SolidTouch> findTouch(const CarBody& body, const Footprint& car, const Solid& solid) {
    if (RR_vec2DistanceSq(car.middle, solid.middle) > (car.reach() + solid.reach) * (car.reach() + solid.reach)) {
        return std::nullopt;
    }
    // Their heights where they are next to each other, more or less.
    const Vec2f at = car.nearest(solid.middle);
    const float floor = car.floorAt(at);
    const float bottom = solid.bottom + RR_vec2Dot(RR_vec2Sub(nearestIn(solid, car.middle), solid.corners[0]), solid.rise);
    const float top = bottom + solid.height;
    if (top < floor + CURB || bottom > floor + car.height) {
        return std::nullopt;
    }
    const std::optional<FlatTouch> flat = solid.corner_count == 1 ? touchRound(car, solid) : touchCorners(car, solid);
    if (!flat) {
        return std::nullopt;
    }
    SolidTouch touch;
    if (solid.has_top && top - floor < ON_TOP && top - floor < flat->depth + CURB) {
        const Vec2f place = car.nearest(nearestIn(solid, car.middle));
        touch.normal = UP;
        touch.depth = top - floor - CURB;
        touch.places[0] = {place.x, place.y, top};
        touch.place_count = 1;
        return touch;
    }
    touch.normal = {flat->normal.x, flat->normal.y, 0};
    touch.depth = flat->depth;
    // At the height of its weight if the thing is as high as that; a low one lets it tip over.
    const float z = RR_clampF(body.middle.z, RR_maxF(floor, bottom), RR_minF(floor + car.height, top));
    findPlaces(car, solid, *flat, z, touch);
    return touch;
}

// What the car runs into, if that moves.
struct Moving {
    CarBody* body = nullptr;  // null: nothing moves it
    Vec3f vel;                // then this is its speed
};

// Takes the speed of the two against each other away. How much that was at the hardest place.
float pushApart(CarBody& car, const Moving& other, const SolidTouch& touch, float hardness) {
    float hardest = 0;
    const auto closing = [&](const Vec3f& place) {
        return RR_vec3Sub(car.velocityAt(place), other.body != nullptr ? other.body->velocityAt(place) : other.vel);
    };
    const auto pushBoth = [&](const Vec3f& place, const Vec3f& impulse) {
        car.push(place, impulse);
        if (other.body != nullptr) {
            other.body->push(place, RR_vec3Negate(impulse));
        }
    };
    const auto easeOf = [&](const Vec3f& place, const Vec3f& way) { return car.easeAt(place, way) + (other.body != nullptr ? other.body->easeAt(place, way) : 0); };
    // First between the two ends of a line, then at each end what is left there: so flat against a wall it doesn't turn.
    const auto& [one, two] = touch.places;
    const std::array<Vec3f, 5> places = {RR_vec3Lerp(one, two, 0.5f), one, two, one, two};
    const bool is_line = touch.place_count == 2;
    for (int i = is_line ? 0 : 1; i < (is_line ? 5 : 2); i++) {
        const Vec3f& place = places[static_cast<std::size_t>(i)];
        const Vec3f before = closing(place);
        const float speed = -RR_vec3Dot(before, touch.normal);
        if (!(speed > 0)) {
            continue;
        }
        hardest = RR_maxF(hardest, speed);
        const float bounce = speed > BOUNCE_SPEED ? BOUNCE : 0;
        const float push = speed * (1 + bounce) * hardness / easeOf(place, touch.normal);
        pushBoth(place, RR_vec3Scale(touch.normal, push));
        Vec3f along = RR_vec3Reject(closing(place), touch.normal);
        if (touch.normal.z == 0) {
            along.z = 0;
        }
        const float slides = RR_vec3Normalize(along);
        if (slides > 0) {
            pushBoth(place, RR_vec3Scale(along, -RR_minF(push * SCRAPE, slides / easeOf(place, along))));
        }
    }
    return hardest;
}

void note(CarHit& hardest, float strength, const SolidTouch& touch, int object_kind, VehicleId vehicle, ObjectId object = {}) {
    if (strength > hardest.strength) {
        hardest = {strength, touch.places[0], touch.normal, object_kind, vehicle, object};
    }
}

void shift(CarBody& car, const SolidTouch& touch) {
    car.middle = RR_vec3Add(car.middle, RR_vec3Scale(touch.normal, RR_clampF(touch.depth - SLOP, 0, MOST_SHIFT)));
}

// The part of a steep triangle between two heights. Its corners stay in their order.
Solid partAtHeight(const Solid& solid, float from, float to) {
    std::array<Vec3f, 8> corners = {solid.triangle->a, solid.triangle->b, solid.triangle->c};
    int count = 3;
    const auto cut = [&](float height, float side) {
        std::array<Vec3f, 8> left;
        int left_count = 0;
        for (int i = 0; i < count; i++) {
            const Vec3f& p = corners[static_cast<std::size_t>(i)];
            const Vec3f& q = corners[static_cast<std::size_t>((i + 1) % count)];
            const float p_in = (p.z - height) * side;
            const float q_in = (q.z - height) * side;
            if (p_in >= 0) {
                left[static_cast<std::size_t>(left_count++)] = p;
            }
            if ((p_in >= 0) != (q_in >= 0)) {
                left[static_cast<std::size_t>(left_count++)] = RR_vec3Lerp(p, q, p_in / (p_in - q_in));
            }
        }
        corners = left;
        count = left_count;
    };
    cut(from, 1);
    cut(to, -1);
    Solid part = solid;
    part.triangle = nullptr;
    part.has_top = false;
    part.corner_count = RR_minI(count, Solid::MOST_CORNERS);
    for (int i = 0; i < part.corner_count; i++) {
        part.corners[static_cast<std::size_t>(i)] = RR_vec3ToVec2(corners[static_cast<std::size_t>(i)]);
    }
    part.bottom = from;
    part.height = to - from;
    return part;
}

Vec3f normalOf(const Wall& triangle) {
    Vec3f normal = RR_vec3Cross(RR_vec3Sub(triangle.b, triangle.a), RR_vec3Sub(triangle.c, triangle.a));
    RR_vec3Normalize(normal);
    return normal;
}

// A roof or a ceiling: the corners of the car's body that are through it, on the side that the car's middle is on.
float collideFloor(CarBody& car, const Solid& solid, CarHit& hardest) {
    const Wall& triangle = *solid.triangle;
    Vec3f normal = normalOf(triangle);
    if (RR_vec3Dot(RR_vec3Sub(car.middle, triangle.a), normal) < 0) {
        normal = RR_vec3Negate(normal);
    }
    float deepest = 0;
    for (const Vec3f& corner : car.shape.corners) {
        const Vec3f place = car.placeOf(corner);
        const float depth = -RR_vec3Dot(RR_vec3Sub(place, triangle.a), normal);
        if (!(depth > 0 && depth < ON_TOP) || !RR_vec2InTriangleUv(RR_vec3ToVec2(triangle.a), RR_vec3ToVec2(triangle.b), RR_vec3ToVec2(triangle.c), RR_vec3ToVec2(place))) {
            continue;
        }
        const SolidTouch touch = {.normal = normal, .depth = depth, .places = {place}, .place_count = 1};
        note(hardest, pushApart(car, {}, touch, 1), touch, solid.object_kind, {});
        shift(car, touch);
        deepest = RR_maxF(deepest, depth);
    }
    return deepest;
}

std::optional<SolidTouch> findTouchOfAny(const CarBody& car, const Footprint& footprint, const Solid& solid) {
    if (solid.triangle == nullptr) {
        return findTouch(car, footprint, solid);
    }
    if (RR_vec2DistanceSq(footprint.middle, solid.middle) > (footprint.reach() + solid.reach) * (footprint.reach() + solid.reach)) {
        return std::nullopt;
    }
    const float floor = footprint.floorAt(footprint.nearest(solid.middle));
    const Solid part = partAtHeight(solid, floor + CURB, floor + footprint.height);
    return part.corner_count >= 2 ? findTouch(car, footprint, part) : std::nullopt;
}

bool isFloor(const Solid& solid) { return solid.triangle != nullptr && std::fabs(normalOf(*solid.triangle).z) > FLOOR_NORMAL; }

// The four corners of a box, whose front side goes from a to b.
Solid solidOf(const Wall& box) {
    Vec3f along = RR_vec3Sub(box.a, box.b);
    RR_vec3Normalize(along);
    const Vec3f back = RR_vec3Scale(RR_vec3Cross(UP, along), -box.thickness);
    Solid solid;
    solid.corners = {RR_vec3ToVec2(box.a), RR_vec3ToVec2(box.b), RR_vec3ToVec2(RR_vec3Add(box.b, back)), RR_vec3ToVec2(RR_vec3Add(box.a, back))};
    solid.corner_count = 4;
    solid.bottom = box.a.z;
    solid.height = box.height;
    return solid;
}

void surround(Solid& solid) {
    solid.middle = {};
    const float part = 1 / static_cast<float>(solid.corner_count);
    for (int i = 0; i < solid.corner_count; i++) {
        solid.middle = plus(solid.middle, solid.corners[static_cast<std::size_t>(i)], part);
    }
    float reach_sq = 0;
    for (int i = 0; i < solid.corner_count; i++) {
        reach_sq = RR_maxF(reach_sq, RR_vec2DistanceSq(solid.middle, solid.corners[static_cast<std::size_t>(i)]));
    }
    solid.reach = std::sqrt(reach_sq) + solid.radius;
}

}  // namespace

// --- What stands still ---

NearSolids::NearSolids(const Ride& ride, const Vec3f& place, float reach) : m_place(RR_vec3ToVec2(place)), m_reach(reach) {
    const WorldMap& map = ride.ground.map;
    const int from_x = nearestStaticSquare(map, place.x - reach);
    const int from_y = nearestStaticSquare(map, place.y - reach);
    const int to_x = nearestStaticSquare(map, place.x + reach);
    const int to_y = nearestStaticSquare(map, place.y + reach);
    for (int x = from_x; x <= to_x; x++) {
        for (int y = from_y; y <= to_y; y++) {
            const WorldCell& cell = map.cell(x / WorldCell::SQUARES, y / WorldCell::SQUARES);
            if (cell.exists) {
                addSquare(ride.world, cell, cell.square(x % WorldCell::SQUARES, y % WorldCell::SQUARES), map.object_kinds);
            }
        }
    }
    for (const PlacedObject& object : ride.world.placed_objects) {
        const ObjectKind& kind = map.object_kinds[static_cast<std::size_t>(object.kind)];
        if (kind.is_pickup) {
            continue;
        }
        if (kind.is_box) {
            Solid solid = solidOf(boxOf(kind, object.position, object.rotation));
            solid.object_kind = object.kind;
            add(solid);
        } else {
            addPost(postOf(kind, object), object.kind, nullptr);
        }
    }
    addObjects(ride);
}

// Loose ones aren't in the way: they are pushed aside (things/loose_object.cpp).
void NearSolids::addObjects(const Ride& ride) {
    for (const auto [id, object] : ride.world.objects) {
        const ObjectKind& kind = ride.ground.map.object_kinds[static_cast<std::size_t>(object.kind)];
        if (object.is_loose || !canBeHit(object, kind)) {
            continue;
        }
        Solid solid;
        if (kind.is_box) {
            solid = solidOf(boxOf(kind, object, object.pos_next));
        } else {
            const Post post = postOf(kind, object, object.pos_next);
            solid.corners[0] = RR_vec3ToVec2(post.place);
            solid.corner_count = 1;
            solid.radius = post.radius;
            solid.bottom = post.place.z;
            solid.height = post.height;
        }
        solid.object_kind = object.kind;
        solid.object = id;
        solid.vel = object.vel;
        add(solid);
    }
}

bool isObjectComing(const Ride& ride, const Vec3f& place, float reach) {
    constexpr float STANDS = 0.2f;  // metres a second
    for (const auto [id, object] : ride.world.objects) {
        const ObjectKind& kind = ride.ground.map.object_kinds[static_cast<std::size_t>(object.kind)];
        if (!object.is_loose && canBeHit(object, kind) && RR_vec3Length(object.vel) > STANDS && RR_vec3Distance(object.pos_next, place) < reach + reachOf(kind, object)) {
            return true;
        }
    }
    return false;
}

void NearSolids::addSquare(const World& world, const WorldCell& cell, const CellSquare& square, const std::vector<ObjectKind>& kinds) {
    for (std::uint32_t i = 0; i < square.scenery.count; i++) {
        const SceneryItem& item = cell.scenery[cell.scenery_numbers[square.scenery.first + i]];
        if (isTaken(world, item)) {
            continue;
        }
        const ObjectKind& kind = kinds[static_cast<std::size_t>(item.kind)];
        if (kind.is_box) {
            Solid solid = solidOf(boxOf(kind, item.position, item.rotation, item.scale));
            solid.object_kind = item.kind;
            solid.source = &item;
            add(solid);
        } else {
            addPost(postOf(kind, item), item.kind, &item);
        }
    }
    for (std::uint32_t i = 0; i < square.walls.count; i++) {
        addWall(cell.walls[cell.wall_numbers[square.walls.first + i]]);
    }
}

void NearSolids::addWall(const Wall& wall) {
    Solid solid;
    if (wall.kind == WallKind::BOX) {
        solid = solidOf(wall);
    } else if (wall.kind == WallKind::SHEET) {
        solid.corners = {RR_vec3ToVec2(wall.a), RR_vec3ToVec2(wall.b)};
        solid.corner_count = 2;
        solid.bottom = wall.a.z;
        solid.height = wall.height;
        solid.has_top = false;
        Vec2f along = RR_vec2Sub(solid.corners[1], solid.corners[0]);
        const float length = RR_vec2Normalize(along);
        const float rise = length > 0 ? (wall.b.z - wall.a.z) / length : 0;
        solid.rise = {along.x * rise, along.y * rise};
    } else {
        solid.corners = {RR_vec3ToVec2(wall.a), RR_vec3ToVec2(wall.b), RR_vec3ToVec2(wall.c)};
        solid.corner_count = 3;
        solid.triangle = &wall;
    }
    solid.source = &wall;
    add(solid);
}

void NearSolids::addPost(const Post& post, int kind, const void* source) {
    Solid solid;
    solid.corners[0] = RR_vec3ToVec2(post.place);
    solid.corner_count = 1;
    solid.radius = post.radius;
    solid.bottom = post.place.z;
    solid.height = post.height;
    solid.hardness = post.hardness;
    solid.object_kind = kind;
    solid.source = source;
    add(solid);
}

void NearSolids::add(Solid solid) {
    surround(solid);
    const float apart = solid.reach + m_reach;
    if (RR_vec2DistanceSq(solid.middle, m_place) > apart * apart) {
        return;
    }
    // Long walls are around a lot of room that they aren't in.
    if (solid.corner_count == 2 && solid.reach > 0 && RR_vec2SegmentDistance(solid.corners[0], solid.corners[1], m_place) > m_reach) {
        return;
    }
    const auto is_same = [&](const Solid& other) { return solid.source != nullptr && other.source == solid.source; };
    if (std::ranges::none_of(m_solids, is_same)) {
        m_solids.push_back(solid);
    }
}

float NearSolids::collide(CarBody& car, CarHit& hardest) const {
    float deepest = 0;
    for (const Solid& solid : m_solids) {
        if (isFloor(solid)) {
            deepest = RR_maxF(deepest, collideFloor(car, solid, hardest));
            continue;
        }
        const std::optional<SolidTouch> touch = findTouchOfAny(car, Footprint(car), solid);
        if (!touch) {
            continue;
        }
        note(hardest, pushApart(car, {.body = nullptr, .vel = solid.vel}, *touch, solid.hardness), *touch, solid.object_kind, {}, solid.object);
        if (solid.hardness == 1) {
            shift(car, *touch);
            deepest = RR_maxF(deepest, touch->depth);
        }
    }
    return deepest;
}

bool NearSolids::touches(const CarBody& car) const {
    const Footprint footprint(car);
    return std::ranges::any_of(m_solids, [&](const Solid& solid) { return !isFloor(solid) && findTouchOfAny(car, footprint, solid).has_value(); });
}

// --- The other vehicles ---

NearCars::NearCars(Ride& ride, const Vehicle& self, float reach) : m_step_seconds(ride.length.seconds) {
    find(ride, &self, self.body.pos_next, self.body.speed_next, reach);
}

NearCars::NearCars(Ride& ride, const Vec3f& place, float speed, float reach) : m_step_seconds(ride.length.seconds) { find(ride, nullptr, place, speed, reach); }

void NearCars::find(Ride& ride, const Vehicle* self, const Vec3f& place, float speed, float reach) {
    for (auto [id, other] : ride.world.vehicles) {
        if (&other == self || !other.is_driving) {
            continue;
        }
        const Body& body = other.body;
        const float apart = reach + (other.length + other.width) * 0.5f + (body.speed_next + speed) * m_step_seconds;
        if (RR_vec3DistanceSq(body.pos_next, place) > apart * apart) {
            continue;
        }
        // They move one after the other, the oldest first (moveTraffic). Whoever has moved is at the end of this step already.
        const bool has_moved = self == nullptr || other.number < self->number;
        Near near = {.id = id, .vehicle = &other, .has_moved = has_moved, .body = CarBody(other, tuningOf(other)), .from = {}, .way = {}};
        if (other.is_free) {
            near.body.vel = RR_vec3Add(near.body.vel, RR_vec3Scale(body.impulse, near.body.inverse_mass));
            near.body.turnPush(body.ang_impulse);
        } else {
            near.body.vel = RR_vec3Scale(body.axes_next.x, body.speed);
            near.body.spin = {};
        }
        near.from = has_moved ? body.pos : body.pos_next;
        near.way = has_moved ? body.step : RR_vec3Scale(near.body.vel, m_step_seconds);
        m_cars.push_back(near);
    }
}

Solid NearCars::solidAt(const Near& near, float seconds) const {
    const Vec3f place = RR_vec3Add(near.from, RR_vec3Scale(near.way, seconds / m_step_seconds));
    Solid solid = solidOf(freeCarBox(*near.vehicle, place, near.body.axes));
    solid.object_kind = near.vehicle->object_kind;
    surround(solid);
    return solid;
}

float NearCars::collide(CarBody& car, float seconds, CarHit& hardest) {
    float deepest = 0;
    for (Near& near : m_cars) {
        const std::optional<SolidTouch> touch = findTouch(car, Footprint(car), solidAt(near, seconds));
        if (!touch) {
            continue;
        }
        if (near.vehicle->is_free) {
            const Vec3f vel = near.body.vel;
            const Vec3f spin = near.body.spin;
            const float strength = pushApart(car, {.body = &near.body, .vel = {}}, *touch, 1);
            note(hardest, strength, *touch, near.vehicle->object_kind, near.id);
            // What it got: its own next step begins with that.
            Body& body = near.vehicle->body;
            body.impulse = RR_vec3Add(body.impulse, RR_vec3Scale(RR_vec3Sub(near.body.vel, vel), near.body.mass));
            body.ang_impulse = RR_vec3Add(body.ang_impulse, near.body.momentumOf(RR_vec3Sub(near.body.spin, spin)));
        } else {
            note(hardest, pushApart(car, {.body = nullptr, .vel = near.body.vel}, *touch, 1), *touch, near.vehicle->object_kind, near.id);
        }
        shift(car, *touch);
        deepest = RR_maxF(deepest, touch->depth);
    }
    return deepest;
}

bool NearCars::touches(const CarBody& car) const {
    const Footprint footprint(car);
    return std::ranges::any_of(m_cars, [&](const Near& near) { return findTouch(car, footprint, solidAt(near, m_step_seconds)).has_value(); });
}

bool NearCars::isAnyMoving() const {
    constexpr float STANDS = 0.2f;
    return std::ranges::any_of(m_cars, [](const Near& near) { return RR_vec3Length(near.body.vel) > STANDS; });
}
