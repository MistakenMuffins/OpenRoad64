#include "game/riders/tasks.hpp"

#include <cmath>

#include "game/core/numbers.hpp"
#include "game/physics/bike_contacts.hpp"
#include "game/race/approach.hpp"
#include "game/race/racer_info.hpp"
#include "game/riders/clear_line.hpp"
#include "game/riders/cpu_attack.hpp"
#include "game/riders/cpu_drive.hpp"
#include "game/riders/lane.hpp"
#include "game/riders/way_drive.hpp"
#include "game/riders/way_turn.hpp"

namespace {

constexpr float SLOW_RIDE = 6;    // metres a second: to where they stop, or while they wait for somebody
constexpr float SOFT_BRAKE = 3;   // metres a second less in each second
constexpr float REACHED = 4;      // metres to whom they chase

// From which speed they come to stand after so many metres, without a hurry.
float speedToStop(float dist) { return std::sqrt(2 * SOFT_BRAKE * RR_maxF(dist, 0)); }

// What a mod wants, or else what is usual for the task. Metres.
float usualDistance(RideTask task, float distance) {
    if (distance > 0) {
        return distance;
    }
    switch (task) {
        case RideTask::FOLLOW: return 15;
        case RideTask::OVERTAKE: return 10;
        case RideTask::FLEE: return 250;
        default: return 0;
    }
}

// Where the aim is, as those see it who ride the way that they ride now.
struct AimView {
    Vec2f pos;
    float gap = 0;     // metres ahead along the road; below 0: behind
    float offset = 0;  // to the right of the road's middle
    float speed = 0;   // the way that they ride; below 0: towards them if it is ahead
    float dist = 0;    // in a straight line
    bool is_on_road = false;
};

class TaskRide {
public:
    explicit TaskRide(CpuRider& self) : m_self(self), m_ride(self.ride), m_rider(self.rider), m_orders(self.rider.orders), m_state(self.rider.orders.task_state) {}

    std::optional<RideControls> run() {
        if (!keepsAim()) {
            giveTask(m_ride.world, m_rider, RideTask::NONE);
        }
        if (!m_state.has_own_way && m_rider.path.off_since < 0 && ridesAsRace()) {
            raceAfterAim();
            return std::nullopt;
        }
        m_state.has_own_way = true;
        RR_racerSmoothUpdate(m_ride, m_rider);
        updatePlace(m_ride, m_rider);
        const Bike& bike = m_rider.machine;
        if (bike.tumbling) {
            m_state.turn = TurnStage::NONE;
            m_state.stuck_time = 0;
            return RideControls();
        }
        if (isBackOnWay()) {
            goWithRace();
            raceAfterAim();
            return std::nullopt;
        }
        if (bike.state == BikeState::AIRBORNE) {
            RideControls controls;
            controls.throttle = bike.params.max_rpm;
            return controls;
        }
        m_is_standing = false;
        const RideControls controls = ride();
        m_is_standing = m_is_standing || withOrders(m_ride.world, m_rider, {}).has(RideButton::BRAKE);  // a mod has them stand
        crashIfStuck();
        return controls;
    }

private:
    // --- With the race or not ---

    // Somebody who is out or who lies there is nobody to ride after.
    bool keepsAim() const { return m_orders.aim.kind == AimKind::NOTHING || m_orders.task == RideTask::GO_TO || isThere(m_ride.world, m_orders.aim); }

    bool ridesAsRace() {
        const bool is_free = m_orders.task == RideTask::NONE || ((m_orders.task == RideTask::OVERTAKE || m_orders.task == RideTask::FLEE) && m_state.is_done);
        return !m_orders.is_backward && (is_free || racesAfterAim() || isFarBehindAim());
    }

    // With a rider who is as fast as in the race they only keep up in the same way.
    bool racesAfterAim() {
        constexpr float FAST = 12;           // metres a second
        constexpr float FAST_AT_FIRST = 18;  // so that they don't change to and fro
        const bool keeps_up = m_orders.task == RideTask::CHASE || m_orders.task == RideTask::FOLLOW || m_orders.task == RideTask::OVERTAKE;
        if (!keeps_up || m_state.speed > 0 || m_orders.aim.kind != AimKind::RIDER) {
            return false;
        }
        const AimView aim = lookForAim();
        return aim.is_on_road && aim.speed > (m_state.has_own_way ? FAST_AT_FIRST : FAST);
    }

    // What there is to do for the task while planRide() drives.
    void raceAfterAim() {
        if (m_orders.aim.kind == AimKind::NOTHING) {
            return;
        }
        const AimView aim = lookForAim();
        if (m_orders.task == RideTask::CHASE) {
            wantToHitAim();
            m_state.is_done = aim.dist < REACHED;
            m_self.most_speed = speedToAim(aim);
        } else if (m_orders.task == RideTask::FOLLOW) {
            m_state.is_done = isAtDistance(aim);
            m_self.most_speed = RR_maxF(speedToFollow(aim), SLOW_RIDE);
        } else if (m_orders.task == RideTask::OVERTAKE) {
            m_state.is_done = m_state.is_done || hasOvertaken(aim);
        }
    }

    // Then nothing gets them there sooner than riding as in the race.
    bool isFarBehindAim() {
        constexpr float FAR = 50;           // metres
        constexpr float FAR_AT_FIRST = 40;  // more than that, so that they don't change to and fro
        constexpr float SECONDS = 2;        // to brake for whoever is slower
        if (m_state.speed > 0 || (m_orders.task != RideTask::CHASE && m_orders.task != RideTask::OVERTAKE)) {
            return false;
        }
        const AimView aim = lookForAim();
        return aim.gap > FAR + (m_state.has_own_way ? FAR_AT_FIRST : 0) + SECONDS * RR_maxF(ownSpeed() - aim.speed, 0);
    }

    bool isBackOnWay() {
        constexpr float LOOKS_ALONG = 0.8f;
        if (!ridesAsRace() || m_state.turn != TurnStage::NONE) {
            return false;
        }
        const RoadSpot here = RoadAhead(m_ride.path, placeOf(m_rider), false, 0).here();
        const float offset = m_rider.path.road_offset;
        return headingAlong(m_rider, here.along) > LOOKS_ALONG && offset > -here.left - here.left_side && offset < here.right + here.right_side;
    }

    void goWithRace() {
        CpuState& cpu = m_self.cpu;
        m_state.has_own_way = false;
        cpu.stuck_checks = 0;
        cpu.start_offset = m_rider.path.offset;
        findRoadEdges(m_self);
    }

    void crashIfStuck() {
        constexpr float STANDS = 0.7f;
        constexpr float LONGEST = 8;  // seconds
        Bike& bike = m_rider.machine;
        const bool is_slow = limited(STANDS) < STANDS;  // because a mod wants it
        m_state.stuck_time = m_is_standing || is_slow || bike.body.speed > STANDS ? 0 : m_state.stuck_time + m_ride.length.seconds;
        if (m_state.stuck_time > LONGEST) {
            // As the original's riders: a crash is what puts them back on the road.
            m_state.has_no_way = m_state.goes_straight;
            m_state.goes_straight = false;
            m_state.stuck_time = 0;
            RR_racerCrashCount(m_ride, bike);
            RR_bikeCrash(m_ride, bike);
        }
    }

    // --- Parts of the tasks ---

    Vec2f ownPlace() const { return RR_vec3ToVec2(m_rider.machine.body.pos); }
    float ownSpeed() const { return m_rider.machine.body.speed; }
    void turnBack() { m_orders.is_backward = !m_orders.is_backward; }

    // What a mod wants, or else this.
    float freeSpeed(float usual) const { return m_orders.speed > 0 ? m_orders.speed : m_state.speed > 0 ? m_state.speed : usual; }
    float limited(float speed) const { return m_orders.most_speed > 0 ? RR_minF(speed, m_orders.most_speed) : speed; }

    RideControls stand() {
        m_is_standing = true;
        return standStill(m_self);
    }

    WayPlan inLane(const RoadAhead& road, float speed) const {
        return {.offset = m_orders.has_offset ? m_orders.offset : road.here().right * 0.5f, .speed = speed, .goes_for = m_orders.aim, .dodges = m_orders.dodges};
    }

    RideControls along(const RoadAhead& road, WayPlan plan) {
        plan.speed = limited(plan.speed);
        // The way back ends at the start of a track that isn't a circuit.
        constexpr float END = 12;    // metres
        constexpr float NEAR = 80;   // here they ride to the edge, and whoever has to stop behind others stays there
        constexpr float STANDS = 1;  // metres a second
        if (m_orders.is_backward && m_ride.path.start == 0) {
            const float left = m_rider.info.node_dist + m_rider.info.t * m_rider.info.node_length - END;
            const bool wants_to_aim = m_orders.task == RideTask::FOLLOW || m_orders.task == RideTask::CHASE || m_orders.task == RideTask::GO_TO;
            const bool is_at_end = left < NEAR && !wants_to_aim;
            if (left < 1 || (is_at_end && ownSpeed() < STANDS)) {
                return stand();
            }
            if (is_at_end) {
                plan.offset = edgeOf(road.here());
            }
            plan.speed = RR_minF(plan.speed, RR_maxF(speedToStop(left), 1.5f));
        }
        return rideAlong(m_self, road, plan);
    }

    // Where they stop at the right side: off the road if there is a shoulder.
    static float edgeOf(const RoadSpot& here) {
        constexpr float BESIDE_ROAD = 0.8f;
        return here.right_side > BESIDE_ROAD ? here.right + BESIDE_ROAD : here.right - BESIDE_ROAD;
    }

    // Not on a junction.
    RideControls standAtEdge(const RoadAhead& road) {
        constexpr float NEAR = 0.6f;
        const RoadSpot& here = road.here();
        const float edge = edgeOf(here);
        const float own = here.offsetOf(ownPlace());
        const float missing = edge - own;
        // Something may stand at the edge: then beside that.
        const bool is_there = std::fabs(missing) < NEAR || (std::fabs(m_self.cpu.wanted_offset - own) < NEAR && own > here.right * 0.5f);
        if (m_state.is_done || (is_there && !here.is_junction)) {
            m_state.is_done = m_state.is_done || ownSpeed() < 0.3f;
            return stand();
        }
        return rideAlong(m_self, road, {.offset = edge, .speed = limited(SLOW_RIDE), .goes_for = m_orders.aim, .dodges = m_orders.dodges});
    }

    // To a place beside the road, or the last metres to one on it.
    RideControls straightTo(const AimView& aim, float speed) {
        const float seconds = RR_clampF(aim.dist / RR_maxF(ownSpeed(), 5), 0, 1);
        const Vec3f moves = speedOf(m_ride.world, m_orders.aim);
        return rideStraight(m_self, {aim.pos.x + moves.x * seconds, aim.pos.y + moves.y * seconds}, limited(speed));
    }

    AimView lookForAim() {
        const TrackPath& path = m_ride.path;
        constexpr float FAR_FROM_ROAD = 60;
        AimView aim;
        const Vec3f place = placeOf(m_ride.world, m_orders.aim);
        aim.pos = RR_vec3ToVec2(place);
        WayPlace there;
        if (m_state.aim_node < 0) {
            there = nearestPlace(path, aim.pos);
        } else {
            there = {m_state.aim_node, m_state.aim_t};
            if (m_orders.aim.kind != AimKind::PLACE) {
                there = followPlace(path, there, aim.pos);
                const bool is_far = RR_vec2Distance(middleAt(path, there), aim.pos) > FAR_FROM_ROAD;
                there = is_far && searchesNow(m_ride.world, m_rider.machine.racer) ? nearestPlace(path, aim.pos) : there;
            }
        }
        m_state.aim_node = there.node;
        m_state.aim_t = there.t;
        const float way = m_orders.is_backward ? -1.0f : 1.0f;
        const RoadSpot spot = RoadAhead(path, there, m_orders.is_backward, 0).here();
        // While planRide() drives, their own place is still that of the last step.
        aim.gap = wayBetween(path, followPlace(path, placeOf(m_rider), ownPlace()), there) * way;
        aim.offset = spot.offsetOf(aim.pos);
        aim.speed = RR_vec2Dot(RR_vec3ToVec2(speedOf(m_ride.world, m_orders.aim)), spot.along);
        aim.dist = RR_vec2Distance(aim.pos, ownPlace());
        aim.is_on_road = aim.offset > -spot.left - spot.left_side - 0.5f && aim.offset < spot.right + spot.right_side + 0.5f;
        return aim;
    }

    // Whether they leave the road now, or are beside it already, to get to an aim that isn't on it.
    bool goesAcross(const AimView& aim, float from_dist) {
        constexpr std::uint32_t LOOK_STEPS = 8;
        constexpr float NEAR = 12;
        if (m_state.has_no_way) {
            return false;
        }
        if (aim.dist > from_dist * 1.5f) {
            m_state.goes_straight = false;
        } else if (m_ride.world.step % LOOK_STEPS == m_rider.machine.racer.index % LOOK_STEPS && aim.dist < from_dist) {
            m_state.goes_straight = aim.dist < NEAR || isClearLine(m_ride, m_rider.machine.body.pos, aim.pos);
        }
        return m_state.goes_straight;
    }

    // --- The tasks ---

    RideControls ride() {
        // The aim first, as it decides which way they ride. Then round, if they look the other way.
        AimView aim;
        if (m_orders.aim.kind != AimKind::NOTHING) {
            aim = lookForAim();
            if (wantsOtherWay(aim)) {
                turnBack();
                aim = lookForAim();
            }
        }
        const RoadAhead road = lookAhead(m_self, m_orders.is_backward);
        const bool stays = m_state.is_done && (m_orders.task == RideTask::STOP || m_orders.task == RideTask::GO_TO);
        if (stays) {
            return stand();
        }
        if (m_state.goes_straight && aim.dist > 0 && (m_orders.task == RideTask::GO_TO || m_orders.task == RideTask::CHASE)) {
            m_state.turn = TurnStage::NONE;
        } else if (isLost(road)) {
            m_state.turn = TurnStage::NONE;
            return backToRoad(road);
        } else if (const std::optional<RideControls> turning = turnTo(m_self, m_orders.is_backward)) {
            m_is_standing = m_state.turn == TurnStage::WAITS;
            return *turning;
        }
        if (m_orders.task == RideTask::TURN_ROUND) {
            goOnAfterTurn(m_ride.world, m_rider);
            return along(road, inLane(road, freeSpeed(ownSpeed() + 5)));
        }
        switch (m_orders.task) {
            case RideTask::FOLLOW: return follow(road, aim);
            case RideTask::CHASE: return chase(road, aim);
            case RideTask::OVERTAKE: return overtake(road, aim);
            case RideTask::FLEE: return flee(road, aim);
            case RideTask::GO_TO: return goTo(road, aim);
            case RideTask::STOP: return standAtEdge(road);
            case RideTask::PATROL: return along(road, inLane(road, freeSpeed(m_ride.level().top_speed * 0.4f)));
            case RideTask::TURN_ROUND:
            case RideTask::NONE: break;
        }
        return along(road, inLane(road, freeSpeed(NO_SPEED)));
    }

    bool isLost(const RoadAhead& road) const {
        constexpr float BESIDE = 5;
        const RoadSpot& here = road.here();
        const float offset = here.offsetOf(ownPlace());
        return offset < -here.left - here.left_side - BESIDE || offset > here.right + here.right_side + BESIDE;
    }

    RideControls backToRoad(const RoadAhead& road) {
        constexpr float SPEED = 14;
        const float away = std::fabs(road.here().offsetOf(ownPlace()));
        return rideStraight(m_self, road.spotAt(RR_clampF(away, 12, 40)).middle, limited(SPEED));
    }

    // Whether the aim is behind them, or will be, so that they have to turn round.
    bool wantsOtherWay(const AimView& aim) const {
        constexpr float PASSED = 12;
        constexpr float JUST_PASSED = 6;  // of somebody who stands
        constexpr float MOVES = 3;
        if (m_state.turn == TurnStage::SWINGS || m_state.is_done) {
            return false;
        }
        switch (m_orders.task) {
            case RideTask::FOLLOW:
                // The way that it goes. If it stands, the way to it.
                return std::fabs(aim.speed) > MOVES ? aim.speed < 0 : aim.gap < -PASSED;
            case RideTask::CHASE:
                return aim.gap < (std::fabs(aim.speed) < MOVES ? -JUST_PASSED : -PASSED) && aim.speed < MOVES;  // whoever comes from behind is waited for
            case RideTask::GO_TO: return aim.gap < -PASSED && !m_state.goes_straight;
            case RideTask::FLEE: return aim.gap > PASSED && !(aim.speed > ownSpeed() + MOVES);
            default: return false;
        }
    }

    float tooFarBehind(const AimView& aim) const { return aim.gap - usualDistance(RideTask::FOLLOW, m_orders.distance); }
    bool isAtDistance(const AimView& aim) const { return std::fabs(tooFarBehind(aim)) < 3 + usualDistance(RideTask::FOLLOW, m_orders.distance) * 0.1f; }
    // Faster the further it is, but never so fast that they couldn't slow down to its speed in time.
    float speedToFollow(const AimView& aim) const {
        const float too_far = tooFarBehind(aim);
        const float speed = aim.speed + too_far * 0.5f;
        return too_far > 0 ? RR_minF(speed, speedToBrake(m_self, RR_maxF(aim.speed, 0), too_far)) : speed;
    }

    RideControls follow(const RoadAhead& road, const AimView& aim) {
        m_state.is_done = isAtDistance(aim);
        const float speed = speedToFollow(aim);
        if (speed < 0.7f && aim.speed < 1) {
            return stand();
        }
        WayPlan plan = inLane(road, RR_maxF(speed, 0));
        if (!m_orders.has_offset && aim.is_on_road) {
            plan.offset = RR_clampF(aim.offset, -road.here().left + 1, road.here().right - 1);
        }
        return along(road, plan);
    }

    // They want to hit whom they chase, whatever they think of them otherwise.
    void wantToHitAim() {
        if (m_orders.aim.kind != AimKind::RIDER || m_orders.has_target) {
            return;
        }
        const float soon = m_ride.world.race.time + 1;
        CpuState& cpu = m_self.cpu;
        cpu.main_target = m_orders.aim.rider;
        cpu.target_time = soon;
        CpuDecision& decision = decisionOn(cpu, m_orders.aim.rider);
        decision.wants_hit = true;
        decision.next_time = soon;
    }

    // Of a chase: as fast as they still can and stay with it then. Whoever is behind them they let come.
    float speedToAim(const AimView& aim) const {
        if (aim.gap < -1) {
            return aim.gap < -5 ? RR_maxF(aim.speed * 0.7f, 0) : aim.speed * 0.95f;
        }
        const float then = RR_maxF(aim.speed, 0);
        return then + 0.5f + RR_minF(RR_maxF(aim.gap - 1, 0) * 0.8f, speedToBrake(m_self, then, aim.gap) - then);
    }

    RideControls chase(const RoadAhead& road, const AimView& aim) {
        constexpr float ACROSS_FROM = 80;
        constexpr float ACROSS_SPEED = 16;
        constexpr float BESIDE = 0.9f;  // for a blow
        constexpr float CLOSE = 40;
        constexpr float STRAIGHT_FROM = 25;
        wantToHitAim();
        m_state.is_done = false;
        const bool is_near = aim.dist < REACHED;
        const float their_speed = RR_vec3Length(speedOf(m_ride.world, m_orders.aim));
        const bool is_person = m_orders.aim.kind == AimKind::PERSON;
        const auto result = [&](const RideControls& controls) {
            m_state.is_done = is_near;
            return controls;
        };
        if (is_near && their_speed < 1.5f && !is_person) {
            return result(stand());
        }
        if (!aim.is_on_road && goesAcross(aim, ACROSS_FROM)) {
            const float brake = is_person ? NO_SPEED : their_speed + speedToStop(aim.dist - 2);
            return result(straightTo(aim, RR_minF(ACROSS_SPEED, brake)));
        }
        if (aim.gap > -2 && aim.dist < STRAIGHT_FROM && their_speed < SLOW_RIDE) {
            // They stand or walk: along the road they would pass them.
            return result(straightTo(aim, RR_minF(freeSpeed(NO_SPEED), is_person ? SLOW_RIDE + aim.dist * 0.3f : their_speed + 1 + speedToStop(aim.dist - 2))));
        }
        m_state.goes_straight = false;
        if (!aim.is_on_road && std::fabs(aim.gap) < 4) {
            return result(stand());  // nearer they don't get by road
        }
        WayPlan plan = inLane(road, freeSpeed(NO_SPEED));
        plan.speed = RR_minF(plan.speed, is_person && aim.gap >= -1 ? 5 + RR_maxF(aim.gap, 0) : speedToAim(aim));
        if (aim.gap < CLOSE && aim.is_on_road && !m_orders.has_offset) {
            const float own = road.here().offsetOf(ownPlace());
            const float side = is_person ? 0 : own > aim.offset ? BESIDE : -BESIDE;
            plan.offset = RR_clampF(aim.offset + side, -road.here().left + 0.5f, road.here().right - 0.5f);
        }
        return result(along(road, plan));
    }

    bool hasOvertaken(const AimView& aim) const { return aim.gap < -usualDistance(RideTask::OVERTAKE, m_orders.distance); }

    RideControls overtake(const RoadAhead& road, const AimView& aim) {
        constexpr float SPACE = 2.5f;
        constexpr float CLOSE = 40;
        m_state.is_done = m_state.is_done || hasOvertaken(aim);
        WayPlan plan = inLane(road, freeSpeed(NO_SPEED));
        plan.goes_for = {};
        if (!m_state.is_done && std::fabs(aim.gap) < CLOSE && aim.is_on_road && !m_orders.has_offset) {
            // On the side with more room.
            plan.offset = aim.offset > (road.here().right - road.here().left) * 0.5f ? aim.offset - SPACE : aim.offset + SPACE;
        }
        return along(road, plan);
    }

    RideControls flee(const RoadAhead& road, const AimView& aim) {
        m_state.is_done = m_state.is_done || aim.dist >= usualDistance(RideTask::FLEE, m_orders.distance);
        WayPlan plan = inLane(road, freeSpeed(NO_SPEED));
        if (!m_state.is_done && aim.gap > 0) {
            plan.speed = RR_minF(plan.speed, SLOW_RIDE);  // it rides away from them by itself
        }
        plan.goes_for = {};
        return along(road, plan);
    }

    RideControls goTo(const RoadAhead& road, const AimView& aim) {
        constexpr float REACHED = 3;
        constexpr float ACROSS_FROM = 70;
        constexpr float ACROSS_SPEED = 12;
        constexpr float LAST_METRES = 25;  // straight, also on the road
        if (aim.dist < REACHED) {
            m_state.is_done = ownSpeed() < 0.5f;
            return stand();
        }
        if ((!aim.is_on_road || aim.dist < LAST_METRES) && goesAcross(aim, aim.is_on_road ? LAST_METRES : ACROSS_FROM)) {
            return straightTo(aim, RR_minF(ACROSS_SPEED, speedToStop(aim.dist - REACHED * 0.5f) + 1));
        }
        if (aim.gap < 1) {
            // As near as the road goes.
            m_state.is_done = ownSpeed() < 0.5f;
            return stand();
        }
        WayPlan plan = inLane(road, RR_minF(freeSpeed(NO_SPEED), speedToStop(aim.gap) + 1));
        if (aim.gap < 60) {
            constexpr float FROM_EDGE = 1;
            plan.offset = aim.is_on_road ? aim.offset : RR_clampF(aim.offset, FROM_EDGE - road.here().left, road.here().right - FROM_EDGE);
        }
        return along(road, plan);
    }

    CpuRider& m_self;
    Ride& m_ride;
    Rider& m_rider;
    RiderOrders& m_orders;
    TaskState& m_state;
    bool m_is_standing = false;
};

}  // namespace

std::optional<RideControls> planTask(CpuRider& self) {
    // Before the start, and while the police wait beside the road, the controls aren't theirs.
    if (self.ride.path.nodes.empty() || self.rider.controls_filter != ControlsFilter::NONE || isOnApproach(self.ride, self.rider)) {
        return std::nullopt;
    }
    return TaskRide(self).run();
}
