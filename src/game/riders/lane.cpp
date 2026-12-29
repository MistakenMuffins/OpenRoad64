#include "game/riders/lane.hpp"

#include <cmath>

#include "game/cars/beside_road.hpp"
#include "game/core/numbers.hpp"
#include "game/riders/cpu_attack.hpp"
#include "game/riders/ordered_target.hpp"

namespace {

const PathNode& nodeOf(const CpuRider& self) { return self.ride.path.nodes[static_cast<std::size_t>(self.rider.path.node)]; }

// How far b is to the right of a.
float RR_racerSideGap(const Rider& a, const Rider& b) { return b.path.road_offset - a.path.road_offset; }

}  // namespace

float RR_racerGap(const World& world, const Rider& a, const Rider& b) { return trackPosOf(world, a).dist - trackPosOf(world, b).dist; }

float RR_cpuRandOffset(CpuRider& self) {
    const PathNode& node = nodeOf(self);
    const float left = -roadWidth(node.left_width);
    const float right = roadWidth(node.right_width);
    const float margin = self.drive.edge_margin;
    return left + margin + RR_randF(self.ride.randomOf(self.rider.machine.racer), right - left - margin * 2.0f);
}

void findRoadEdges(CpuRider& self) {
    CpuState& cpu = self.cpu;
    const PathNode& node = nodeOf(self);
    // From the middle of the road to the riders' line.
    const float shift = -(self.rider.path.road_offset - self.rider.path.offset);
    cpu.left_edge = shift - roadWidth(node.left_width);
    cpu.left_shoulder = cpu.left_edge - innerShoulder(node.left_shoulder);
    cpu.right_edge = shift + roadWidth(node.right_width);
    cpu.right_shoulder = cpu.right_edge + innerShoulder(node.right_shoulder);
}

// --- Riding up to somebody ---

float RR_bendSide(float radius) {
    constexpr float NEARLY_STRAIGHT = 500;
    if (radius < -NEARLY_STRAIGHT) {
        return 0;
    }
    if (radius < 0) {
        return 1;
    }
    // In the original, too, a completely straight piece, whose radius is 0, counts as a bend to the left.
    return radius < NEARLY_STRAIGHT ? -1.0f : 0.0f;
}

namespace {

// Beside the target: on the inside of the next bend, or of the one after it, or on the side where they are already.
// The original has this twice, for each of the two targets (RR_cpuMainTargetOffset and RR_cpuNearTargetOffset).
float RR_cpuTargetOffset(const CpuRider& self, const Rider& target, float beside, float dist) {
    const TrackPath& path = self.ride.path;
    const int last = path.segCount() - 1;
    const auto side_at = [&](int seg) { return RR_bendSide(path.segs[static_cast<std::size_t>(seg)].radius); };
    int seg = RR_clampI((self.rider.path.seg + 1) & ~1, 0, last);
    float side = side_at(seg);
    if (side == 0) {
        seg = RR_clampI(seg + 2, 0, last);
        side = side_at(seg);
    }
    if (side == 0) {
        side = 0 < RR_racerSideGap(self.rider, target) ? -1.0f : 1.0f;
    }
    side *= beside;
    if (0 < self.fight.close_in && dist < self.fight.close_range) {
        side = 0 <= side ? side - self.fight.close_in : side + self.fight.close_in;
    }
    return target.path.offset + side;
}

// Whom their task sends them after.
const Rider* chasedRider(const CpuRider& self) {
    const RiderOrders& orders = self.rider.orders;
    return orders.task == RideTask::CHASE && orders.aim.kind == AimKind::RIDER ? self.find(orders.aim.rider) : nullptr;
}

// For whom a mod wants them to hit. As below, but from further away than most of them would come, and also if their style knows no
// target at all.
float offsetForOrderedRider(const CpuRider& self, const Rider& target) {
    constexpr float RANGE = 40;  // metres, both of these
    constexpr float LEAST_SIDE = 0.7f;
    constexpr float BIKE_LENGTH = 1.8f;
    const float dist = std::fabs(RR_racerGap(self.ride.world, self.rider, target));
    const float cruise_share = RR_clampF((dist - BIKE_LENGTH) / RANGE, 0, 1);
    return cruise_share * self.cpu.cruise_offset + (1.0f - cruise_share) * RR_cpuTargetOffset(self, target, RR_maxF(self.fight.main_side, LEAST_SIDE), dist);
}

// The offset between the usual one and the one beside a target that they themselves want to hit; the nearer they are, the more of
// the second.
float offsetForTargets(const CpuRider& self) {
    constexpr float NOBODY = 100000;
    constexpr float BIKE_LENGTH = 1.8f;
    const CpuState& cpu = self.cpu;
    const FightStyle& fight = self.fight;
    const auto [main, near] = ownWantedBy(self);
    const auto dist_to = [&](const Rider* target) { return target != nullptr ? std::fabs(RR_racerGap(self.ride.world, self.rider, *target)) : NOBODY; };
    const auto is_player = [](const Rider* target) { return target->control == RiderControl::PLAYER; };
    const float main_dist = dist_to(main);
    const float near_dist = dist_to(near);
    const bool wants_main = main != nullptr;
    const bool wants_nearest = near != nullptr;
    bool goes_to_main = false;
    bool goes_to_near = false;
    if (wants_main && wants_nearest) {
        if (main_dist < fight.main_range && is_player(main)) {
            goes_to_main = true;
        } else if (near_dist < fight.near_range && is_player(near)) {
            goes_to_near = true;
        } else {
            goes_to_main = main_dist < near_dist;
            goes_to_near = !goes_to_main;
            // However far away that one is. Beyond the range the share below is above 1, and they ride away from the target.
        }
    } else if (wants_main) {
        goes_to_main = main_dist < fight.main_range;
    } else if (wants_nearest) {
        goes_to_near = near_dist < fight.near_range && is_player(near);
    }
    if (!goes_to_main && !goes_to_near) {
        return cpu.cruise_offset;
    }
    const float dist = goes_to_main ? main_dist : near_dist;
    const float cruise_share = (dist - BIKE_LENGTH) / (goes_to_main ? fight.main_range : fight.near_range);
    const float beside = goes_to_main ? RR_cpuTargetOffset(self, *main, fight.main_side, dist) : RR_cpuTargetOffset(self, *near, fight.near_side, dist);
    return cruise_share * cpu.cruise_offset + (1.0f - cruise_share) * beside;
}

}  // namespace

void RR_cpuPickOffset(CpuRider& self) {
    // By steps, as in the original: with more of them a second they know the road's edges sooner.
    constexpr std::uint32_t EDGE_STEPS = 16;
    constexpr float KEEPS_START_OFFSET = 100;  // metres
    CpuState& cpu = self.cpu;
    if (self.ride.world.step % EDGE_STEPS == self.rider.machine.racer.index % EDGE_STEPS) {
        findRoadEdges(self);
    }
    const auto on_road = [&](float offset) { return RR_clampF(offset, cpu.left_edge + self.drive.edge_margin, cpu.right_edge - self.drive.edge_margin); };
    const RiderOrders& orders = self.rider.orders;
    const bool has_just_started = self.dist() < KEEPS_START_OFFSET;
    float wanted = has_just_started ? cpu.start_offset : on_road(offsetForTargets(self));
    cpu.wants.offset = wanted + self.rider.path.road_offset - self.rider.path.offset;
    bool may_leave_road = false;
    if (orders.has_offset) {
        wanted = orders.offset + middleOfRoad(self);
    } else if ((orders.has_target || chasedRider(self) != nullptr) && !has_just_started) {
        const std::optional<float> at_target = offsetForOrder(self);
        const Rider* const target = orders.has_target ? orderedRider(self.ride.world, self.rider) : chasedRider(self);
        wanted = at_target ? *at_target : on_road(target != nullptr ? offsetForOrderedRider(self, *target) : cpu.cruise_offset);
        may_leave_road = at_target.has_value();
    }
    if (has_just_started) {
        cpu.wanted_offset = wanted;
    } else if (orders.dodges) {
        cpu.wanted_offset = RR_cpuAvoidTraffic(self, self.rider.path.offset, wanted, may_leave_road);
    } else {
        cpu.wanted_offset = wanted;
        cpu.steer_stiffness = self.drive.steer_stiffness;
        cpu.flip_buttons.set(RideButton::WHEELIE, false);  // which they press just before they hit something
    }
}

// --- Finding a way through ---

void RR_gapListCut(GapList& list, const Vec2f& strip) {
    GapList left;
    for (const Vec2f& gap : list) {
        if (strip.x < gap.x) {
            if (strip.y < gap.x) {
                left.add(gap);
            } else if (strip.y < gap.y) {
                left.add({strip.y, gap.y});
            }
        } else if (strip.x < gap.y) {
            left.add({gap.x, strip.x});
            if (strip.y < gap.y) {
                left.add({strip.y, gap.y});
            }
        } else {
            left.add(gap);
        }
    }
    list = left;
}

namespace {

constexpr float BIKE_ROOM = 0.8f;      // beside whatever is in the way
constexpr float NARROW_GAP = 3.6f;     // in one that is less wide they ride in the middle
constexpr float GAP_MARGIN = 1.8f;

struct NearestGap {
    int number = -1;
    float dist = 1e9f;
};

// Each gap counts as this much further out on the rider's side.
NearestGap nearestGap(const GapList& list, float offset, bool is_right) {
    constexpr float FURTHER_OUT = 0.95f;
    NearestGap nearest;
    int number = 0;
    for (const Vec2f& gap : list) {
        const float low = is_right ? gap.x + FURTHER_OUT : gap.x - FURTHER_OUT;
        const float high = is_right ? gap.y + FURTHER_OUT : gap.y - FURTHER_OUT;
        const float dist = RR_outsideRange(offset, low, high);
        if (dist < nearest.dist) {
            nearest = {number, dist};
            if (dist == 0) {
                break;
            }
        }
        number++;
    }
    return nearest;
}

}  // namespace

float RR_cpuPickGap(CpuRider& self, float offset, float wanted, const GapList& gaps, const GapList& clear_gaps, const Vec2f& last_strip) {
    CpuState& cpu = self.cpu;
    const DriveStyle& drive = self.drive;
    const auto gap_at = [](const GapList& list, const NearestGap& nearest) { return list.gaps[static_cast<std::size_t>(nearest.number)]; };
    // Among the clear gaps nearly everybody counts as on the right: from about the road's left edge on.
    const float left_edge = (cpu.right_edge - cpu.left_edge) * -0.5f;
    const NearestGap clear = nearestGap(clear_gaps, offset, left_edge < offset);
    if (clear.dist == 0) {
        const Vec2f gap = gap_at(clear_gaps, clear);
        if (RR_outsideRange(offset, gap.x, gap.y) == 0) {
            cpu.steer_stiffness = drive.steer_stiffness;
            return RR_clampF(offset, gap.x, gap.y);
        }
    }
    const NearestGap narrow = nearestGap(gaps, offset, 0 < offset);
    cpu.steer_stiffness = drive.steer_stiffness * (narrow.dist == 0 ? drive.gap_stiffness : drive.dodge_stiffness);
    if (narrow.dist < clear.dist - GAP_MARGIN) {
        const Vec2f gap = gap_at(gaps, narrow);
        if (gap.y - gap.x < NARROW_GAP) {
            return (gap.y + gap.x) * 0.5f;
        }
        return RR_clampF(RR_clampF(wanted, gap.x, gap.y), gap.x + GAP_MARGIN, gap.y - GAP_MARGIN);
    }
    if (clear.number < 0) {
        // ORIGINAL BUG: the whole road is blocked, and it reads the gap before the first one in its list. There lies the
        // strip that it cut out last, so they ride right at that thing. Without a switch, as there is no way through anyway.
        return RR_clampF(wanted, last_strip.x, last_strip.y);
    }
    const Vec2f gap = gap_at(clear_gaps, clear);
    return RR_clampF(wanted, gap.x, gap.y);
}

namespace {

// The way through at one place: what is in the way is cut out of the road.
class WayThrough {
public:
    explicit WayThrough(CpuRider& self) : m_self(self), m_path(self.ride.path) {}

    // How far to the right of the riders' line `place` is, seen from the place on the nodes.
    float offsetOf(const Vec2f& place, int node, float t) const {
        Vec2f dir = RR_bezier2Normal(m_path.nodeCurve(node), t);
        int seg = node;
        const PathSeg& beside = m_path.segs[static_cast<std::size_t>(node)];
        if (t < beside.t_min) {
            seg--;
        } else if (beside.t_max < t) {
            seg++;
        }
        float dist = 0;
        Vec2f out;
        return seg >= 0 && RR_pathCross(m_path, place, seg, dist, t, out, dir) ? dist : 0.0f;
    }

    // `race_dist` is counted like CpuRider::dist().
    void placeAt(float race_dist, int& node, float& t) const {
        RR_pathPlaceAt(m_path, race_dist - m_self.rider.info.node_dist, m_self.rider.path.node, node, t);
    }

    // How far to the right of the riders' line the middle of the road is, where they will be after that many seconds.
    float middleAt(float seconds) const {
        int node = 0;
        float t = 0;
        placeAt(m_self.rider.machine.body.speed * seconds + m_self.dist(), node, t);
        return offsetOf(RR_bezier2Point(m_path.nodeCurve(node), t), node, t);
    }

    // From edge to edge, where they will be in a second.
    void findRoad() {
        int number = 0;
        float t = 0;
        placeAt(m_self.rider.machine.body.speed + m_self.dist(), number, t);
        const float middle = offsetOf(RR_bezier2Point(m_path.nodeCurve(number), t), number, t);
        const PathNode& node = m_path.nodes[static_cast<std::size_t>(number)];
        const int flags = node.flags | m_path.nodes[static_cast<std::size_t>(number) + 1].flags;
        const float left_shoulder = innerShoulder(node.left_shoulder);
        const float right_shoulder = innerShoulder(node.right_shoulder);
        m_left = middle - roadWidth(node.left_width);
        m_right = middle + roadWidth(node.right_width);
        const Vec2f road = {m_left - left_shoulder - outerShoulder(node.left_shoulder), m_right + right_shoulder + outerShoulder(node.right_shoulder)};
        m_gaps.add(road);
        m_clear_gaps.add(road);
        // Rails, walls and so on along the shoulders. To the side of the road they keep further away.
        constexpr float OUTSIDE = 2.4f;
        constexpr float INSIDE = 1.2f;
        if ((flags & RoadNode::BLOCKED_LEFT) != 0) {
            const float from = m_left - left_shoulder - BIKE_ROOM;
            cut({from, from + 2 * BIKE_ROOM}, OUTSIDE, INSIDE);
        }
        if ((flags & RoadNode::BLOCKED_RIGHT) != 0) {
            const float from = m_right + right_shoulder - BIKE_ROOM;
            cut({from, from + 2 * BIKE_ROOM}, INSIDE, OUTSIDE);
        }
    }

    // Up to 4 vehicles that they reach within 2.25 seconds, the next one first.
    // Left as it is: a vehicle's whole width counts to each side of it, so they keep further away than it seems to be meant.
    void avoidVehicles(float offset) {
        constexpr int MOST = 4;
        constexpr float PASSED = 10;      // metres
        constexpr float AHEAD = 2.25f;    // seconds, all of these
        constexpr float BEHIND = -0.25f;
        constexpr float NOW = 0.25f;
        constexpr float SHOWS_OFF = 0.75f;
        constexpr float KEEP_CLEAR = 1.8f;
        const World& world = m_self.ride.world;
        const std::vector<VehicleId>& traffic = world.race.traffic;
        const float own_dist = m_self.dist();
        const float speed = m_self.rider.machine.body.speed;
        const auto vehicle_at = [&](std::size_t i) -> const Vehicle& { return *world.vehicles.find(traffic[i]); };
        const auto is_ahead = [&](const Vehicle& vehicle) { return vehicle.is_driving && own_dist < vehicle.dist + vehicle.length + PASSED; };
        std::size_t left = traffic.size();
        while (left > 0 && !is_ahead(vehicle_at(left - 1))) {
            left--;
        }
        for (; left > 0 && m_in_way < MOST; left--) {
            const Vehicle& vehicle = vehicle_at(left - 1);
            if (vehicle.is_free) {
                continue;  // avoidFreeCars()
            }
            const float closing_speed = 0 < vehicle.dir ? speed - vehicle.body.speed : speed + vehicle.body.speed;
            if (closing_speed <= 0) {
                continue;
            }
            const float dist_ahead = vehicle.dist - own_dist;
            float time = (0 < dist_ahead ? dist_ahead - vehicle.length : dist_ahead + vehicle.length) / closing_speed;
            if (AHEAD < time || time < BEHIND) {
                continue;
            }
            if (time < NOW) {
                time = 0;
            }
            int node = 0;
            float t = 0;
            placeAt(time * speed + m_self.dist(), node, t);
            const float middle = offsetOf(RR_bezier2Point(m_path.nodeCurve(node), t), node, t) + vehicle.offset;
            const float width_scale = 1.0f - RR_clampF((time - 1.0f) / 1.25f, 0, 1);
            const float room = width_scale * (vehicle.width + BIKE_ROOM);
            const Vec2f strip = {middle - room, middle + room};
            if (isIgnored(vehicle)) {
                m_last_strip = strip;
                if (time < SHOWS_OFF && strip.x <= offset && offset <= strip.y) {
                    m_self.cpu.flip_buttons.set(RideButton::WHEELIE, true);
                }
                continue;
            }
            cut(strip, width_scale * KEEP_CLEAR, width_scale * KEEP_CLEAR);
            m_in_way++;
        }
    }

    // Not from the original: those that a mod has taken over. They get as much room as the others, but they may come from the side, stand
    // across the road or turn on it: what counts is where they will be when the two meet.
    void avoidFreeCars(float offset) {
        const World& world = m_self.ride.world;
        for (const VehicleId id : world.race.traffic) {
            const Vehicle& car = *world.vehicles.find(id);
            if (car.is_free && car.state.beside.is_on_road) {
                avoidFreeCar(car, car.state.beside, offset);
            }
        }
    }

    void avoidFreeCar(const Vehicle& car, const CarBeside& beside, float offset) {
        constexpr float AHEAD = 2.25f;  // seconds, all of these, and as in avoidVehicles()
        constexpr float BEHIND = -0.25f;
        constexpr float NOW = 0.25f;
        constexpr float SHOWS_OFF = 0.75f;
        constexpr float KEEP_CLEAR = 1.8f;
        constexpr float GOES_ON = 1.5f;  // so long it may keep its direction
        const float speed = m_self.rider.machine.body.speed;
        const float closing_speed = speed - beside.along_speed;
        const float gap = gapAlong(m_path, m_self.dist(), car.dist);
        const bool is_beside = std::fabs(gap) < beside.half_length;
        if (closing_speed <= 0 && !is_beside) {
            return;
        }
        // As for the others, its whole length counts, not half of it.
        const float length = 2 * beside.half_length;
        float time = is_beside || std::fabs(gap) < length ? 0 : (0 < gap ? gap - length : gap + length) / closing_speed;
        if (AHEAD < time || time < BEHIND) {
            return;
        }
        time = time < NOW ? 0 : time;
        int node = 0;
        float t = 0;
        placeAt(time * speed + m_self.dist(), node, t);
        const float middle = offsetOf(RR_bezier2Point(m_path.nodeCurve(node), t), node, t) + car.offset + beside.side_speed * RR_minF(time, GOES_ON);
        const float width_scale = 1.0f - RR_clampF((time - 1.0f) / 1.25f, 0, 1);
        const float room = width_scale * (beside.half_width + car.width * 0.5f + BIKE_ROOM);
        const Vec2f strip = {middle - room, middle + room};
        if (isIgnored(car)) {
            m_last_strip = strip;
            if (time < SHOWS_OFF && strip.x <= offset && offset <= strip.y) {
                m_self.cpu.flip_buttons.set(RideButton::WHEELIE, true);
            }
            return;
        }
        cut(strip, width_scale * KEEP_CLEAR, width_scale * KEEP_CLEAR);
        m_has_free_car = true;
    }

    // Up to 10 things that they reach within a second and a half. The later that is, the less room they leave.
    void avoidObstacles() {
        constexpr int MOST = 10;
        constexpr float PASSED = 10;      // metres
        constexpr float AHEAD = 1.5f;     // seconds, all of these
        constexpr float BEHIND = -0.25f;
        constexpr float NOW = 0.25f;
        constexpr float FULL_WIDTH = 0.75f;
        constexpr float KEEP_CLEAR = 1.2f;
        const std::vector<Obstacle>& obstacles = m_self.ride.world.race.obstacles;
        std::uint32_t& next = m_self.cpu.next_obstacle;
        // The things' distances are those of the first round. In later ones the riders have passed them all and avoid none.
        const float own_dist = m_self.dist();
        const auto is_passed = [&](const Obstacle& obstacle) { return !(own_dist < obstacle.dist + obstacle.radius + PASSED); };
        std::size_t i = next;
        while (i < obstacles.size() && is_passed(obstacles[i])) {
            i++;
        }
        if (i < obstacles.size()) {
            next = static_cast<std::uint32_t>(i);
        }
        const float speed = m_self.rider.machine.body.speed;
        for (; i < obstacles.size() && m_in_way < MOST; i++) {
            const Obstacle& obstacle = obstacles[i];
            const float dist_ahead = obstacle.dist - own_dist;
            float time = (0 < dist_ahead ? dist_ahead - obstacle.radius - 1.0f : dist_ahead + obstacle.radius + 1.0f) / speed;
            if (AHEAD < time) {
                break;
            }
            if (time < BEHIND) {
                continue;
            }
            if (time < NOW) {
                time = 0;
            }
            int node = 0;
            float t = 0;
            placeAt(obstacle.dist - obstacle.radius, node, t);
            const float offset = offsetOf(obstacle.pos, node, t);
            const float width_scale = 1.0f - RR_clampF((time - FULL_WIDTH) / FULL_WIDTH, 0, 1);
            const float room = width_scale * (obstacle.radius + BIKE_ROOM);
            cut({offset - room, offset + room}, width_scale * KEEP_CLEAR, width_scale * KEEP_CLEAR);
            m_in_way++;
        }
    }

    // `may_leave_road`: they have a place to go to, and it soon passes by.
    float choose(float offset, float wanted, bool may_leave_road) {
        constexpr float HURRY = 2;  // harder than this they get there more often, but crash far more often too
        if (m_in_way == 0 && !m_has_free_car) {
            m_self.cpu.steer_stiffness = m_self.drive.steer_stiffness;
            if (may_leave_road) {
                m_self.cpu.steer_stiffness *= HURRY;
                return wanted;
            }
            return RR_clampF(wanted, m_left + m_self.drive.edge_margin, m_right - m_self.drive.edge_margin);
        }
        if (may_leave_road) {
            // The original stays where it is as long as nothing is in front of it. These go as far as the gap does.
            for (const Vec2f& gap : m_gaps) {
                if (gap.x <= offset && offset <= gap.y) {
                    m_self.cpu.steer_stiffness = m_self.drive.steer_stiffness * HURRY;
                    return RR_clampF(wanted, gap.x, gap.y);
                }
            }
        }
        return RR_cpuPickGap(m_self, offset, wanted, m_gaps, m_clear_gaps, m_last_strip);
    }

private:
    // Computer riders are meant to crash now and then: one vehicle in DriveStyle::ignored_traffic isn't avoided, for each
    // rider another one. They only press the wheelie button when they are about to hit it. It goes by the vehicles' numbers, so
    // those are given out exactly as in the original.
    bool isIgnored(const Vehicle& vehicle) const {
        const int one_in = m_self.drive.ignored_traffic;
        return one_in > 0 && vehicle.number % one_in == static_cast<int>(m_self.rider.machine.racer.index) + 8;
    }

    // The strip out of the gaps, and a wider one out of the clear ones.
    void cut(Vec2f strip, float more_left, float more_right) {
        RR_gapListCut(m_gaps, strip);
        strip.x -= more_left;
        strip.y += more_right;
        RR_gapListCut(m_clear_gaps, strip);
        m_last_strip = strip;
    }

    CpuRider& m_self;
    const TrackPath& m_path;
    GapList m_gaps;
    GapList m_clear_gaps;
    Vec2f m_last_strip;
    float m_left = 0;  // the road's edges
    float m_right = 0;
    int m_in_way = 0;
    bool m_has_free_car = false;
};

}  // namespace

float middleOfRoad(CpuRider& self) {
    // They swing into place without going past it, which leaves them this much behind a place that moves away.
    const float seconds = 2.0f * std::sqrt(self.rider.machine.body.params.mass / self.drive.steer_stiffness);
    return WayThrough(self).middleAt(seconds);
}

float RR_cpuAvoidTraffic(CpuRider& self, float offset, float wanted, bool may_leave_road) {
    self.cpu.flip_buttons.set(RideButton::WHEELIE, false);
    WayThrough way(self);
    way.findRoad();
    way.avoidVehicles(offset);
    way.avoidFreeCars(offset);
    way.avoidObstacles();
    return way.choose(offset, wanted, may_leave_road);
}
