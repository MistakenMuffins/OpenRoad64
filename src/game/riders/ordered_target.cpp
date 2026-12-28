#include "game/riders/ordered_target.hpp"

#include <algorithm>
#include <cmath>

#include "game/core/numbers.hpp"
#include "game/physics/attack.hpp"
#include "game/race/road_place.hpp"
#include "game/riders/cpu_attack.hpp"
#include "game/riders/orders.hpp"

namespace {

// How they will pass somebody if both go on as they are.
struct Passing {
    float seconds = 0;  // until then; below 0: it is over
    float beside = 0;   // metres to their left
};
Passing passingOf(const Rider& rider, const Person& person) {
    constexpr float SLOW = 3;  // metres a second: then it counts where they look
    const Body& own = rider.body.body;
    Vec2f way = RR_vec2Sub(RR_vec3ToVec2(own.vel), RR_vec3ToVec2(person.body.vel));
    float speed = std::hypot(way.x, way.y);
    if (speed < SLOW) {
        way = RR_vec3ToVec2(rider.machine.forward_axis);
        speed = std::max(std::hypot(way.x, way.y), 0.001f);
    }
    way = {way.x / speed, way.y / speed};
    const Vec2f to = RR_vec2Sub(RR_vec3ToVec2(person.body.pos), RR_vec3ToVec2(own.pos));
    return {RR_vec2Dot(to, way) / std::max(speed, SLOW), way.x * to.y - way.y * to.x};
}

// How far beside themselves they reach somebody with that move.
float armLength(const AttackMoveTuning& move) {
    constexpr float HAND_AHEAD = 0.3f;    // of the place where the blow lands: see RR_weaponBodyUpdate
    constexpr float PERSON_RADIUS = 0.3f;
    return std::fabs(move.reach.y) + HAND_AHEAD + move.radius + PERSON_RADIUS;
}

constexpr RideButtons BLOW_BUTTONS = {RideButton::PUNCH, RideButton::BACKHAND, RideButton::KICK};

}  // namespace

const Aim* orderedTarget(const Rider& rider) {
    return rider.orders.has_target && rider.control == RiderControl::COMPUTER ? &rider.orders.target : nullptr;
}

const Rider* orderedRider(const World& world, const Rider& rider) {
    const Aim* const aim = orderedTarget(rider);
    const bool is_other = aim != nullptr && aim->kind == AimKind::RIDER && !(aim->rider == rider.machine.racer);
    return is_other && isThere(world, *aim) ? world.riders.find(aim->rider) : nullptr;
}

const Person* orderedPerson(const World& world, const Rider& rider) {
    const Aim* const aim = orderedTarget(rider);
    return aim != nullptr && aim->kind == AimKind::PERSON && isThere(world, *aim) ? world.people.find(aim->person) : nullptr;
}

std::optional<float> offsetForOrder(const CpuRider& self) {
    constexpr float LOOK_AHEAD = 4;       // seconds: so long it may take them to get across the road
    constexpr float LEAST_AHEAD = 40;     // metres, all of these
    constexpr float FARTHEST_BESIDE = 25;  // of the road's edge. Whatever is further away they pass as usual
    constexpr float KEEP_BESIDE = 1.5f;   // of a vehicle
    const World& world = self.ride.world;
    const TrackPath& path = self.ride.path;
    const Rider& rider = self.rider;
    const Aim* const aim = orderedTarget(rider);
    if (aim == nullptr || rider.orders.has_offset || aim->kind == AimKind::NOTHING || aim->kind == AimKind::RIDER || !isThere(world, *aim)) {
        return std::nullopt;
    }
    const Vec2f pos = RR_vec3ToVec2(placeOf(world, *aim));
    const float look = std::max(rider.machine.body.speed * LOOK_AHEAD, LEAST_AHEAD);
    if (RR_vec2DistanceSq(pos, RR_vec3ToVec2(rider.machine.body.pos)) > look * look) {
        return std::nullopt;
    }
    const float own_dist = RR_clampF(rider.info.t, 0, 1) * rider.info.node_length;
    const std::optional<RoadPlace> place = findRoadPlace(path, pos, rider.info.node, own_dist + look);
    if (!place || place->dist < own_dist) {
        return std::nullopt;
    }
    // As far as the shoulders, unless there is a wall or a rail along them.
    const PathNode& road = path.nodes[static_cast<std::size_t>(place->node)];
    const int flags = road.flags | path.nodes[static_cast<std::size_t>(place->node) + 1].flags;
    const auto edge = [&](std::uint8_t width, std::uint8_t shoulder, int blocked) {
        return roadWidth(width) + ((flags & blocked) != 0 ? -self.drive.edge_margin : innerShoulder(shoulder));
    };
    const float left = -edge(road.left_width, road.left_shoulder, RoadNode::BLOCKED_LEFT);
    const float right = std::max(edge(road.right_width, road.right_shoulder, RoadNode::BLOCKED_RIGHT), left);
    float offset = place->offset;
    if (aim->kind == AimKind::VEHICLE) {
        const float room = world.vehicles.find(aim->vehicle)->width * 0.5f + KEEP_BESIDE;
        offset += rider.path.road_offset < offset ? -room : room;
    }
    if (offset < left - FARTHEST_BESIDE || offset > right + FARTHEST_BESIDE) {
        return std::nullopt;
    }
    return offsetFromLine(path, *place, RR_clampF(offset, left, right));
}

Rider* orderedVictim(World& world, const Rider& rider) {
    constexpr float NEAR = 6;  // metres
    const Rider* const target = orderedRider(world, rider);
    const bool is_near = target != nullptr && RR_vec3DistanceSq(target->body.body.pos, rider.body.body.pos) < NEAR * NEAR;
    return is_near ? world.riders.find(target->machine.racer) : nullptr;
}

std::optional<float> sideOfOrderedPerson(const World& world, const Rider& rider) {
    constexpr float SOON = 2;  // seconds
    const Person* const person = orderedPerson(world, rider);
    if (person == nullptr) {
        return std::nullopt;
    }
    const Passing passing = passingOf(rider, *person);
    if (std::fabs(passing.seconds) > SOON) {
        return std::nullopt;
    }
    return passing.beside < 0 ? -1.0f : 1.0f;
}

// The original strikes as if the other one were as fast as they are. Somebody on foot is passed in a moment, so here the arm goes up
// before, and comes down so early that the blow is on its way when they are beside each other.
void strikeAtPerson(CpuRider& self, const Person& person, RideButtons& held) {
    constexpr float NOT_A_TAP = 0.2f;     // so long the button has to be down: COMBO_WINDOW in attack.cpp
    constexpr float ARM_IS_UP = 0.5f;     // at most, before it comes down
    constexpr AttackMove BLOWS[] = {AttackMove::PUNCH, AttackMove::BACKHAND, AttackMove::KICK};
    CpuState& cpu = self.cpu;
    const RiderAttack& attack = self.rider.body.attack;
    const auto& moves = self.ride.tuning().attack_moves[self.rider.body.seat];
    const Passing passing = passingOf(self.rider, person);
    const float step = self.ride.length.seconds;
    if (const RideButtons before = cpu.held_buttons & BLOW_BUTTONS; before != RideButtons()) {
        const AttackMoveTuning& move = moves[attack.timing];
        const bool is_up = attack.hold_from != 0;
        const float until_up = is_up ? 0 : RR_maxF(move.windup_end - attack.time, 0);
        const float until_blow = until_up + RR_maxF(move.hit_start - (is_up ? attack.time : move.windup_end), 0) / move.speed;
        const float half_blow = (move.hit_end - move.hit_start) / move.speed * 0.5f;
        if (attack.attacking && (attack.timer <= attack.combo_window || passing.seconds > until_blow + half_blow + step)) {
            held = held | before;
        } else {
            cpu.next_attack = AttackMove::NONE;
        }
        return;
    }
    if (!attack.can_attack || !(cpu.attack_time < self.ride.world.race.clock)) {
        return;
    }
    const AttackMoveTuning& move = moves[RR_attackFirstMove(attack.selected)];
    const float needed = RR_maxF(move.windup_end, NOT_A_TAP + step) + RR_maxF(move.hit_start - move.windup_end, 0) / move.speed;
    if (passing.seconds < needed || passing.seconds > needed + ARM_IS_UP || std::fabs(passing.beside) > armLength(move)) {
        return;
    }
    Random& random = self.ride.randomOf(self.rider.machine.racer);
    cpu.next_attack = BLOWS[RR_randI(random, static_cast<int>(std::size(BLOWS)))];
    held.set(cpu.next_attack == AttackMove::PUNCH ? RideButton::PUNCH : cpu.next_attack == AttackMove::BACKHAND ? RideButton::BACKHAND : RideButton::KICK, true);
    waitForNextAttack(self);
}
