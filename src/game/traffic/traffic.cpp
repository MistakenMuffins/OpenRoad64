#include "game/traffic/traffic.hpp"

#include <algorithm>
#include <cmath>

#include "game/cars/free_cars.hpp"
#include "game/core/angles.hpp"
#include "game/core/numbers.hpp"
#include "game/race/racer_info.hpp"
#include "game/race/spawn_plan.hpp"
#include "game/traffic/spawn.hpp"

namespace {

constexpr float LANE_SPEED = 30;      // metres a second
constexpr float EDGE_SPEED = 15;

const PathNode& nodeAt(const TrackPath& path, int number) { return path.nodes[static_cast<std::size_t>(number)]; }

// Its two sides, from the middle of the road, with some room beside it.
constexpr float leftOf(const Vehicle& car, float room = 0) { return car.offset - (car.width * 0.5f + room); }
constexpr float rightOf(const Vehicle& car, float room = 0) { return car.offset + (car.width * 0.5f + room); }

// One vehicle in one step.
class Drive {
public:
    Drive(Ride& ride, Vehicle& car)
        : m_ride(ride), m_path(ride.path), m_traffic(ride.world.race.traffic), m_car(car), m_body(car.body), m_step(ride.length.seconds) {
        RR_racerInfoReset(m_path, m_place);
        m_place.node = car.node;
        m_place.t = car.t;
        m_place.node_length = car.node_length;
        m_place.node_dist = car.node_dist;
    }

    void run() {
        takeLastStep();
        m_car.target_speed = wishedSpeed();
        if (m_car.dir > 0) {
            m_left_limit = -5.5f;
            m_right_limit = 5.5f;
            mindThoseAhead();
            chase();
        } else {
            mindThoseBefore();
        }
        mindRoadEnds();
        changeSpeed();
        if (m_body.speed > 0) {
            moveOn();
        }
        RR_trafficFollowGround(m_ride, m_car);
        RR_bodyStepDelta(m_body);
        RR_bodyClearForces(m_body);
        m_car.level_side = m_body.axes.y;
        m_car.level_side.z = 0;
        RR_vec3Normalize(m_car.level_side);
        if (m_car.off_world) {
            m_car.is_driving = false;
        }
    }

private:
    Vehicle& other(int number) { return *m_ride.world.vehicles.find(m_traffic[static_cast<std::size_t>(number)]); }

    void takeLastStep() {
        m_body.pos = m_body.pos_next;
        m_body.euler = m_body.euler_next;
        m_body.axes = m_body.axes_next;
        m_body.quat = m_body.quat_next;
        m_body.vel = RR_vec3Scale(m_body.axes.x, m_body.speed);
        m_body.vel_next = m_body.vel;
        m_body.speed_next = m_body.speed;
        m_car.mode = m_car.new_mode;
    }

    float wishedSpeed() const {
        switch (m_car.mode) {
            case DriveMode::EDGE: return EDGE_SPEED * m_car.speed_scale;
            case DriveMode::OVERTAKE: return m_ride.world.rules.police.car_speed * m_car.speed_scale;
            default: return LANE_SPEED * m_car.speed_scale;
        }
    }

    float brakeDist() const {
        const float speed = m_car.target_speed > m_body.speed ? m_car.target_speed : m_body.speed;
        return speed * 0.65f * speed / m_car.accel;
    }

    // They touch, or nearly: both get the same speed, or if they don't come closer the one behind brakes and the other one
    // speeds up.
    void shareSpeeds(Vehicle& other) {
        const float way = m_car.dir;
        const float closing_speed = m_body.speed - way * (other.dir * other.body.speed);
        if (closing_speed > 0) {
            other.body.speed += way * (other.dir * 0.5f * closing_speed);
            m_body.speed -= closing_speed * 0.5f;
        } else {
            other.body.speed += way * (m_step * other.dir * other.accel);
            m_body.speed -= m_step * m_car.accel;
        }
        other.body.speed = other.body.speed < 0 ? 0 : other.body.speed;
        m_body.speed = m_body.speed < 0 ? 0 : m_body.speed;
    }

    // Too near and in the way: it stops. Who overtakes sends the others to the edge and looks for the room between them.
    void mindThoseAhead() {
        const float brake_dist = brakeDist();
        for (int i = m_car.order - 1; i >= 0; i--) {
            Vehicle& ahead = other(i);
            const float gap = ahead.dist - m_car.dist;
            const auto is_within = [&](float dist, float room) { return gap < dist + m_car.length * 0.5f + ahead.length * 0.5f + room; };
            const auto is_touching = [&](float room) { return gap < m_car.length * 0.5f + ahead.length * 0.5f + room; };
            if (!is_within(2.0f * brake_dist, 3)) {
                continue;
            }
            if (is_within(brake_dist, 2)) {
                if (m_car.mode == DriveMode::OVERTAKE && ahead.mode == DriveMode::OVERTAKE) {
                    m_car.target_speed = ahead.body.speed * 0.5f;
                    if (is_touching(10)) {
                        shareSpeeds(ahead);
                    }
                }
                if (!(rightOf(ahead) < leftOf(m_car, 0.5f)) && !(leftOf(ahead) > rightOf(m_car, 0.5f))) {
                    m_car.target_speed = 0;
                    if (is_touching(1)) {
                        shareSpeeds(ahead);
                    }
                }
            }
            if (m_car.mode == DriveMode::OVERTAKE && (ahead.kind != VehicleKind::POLICE_CAR || !(ahead.dir > 0))) {
                ahead.new_mode = DriveMode::EDGE;  // for good: nothing sends it back to its lane
            }
            if (ahead.offset < m_car.offset) {
                m_left_limit = RR_maxF(m_left_limit, ahead.offset + 1.0f + (m_car.width + ahead.width) * 0.5f);
            }
            if (m_car.offset < ahead.offset) {
                m_right_limit = RR_minF(m_right_limit, ahead.offset - ((m_car.width + ahead.width) * 0.5f + 1.0f));
            }
        }
    }

    // It comes the other way and only keeps its distance.
    void mindThoseBefore() {
        const float brake_dist = brakeDist();
        for (int i = m_car.order + 1; i < static_cast<int>(m_traffic.size()); i++) {
            Vehicle& before = other(i);
            const float gap = m_car.dist - before.dist;
            const bool is_near = gap < brake_dist + m_car.length * 0.5f + before.length * 0.5f + 2.0f;
            if (is_near && !(rightOf(before, 0.5f) < leftOf(m_car, 0.5f)) && !(leftOf(before, 0.5f) > rightOf(m_car, 0.5f))) {
                m_car.target_speed = 0;
                if (gap < m_car.length * 0.5f + before.length * 0.5f + 1.0f) {
                    shareSpeeds(before);
                }
            }
        }
    }

    // Whom a mod has it chase. Null if they are out of the race: then it gives up.
    const TrackPos* chosen() {
        const Rider* const rider = m_ride.world.riders.find(m_car.chased);
        if (rider != nullptr && rider->info.racing) {
            return &trackPosOf(m_ride.world, *rider);
        }
        endChase(m_car, rider != nullptr && rider->info.busted ? ChaseEnd::CAUGHT : ChaseEnd::LOST);
        return nullptr;
    }

    // A police car is after the first one in the race, until it is 30 metres ahead of them. When its time is up it goes on
    // at PoliceRules::car_speed with its siren, as nothing sends it back to its lane. One that a mod has sent after somebody goes
    // back to it then.
    void chase() {
        const RaceState& race = m_ride.world.race;
        if (m_car.kind != VehicleKind::POLICE_CAR || !(m_car.chase_time > 0) || race.order.empty() || m_car.chase == CarChase::NOBODY) {
            return;
        }
        const TrackPos* const wanted = m_car.chase == CarChase::CHOSEN ? chosen() : &race.order[static_cast<std::size_t>(race.front)];
        if (wanted == nullptr) {
            return;
        }
        const TrackPos& front = *wanted;
        if (m_car.dist - 10.0f < front.dist) {
            m_car.new_mode = DriveMode::OVERTAKE;
        } else if (front.dist < m_car.dist - 30.0f) {
            m_car.new_mode = DriveMode::LANE;
        }
        if (m_car.new_mode != DriveMode::OVERTAKE) {
            return;
        }
        const Rider* const rider = m_ride.world.riders.find(front.rider);
        const float fastest = m_ride.level().top_speed + 10.0f;
        m_car.target_speed = (rider != nullptr ? rider->machine.body.speed : 0) + 5.0f;
        if (m_car.target_speed > fastest) {
            m_car.target_speed = fastest;
        }
        if (m_car.target_speed < LANE_SPEED) {
            m_car.target_speed = LANE_SPEED;
        }
        m_car.chase_time -= m_step;
        if (m_car.chase_time < 0) {
            m_car.chase_time = 0;
        }
        if (m_car.chase == CarChase::CHOSEN && m_car.chase_time == 0) {
            endChase(m_car, ChaseEnd::GAVE_UP);
        }
    }

    // It stops at junctions and where a road ends (who overtakes only slows down), and at both ends of the path.
    void mindRoadEnds() {
        const int node = m_place.node;
        const bool is_point = nodeAt(m_path, node).type == RoadNodeType::POINT;
        if (m_car.dir > 0) {
            if (!is_point) {
                m_car.target_speed = m_car.mode == DriveMode::OVERTAKE ? LANE_SPEED : 0;
            }
        } else if (!is_point && nodeAt(m_path, node + 2).type != RoadNodeType::POINT) {
            m_car.target_speed = 0;
        }
        if (node < 3 || node >= m_path.nodeCount() - 5) {
            m_car.target_speed = 0;
        }
        if (node >= m_path.nodeCount() - 3) {
            m_body.speed = 0;
        }
    }

    void changeSpeed() {
        const float target = m_car.target_speed;
        if (m_body.speed < target) {
            m_body.speed += m_step * 0.25f * m_car.accel;
            if (m_body.speed > target) {
                m_body.speed = target;
            }
        } else if (m_body.speed > target) {
            m_body.speed -= m_step * m_car.accel;
            if (m_body.speed < target) {
                m_body.speed = target;
            }
        }
        if (m_body.speed < 0) {
            m_body.speed = 0;
        }
    }

    // Along the path and across the road, a little each step, and turns towards where it goes.
    void moveOn() {
        const Vec2f ahead = {m_body.pos.x + m_step * m_body.vel.x, m_body.pos.y + m_step * m_body.vel.y};
        Vec2f across = RR_vec3ToVec2(m_car.level_side);
        if (m_car.dir < 0) {
            across = {-across.x, -across.y};
        }
        int node = m_car.node;
        float offset = m_car.offset;
        float t = m_car.t;
        Vec2f crossing;
        const bool is_found = m_car.dir > 0 ? RR_pathNodesCrossAhead(m_path, ahead, node, offset, t, crossing, across)
                                            : RR_pathNodesCrossBothWays(m_path, ahead, node, offset, t, crossing, across);
        if (is_found) {
            RR_racerInfoMove(m_path, m_place, node, t);
        } else {
            // Only where it is drawn moves on then, not its place on the path.
            RR_racerInfoPlaceAt(m_path, m_place.t * m_place.node_length + m_step * m_body.speed * m_car.dir, m_place, node, t);
            offset = m_car.offset;
        }
        m_car.node = m_place.node;
        m_car.t = m_place.t;
        m_car.node_length = m_place.node_length;
        m_car.node_dist = m_place.node_dist;
        m_car.dist = m_car.node_dist + RR_clampF(m_car.t, 0, 1) * m_car.node_length;

        const Bezier2 curve = m_path.nodeCurve(node);
        const Vec2f point = RR_bezier2Point(curve, t);
        const Vec2f normal = RR_bezier2Normal(curve, t);
        const float turn = moveAcross(offset, wishedOffset(nodeAt(m_path, node), offset));
        m_body.pos_next.x = point.x - m_car.offset * normal.x;
        m_body.pos_next.y = point.y - m_car.offset * normal.y;
        Vec2f tangent = RR_bezier2Tangent(curve, t);
        tangent.x *= m_car.dir;
        tangent.y *= m_car.dir;
        tangent.x -= normal.x * turn * 0.36f;
        tangent.y -= normal.y * turn * 0.36f;
        m_body.euler_next = {0, 0, RR_angleWrap(RR_atan2Fast(tangent.y, tangent.x))};
    }

    float wishedOffset(const PathNode& node, float offset) {
        const float left_width = roadWidth(node.left_width);
        const float right_width = roadWidth(node.right_width);
        const bool has_extra_lane = (node.lanes & RoadNode::EXTRA_LANE) != 0;
        const int lanes = lanesLeft(node.lanes) + lanesRight(node.lanes) + (has_extra_lane ? 1 : 0);
        const float lane_width = (left_width + right_width) / static_cast<float>(lanes);
        const float room = m_car.width * 0.5f + 0.5f;
        const float right_edge = right_width - room;
        const float left_edge = -left_width + room;
        float wished = m_car.offset;
        switch (m_car.mode) {
            case DriveMode::LANE:
                m_car.lane_side = m_car.dir > 0 ? 1.0f : -1.0f;
                wished = lane_width * m_car.lane_side;
                if (has_extra_lane) {
                    wished += lane_width * 0.5f * m_car.dir;
                }
                wished -= lane_width * 0.5f * m_car.dir;
                break;
            case DriveMode::OVERTAKE:
                wished = (m_left_limit + m_right_limit - 1.5f + static_cast<float>(m_car.number % 3) * 1.5f) * 0.1f + offset * 0.5f;
                if (wished > right_edge) {
                    wished = right_edge;
                } else if (wished < left_edge) {
                    wished = left_edge;
                }
                break;
            case DriveMode::MIDDLE: wished = 0; break;
            case DriveMode::EDGE: wished = m_car.dir > 0 ? right_edge : left_edge; break;
        }
        return wished;
    }

    // Gives how far it turns there.
    float moveAcross(float offset, float wished) {
        constexpr float MOST = 0.32f;  // in a step, and of that only a part
        constexpr float MOST_TURN = 0.16f;
        float turn = 0;
        if (wished > offset) {
            turn = wished - offset;
            wished = turn > MOST ? offset + MOST : wished;
            turn = turn > MOST_TURN ? MOST_TURN : turn;
        } else if (wished < offset) {
            turn = wished - offset;
            wished = turn < -MOST ? offset - MOST : wished;
            turn = turn < -MOST_TURN ? -MOST_TURN : turn;
        }
        m_car.offset = m_body.speed > 0 ? offset * 0.97f + wished * 0.03f : offset;
        return turn;
    }

    Ride& m_ride;
    const TrackPath& m_path;
    const std::vector<VehicleId>& m_traffic;
    Vehicle& m_car;
    Body& m_body;
    float m_step;
    RacerInfo m_place;
    float m_left_limit = -8;  // the room between the others
    float m_right_limit = 8;
};

}  // namespace

bool startChase(const World& world, Vehicle& car, RiderId rider) {
    const Rider* const wanted = world.riders.find(rider);
    if (car.kind != VehicleKind::POLICE_CAR || !(car.dir > 0) || wanted == nullptr || !wanted->info.racing || !(world.rules.police.car_chase_seconds > 0)) {
        return false;
    }
    car.chase = CarChase::CHOSEN;
    car.chased = rider;
    car.chase_time = world.rules.police.car_chase_seconds;
    return true;
}

void endChase(Vehicle& car, ChaseEnd how) {
    if (car.kind != VehicleKind::POLICE_CAR) {
        return;
    }
    car.chase = CarChase::NOBODY;
    car.chased = {};
    car.last_end = how;
    if (car.new_mode == DriveMode::OVERTAKE) {
        car.new_mode = DriveMode::LANE;
    }
}

RiderId chasedBy(const World& world, const Vehicle& car) {
    const RaceState& race = world.race;
    const auto front = static_cast<std::size_t>(race.front);
    if (car.chase != CarChase::USUAL) {
        return car.chase == CarChase::CHOSEN ? car.chased : RiderId();
    }
    const bool is_after_first = car.kind == VehicleKind::POLICE_CAR && car.chase_time > 0 && car.new_mode == DriveMode::OVERTAKE && front < race.order.size();
    return is_after_first ? race.order[front].rider : RiderId();
}

void RR_trafficFollowGround(const Ride& ride, Vehicle& car) {
    constexpr float SINKS_IN = 0.15f;
    constexpr float TURN_PART = 0.2f;  // in a step
    Body& body = car.body;
    const Vec3f& forward = body.axes_next.x;
    const auto placeAlong = [&](float part) {
        const float along = car.wheelbase * part;
        return Vec3f{body.pos_next.x + along * forward.x, body.pos_next.y + along * forward.y, body.pos_next.z + along * forward.z};
    };
    const Vec3f front = placeAlong(0.5f);
    const Vec3f back = placeAlong(-0.5f);
    const auto search = [&](GroundPoint& point, const Vec3f& place) {
        point.x = place.x * GROUND_UNITS_PER_METRE;
        point.y = place.y * GROUND_UNITS_PER_METRE;
        point.z = (body.pos_next.z + body.params.max_radius) * GROUND_UNITS_PER_METRE;
        return !car.off_world && RR_objUpdateGround(ride.ground, point);
    };
    car.off_world = false;
    float front_z = 0;
    float back_z = 0;
    if (search(car.obj[0], front)) {
        front_z = car.obj[0].z * 0.25f;
        RR_objCopy(car.obj[0], car.obj[1]);
    } else {
        car.off_world = true;
        RR_objReset(car.obj[1]);
    }
    if (search(car.obj[1], back)) {
        back_z = car.obj[1].z * 0.25f;
    } else {
        car.off_world = true;
        front_z = 0;
    }
    const float across = std::sqrt((front.x - back.x) * (front.x - back.x) + (front.y - back.y) * (front.y - back.y));
    body.euler_next.y = -RR_angleWrap(RR_atan2Fast(front_z - back_z, across));
    // The end that is deeper in the ground counts.
    const float gap = RR_maxF(front_z - front.z, back_z - back.z);
    body.pos_next.z += gap < SINKS_IN ? gap * 0.5f : gap - SINKS_IN;
    Vec3f normal = RR_vec3Add(car.obj[0].now.normal, car.obj[1].now.normal);
    RR_vec3Normalize(normal);
    body.euler_next.x = -RR_angleWrap(RR_atan2Fast(RR_vec3Dot(normal, car.level_side), normal.z));
    car.ground_normal = normal;
    body.quat_next = RR_quatSlerp(TURN_PART, body.quat, RR_eulerToQuat(body.euler_next));
    body.axes_next = RR_quatToAxes(body.quat_next);
}

// Left out: the sound of its engine, as a player's PC knows by itself how each vehicle drives.
void RR_trafficUpdate(Ride& ride, Vehicle& car) {
    if (!car.is_driving) {
        return;
    }
    if (car.is_free) {
        stepFreeCar(ride, car);
    } else {
        Drive(ride, car).run();
    }
}

// Neighbours change places until nobody has to, as only that gives the original's order around those at the same place.
void RR_trafficSort(World& world) {
    std::vector<VehicleId>& order = world.race.traffic;
    std::erase_if(order, [&](VehicleId id) { return world.vehicles.find(id) == nullptr; });
    const int count = static_cast<int>(order.size());
    const auto dist_at = [&](int i) { return world.vehicles.find(order[static_cast<std::size_t>(i)])->dist; };
    bool has_swapped = true;
    for (int i = 0; has_swapped && i < count; i++) {
        has_swapped = false;
        for (int j = count - 2; j >= i; j--) {
            if (dist_at(j) < dist_at(j + 1)) {
                std::swap(order[static_cast<std::size_t>(j)], order[static_cast<std::size_t>(j) + 1]);
                has_swapped = true;
            }
        }
    }
    for (int i = 0; i < count; i++) {
        world.vehicles.find(order[static_cast<std::size_t>(i)])->order = i;
    }
}

// From RR_raceUpdate in the decomp's src/race/race_frame.c.
void moveTraffic(Ride& ride) {
    World& world = ride.world;
    if (ride.path.nodes.empty()) {
        return;
    }
    for (const VehicleId id : byAge(world.vehicles)) {
        Vehicle& vehicle = *world.vehicles.find(id);
        RR_trafficUpdate(ride, vehicle);
        if (!vehicle.is_driving) {
            removeVehicle(world, id);
        }
    }
}
