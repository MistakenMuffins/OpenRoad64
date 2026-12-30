#include "game/cars/car_others.hpp"

#include <algorithm>
#include <cmath>
#include <limits>
#include <vector>

#include "game/cars/car_blocks.hpp"
#include "game/cars/car_steering.hpp"
#include "game/core/numbers.hpp"
#include "game/physics/static_things.hpp"
#include "game/things/seats.hpp"

namespace {

constexpr float BIKE_HALF_WIDTH = 0.5f, BIKE_HALF_LENGTH = 1.1f;
constexpr float BODY_HALF = 0.5f;
constexpr float TRAFFIC_BRAKING = 20;  // metres a second less in each second: the original's traffic stops like that

struct Other {
    Vec2f pos;
    Vec2f speed;
    Vec2f front;  // where it looks
    float half_width = 0, half_length = 0;
    float braking = TRAFFIC_BRAKING;  // how hard it may brake
    bool is_fixed = false;
    bool is_scenery = false;  // the RoadMap knows it too

    // How far it reaches that way from its middle.
    float reachAlong(const Vec2f& way) const {
        if (half_width == half_length) {
            return half_width;  // it is round
        }
        const float along = std::fabs(RR_vec2Dot(front, way));
        const float across = std::fabs(front.x * way.y - front.y * way.x);
        return along * half_length + across * half_width;
    }
};

// The signs of the race, and whatever a mod has put there. Lights and signs may also hang above the road.
template <typename IsNear, typename Look>
void forPlacedObjects(const CarSelf& self, const IsNear& is_near, const Look& look) {
    const std::vector<ObjectKind>& kinds = self.ride.ground.map.object_kinds;
    for (const PlacedObject& object : self.ride.world.placed_objects) {
        const ObjectKind& kind = kinds[static_cast<std::size_t>(object.kind)];
        if (kind.is_pickup || !is_near(object.position)) {
            continue;
        }
        const Vec2f pos = RR_vec3ToVec2(hitFootOf(kind, object.position, object.rotation));
        if (kind.is_box) {
            const Wall box = boxOf(kind, object.position, object.rotation);
            Vec2f along = RR_vec2Sub(RR_vec3ToVec2(box.b), RR_vec3ToVec2(box.a));
            const float width = RR_vec2Normalize(along);
            look(Other{pos, {}, along, box.thickness * 0.5f, width * 0.5f, TRAFFIC_BRAKING, true});
        } else {
            const float radius = postOf(kind, object).radius;
            look(Other{pos, {}, {1, 0}, radius, radius, TRAFFIC_BRAKING, true});
        }
    }
}

// Calls it for all but the car itself, if they are on the same level: not on a bridge above it. For whom it chases only `with_aim`.
template <typename Look>
void forOthers(const CarSelf& self, const Vec2f& middle, float height, float farthest, bool with_aim, const Look& look) {
    constexpr float OTHER_LEVEL = 4;  // metres, and more further away
    const World& world = self.ride.world;
    const bool leaves_out_aim = !with_aim && self.orders.task == CarTask::CHASE;
    const Aim& aim = self.orders.aim;
    const auto is_near = [&](const Vec3f& pos) {
        const float dist_sq = RR_vec2DistanceSq(RR_vec3ToVec2(pos), middle);
        return dist_sq < farthest * farthest && std::fabs(pos.z - height) < OTHER_LEVEL + std::sqrt(dist_sq) * 0.15f;
    };
    const auto add = [&](const Body& body, const Vec3f& pos, const Vec3f& front, float half_width, float half_length, float braking = TRAFFIC_BRAKING) {
        Vec2f along = RR_vec3ToVec2(front);
        RR_vec2Normalize(along);
        look(Other{RR_vec3ToVec2(pos), RR_vec3ToVec2(body.vel), along, half_width, half_length, braking});
    };
    forPlacedObjects(self, is_near, look);
    const Rider* const aimed_rider = aim.kind == AimKind::RIDER ? world.riders.find(aim.rider) : nullptr;
    for (const auto [id, vehicle] : world.vehicles) {
        const bool is_aim = leaves_out_aim && (aim.kind == AimKind::VEHICLE ? aim.vehicle == id : aimed_rider != nullptr && aimed_rider->seat.vehicle == id);
        if (&vehicle != &self.car && vehicle.is_driving && !is_aim && is_near(vehicle.body.pos_next)) {
            const float braking = vehicle.is_free ? tuningOf(vehicle).braking : TRAFFIC_BRAKING;
            add(vehicle.body, vehicle.body.pos_next, vehicle.body.axes_next.x, vehicle.width * 0.5f, vehicle.length * 0.5f, braking);
        }
    }
    for (const auto [id, rider] : world.riders) {
        if (!isOutside(rider) || (leaves_out_aim && aim.kind == AimKind::RIDER && aim.rider == id)) {
            continue;
        }
        const Body& bike = rider.machine.body;
        if (is_near(bike.pos)) {
            add(bike, bike.pos, rider.machine.forward_axis, BIKE_HALF_WIDTH, BIKE_HALF_LENGTH);
        }
        if (!rider.body.on_bike && is_near(rider.body.body.pos)) {
            add(rider.body.body, rider.body.body.pos, {1, 0, 0}, BODY_HALF, BODY_HALF);
        }
    }
    for (const auto [id, person] : world.people) {
        const bool is_aim = leaves_out_aim && aim.kind == AimKind::PERSON && aim.person == id;
        if (!is_aim && person.isUpright() && is_near(person.body.pos)) {
            add(person.body, person.body.pos, {1, 0, 0}, BODY_HALF, BODY_HALF);
        }
    }
    for (const Obstacle& obstacle : world.race.obstacles) {
        const Vec2f pos = {obstacle.pos.x, obstacle.pos.y};
        if (RR_vec2DistanceSq(pos, middle) < farthest * farthest) {
            look(Other{pos, {}, {1, 0}, obstacle.radius, obstacle.radius, TRAFFIC_BRAKING, true, true});
        }
    }
}

// One of them as the car's line has it.
struct Thing {
    float along = 0;  // metres ahead of the car
    float side = 0;   // to the right of the line that it wants to follow
    float along_speed = 0, side_speed = 0;
    float half_width = 0, half_length = 0;
    float braking = 0;
    bool is_fixed = false;
    float beside = 0;  // metres that the car keeps between them
    // Once it is clear when they would pass each other:
    float from = 0, to = 0;  // seconds
};

// The speed with which it is reckoned: whoever stands wants to know what is in the way once they drive.
constexpr float LEAST_SPEED = 5;
constexpr float BESIDE = 0.7f;  // metres between two cars that pass each other
constexpr float BESIDE_WALL = 0.2f;  // and between a car and a wall

// Braking as hard as it can, whatever they do.
float speedToStopBehind(const CarSelf& self, float their_speed, float their_braking, float free) {
    constexpr float REACTS = 0.3f;  // seconds until the brakes hold
    const float hard = self.tuning.braking * 0.9f;
    free -= RR_maxF(self.speed(), 0) * REACTS;
    return std::sqrt(their_speed * their_speed * hard / their_braking + 2 * hard * RR_maxF(free, 0));
}

// The most speed behind somebody who drives like that, with so many metres free. It slows down gently, but it also has to be able to
// stop if they brake as hard as they can.
float speedBehind(const CarSelf& self, float their_speed, float their_braking, float free, float keeps) {
    if (free <= keeps) {
        return their_speed * RR_clampF(free / keeps, 0, 0.95f);
    }
    return RR_minF(speedToBrake(self, their_speed, free - keeps), speedToStopBehind(self, their_speed, their_braking, free - keeps * 0.5f));
}

// When the car, with this speed, passes a thing along its way. False if it doesn't in the next `seconds`.
bool findWhen(Thing& thing, float speed, float seconds) {
    if (thing.along < -thing.half_length - 1) {
        return false;
    }
    const float closing = speed - thing.along_speed;
    if (closing > 0.3f) {
        thing.from = (thing.along - thing.half_length) / closing;
        thing.to = (thing.along + thing.half_length) / closing;
    } else if (std::fabs(thing.along) < thing.half_length) {
        thing.to = 1;
    } else {
        return false;
    }
    if (thing.to < 0 || thing.from > seconds) {
        return false;
    }
    thing.from = RR_maxF(thing.from, 0);
    return true;
}

void addOthers(std::vector<Thing>& things, const CarSelf& self, const CarRoad& road, const CarLine& line, float speed, float seconds) {
    constexpr float BESIDE_ROAD = 3;
    const float half_length = self.car.length * 0.5f;
    const bool is_on_road = !road.pieces().empty();
    // Whoever comes towards it is as fast as itself, or so.
    const float farthest = RR_minF(road.length() + 20, (speed + 40) * seconds);
    forOthers(self, self.pos(), self.car.body.pos_next.z, farthest, false, [&](const Other& other) {
        if (other.is_scenery && is_on_road) {
            return;  // addBlocks() knows better how large it is
        }
        const CarSpot& spot = road.nearestTo(other.pos);
        Thing thing;
        thing.along = spot.dist + spot.alongOf(other.pos);
        const float offset = spot.offsetOf(other.pos);
        thing.half_width = other.reachAlong(spot.toRight());
        thing.half_length = other.reachAlong(spot.along) + half_length;
        const float beside = thing.half_width + self.car.width * 0.5f + BESIDE_ROAD;
        if (offset < -spot.left - spot.left_side - beside || offset > spot.right + spot.right_side + beside) {
            return;
        }
        thing.braking = other.braking;
        thing.is_fixed = other.is_fixed;
        thing.beside = other.is_fixed ? BESIDE_WALL : BESIDE;
        thing.side = offset - line.at(spot);
        thing.along_speed = RR_vec2Dot(other.speed, spot.along);
        thing.side_speed = RR_vec2Dot(other.speed, spot.toRight());
        if (findWhen(thing, speed, seconds)) {
            things.push_back(thing);
        }
    });
}

// Walls and whatever else stands on the road.
void addBlocks(std::vector<Thing>& things, const CarSelf& self, const CarRoad& road, const CarLine& line, float speed, float seconds, bool with_shoulders) {
    for (const BlockAhead& block : blocksAhead(self, road, speed * seconds, with_shoulders)) {
        Thing thing;
        thing.along = block.along;
        thing.side = block.offset - line.at(block.spot);
        thing.half_width = block.half_width;
        thing.half_length = block.half_length + self.car.length * 0.5f;
        thing.braking = TRAFFIC_BRAKING;
        thing.is_fixed = true;
        thing.beside = BESIDE_WALL;
        if (findWhen(thing, speed, seconds)) {
            things.push_back(thing);
        }
    }
}

// Whether it may come onto a shoulder at all: only then what stands there matters.
bool goesOnShoulder(const CarSelf& self, const CarRoad& road, const CarLine& line, const std::vector<Thing>& things) {
    const CarSpot& here = road.here();
    const auto is_beside = [&](float offset) { return offset < -here.left || offset > here.right; };
    return !things.empty() || is_beside(here.offsetOf(self.pos())) || is_beside(line.at(here));
}

}  // namespace

// Tries lines side by side across the road and takes the one that costs the least. What a line costs is about the metres that it
// would rather go to the side than bear that.
CarPassage findPassage(const CarSelf& self, const CarRoad& road, const CarLine& line, float wanted_speed) {
    constexpr float STEP = 0.7f;           // metres
    constexpr float HEAD_ON_COST = 100;    // with somebody who comes towards it
    constexpr float TOUCH_COST = 40;       // with somebody beside it
    constexpr float SLOW_COST = 22;        // it would have to stop behind somebody; less if it only gets slower
    constexpr float CLOSE_COST = 3;
    constexpr float SHOULDER_COST = 5;
    constexpr float OTHER_SIDE_COST = 1.5f;
    constexpr float CHANGE_COST = 0.25f;   // for each metre: so it doesn't swing to and fro
    constexpr float CLOSE = 1.1f;
    constexpr float CREEPS = 1.8f, NEAREST = 0.8f;  // metres a second, and metres before what it wants to get round
    constexpr float IMPATIENT = 3;         // seconds after which it takes any way that there is
    CarPassage best = {.speed = NO_LIMIT};
    const float own_speed = RR_maxF(self.speed(), 0);
    const float speed = RR_maxF(own_speed, RR_minF(wanted_speed, LEAST_SPEED));
    const float look = RR_clampF(own_speed / softBraking(self) + 2, 4, 9);
    std::vector<Thing> things;
    if (self.orders.minds_others) {
        addOthers(things, self, road, line, speed, look);
    }
    addBlocks(things, self, road, line, speed, look, goesOnShoulder(self, road, line, things));
    if (things.empty()) {
        return best;
    }

    const float half_width = self.car.width * 0.5f;
    const CarSpot& here = road.here();
    const float own = here.offsetOf(self.pos()) - line.at(here);
    // The narrowest place that comes soon, beside the line.
    float left = NO_LIMIT, right = NO_LIMIT, left_side = NO_LIMIT, right_side = NO_LIMIT, middle = 0;
    for (const CarSpot& spot : road.spots()) {
        if (spot.dist > speed * 2.5f + 10) {
            break;
        }
        const float offset = line.at(spot);
        left = RR_minF(left, spot.left + offset);
        right = RR_minF(right, spot.right - offset);
        left_side = RR_minF(left_side, spot.left_side);
        right_side = RR_minF(right_side, spot.right_side);
        middle = offset;
    }
    left -= half_width;
    right -= half_width;
    const bool is_impatient = self.way.wait_time > IMPATIENT || self.way.tries > 0;
    const float beside_road = is_impatient ? 1.5f : 0;
    const float shoulder_cost = is_impatient ? SHOULDER_COST * 0.3f : SHOULDER_COST;
    const float beside_part = is_impatient ? 0.5f : 1;
    const float radius = turnRadius(self.car, self.tuning, speed);
    const float gap = 2.5f + self.car.wheelbase * 0.7f;  // that it keeps, so that it can still drive round

    float best_cost = std::numeric_limits<float>::max();
    const auto try_line = [&](float shift) {
        // How far it has got to the side by then.
        const auto side_at = [&](float time) {
            const float dist = speed * time;
            const float change = shift - own;
            const float moved = RR_minF(dist * dist / (2 * radius), own_speed < LEAST_SPEED + 1 ? NO_LIMIT : std::fabs(change) * shareOfChange(time));
            return own + RR_clampF(change, -moved, moved);
        };
        float cost = std::fabs(shift) + CHANGE_COST * std::fabs(shift - own);
        const float outside = RR_maxF(-left - shift, shift - right);
        cost += outside > 0 ? shoulder_cost * (0.3f + outside) : 0;
        cost += shift + middle < half_width && middle > half_width ? OTHER_SIDE_COST : 0;
        float most_speed = NO_LIMIT;
        bool is_blocked = false, is_by_fixed = false;
        for (const Thing& thing : things) {
            if (!(cost < best_cost)) {
                return;  // it only gets more
            }
            const float beside = thing.beside * beside_part;
            const float close = thing.is_fixed ? 2 * beside : CLOSE;
            float space = NO_LIMIT;
            const float until = RR_minF(thing.to, thing.from + 1.5f);
            for (const float time : {thing.from, (thing.from + until) * 0.5f, until}) {
                const float other_side = thing.side + thing.side_speed * RR_minF(time, 1.5f);
                space = RR_minF(space, std::fabs(side_at(time) - other_side) - thing.half_width - half_width);
            }
            const float soon = 1 - thing.from / (look * 1.2f);
            const float free = thing.along - thing.half_length;
            const float then = RR_maxF(thing.along_speed, 0);
            // Whether going to the side helps at all, in time.
            const float side_then = thing.side + thing.side_speed * RR_minF(thing.from, 1.5f);
            const float space_then = std::fabs(shift - side_then) - thing.half_width - half_width;
            const bool is_way_round = space_then >= beside;
            // Until it has got to the side it must still be able to stop.
            if (free > 0 && std::fabs(own - side_then) - thing.half_width - half_width < beside * 0.5f) {
                most_speed = RR_minF(most_speed, RR_maxF(speedToStopBehind(self, then, thing.braking, free - NEAREST), CREEPS));
            }
            if (space >= close) {
                continue;
            }
            if (space >= beside) {
                cost += CLOSE_COST * soon * (close - space) / close;
                continue;
            }
            if (thing.along_speed < -1.5f) {
                cost += HEAD_ON_COST * (0.2f + soon) * (is_way_round ? 0.5f : 1.0f);
                // Its part of the way until they meet.
                most_speed = RR_minF(most_speed, speedToBrake(self, 0, free * 0.5f - gap));
                is_blocked = is_blocked || free < 2 * gap + own_speed;
            } else if (free > 0) {
                const float keeps = gap + own_speed * 0.25f;
                float allowed = speedBehind(self, then, thing.braking, free, keeps);
                // It creeps on, as only a car that drives gets to the side.
                allowed = is_way_round && free > NEAREST ? RR_maxF(allowed, CREEPS) : allowed;
                most_speed = RR_minF(most_speed, allowed);
                // What is still far away it can also get round later.
                const float weight = is_way_round ? 0.4f : RR_clampF(1.25f - thing.from * 0.25f, 0.3f, 1);
                cost += weight * SLOW_COST * RR_clampF(1 - then / RR_maxF(wanted_speed, 1), 0, 1);
                const float too_fast = own_speed - speedToStopBehind(self, then, thing.braking, free) - 1;
                cost += too_fast > 0 && !is_way_round ? TOUCH_COST : 0;
                is_blocked = is_blocked || allowed < 0.7f;
                is_by_fixed = is_by_fixed || (allowed < 0.7f && thing.is_fixed);
            } else {
                cost += TOUCH_COST * RR_clampF(beside - space_then + 0.2f, 0.2f, 1);
            }
        }
        if (cost < best_cost) {
            best_cost = cost;
            best = {shift, most_speed, is_blocked, is_by_fixed};
        }
    };
    try_line(0);
    const float last = right + right_side + beside_road;
    for (float shift = -left - left_side - beside_road; shift <= last; shift += STEP) {
        try_line(shift);
    }
    return best;
}

bool hasRoom(const CarSelf& self, bool is_backward, float metres) {
    constexpr float BESIDE_CAR = 0.2f;
    if (!self.orders.minds_others) {
        return true;
    }
    Vec2f way = self.front();
    way = is_backward ? Vec2f{-way.x, -way.y} : way;
    const float half_length = self.car.length * 0.5f;
    bool has_room = true;
    forOthers(self, self.pos(), self.car.body.pos_next.z, metres + self.car.length + 12, false, [&](const Other& other) {
        const Vec2f to = RR_vec2Sub(other.pos, self.pos());
        const float along = RR_vec2Dot(to, way);
        const float side = std::fabs(to.x * way.y - to.y * way.x);
        const bool is_in_way = along > 0 && along - half_length - other.reachAlong(way) < metres && side < self.car.width * 0.5f + BESIDE_CAR + other.reachAlong({way.y, -way.x});
        has_room = has_room && !is_in_way;
    });
    return has_room;
}

bool isAnybodyNear(const CarSelf& self, const Vec2f& place, float height, float metres, float seconds, bool with_aim) {
    constexpr float FASTEST = 70;  // metres a second
    bool is_near = false;
    forOthers(self, place, height, metres + FASTEST * seconds, with_aim, [&](const Other& other) {
        // The nearest that it comes until then.
        const Vec2f then = {other.pos.x + other.speed.x * seconds, other.pos.y + other.speed.y * seconds};
        is_near = is_near || RR_vec2SegmentDistance(other.pos, then, place) < metres + other.half_length;
    });
    return is_near;
}
