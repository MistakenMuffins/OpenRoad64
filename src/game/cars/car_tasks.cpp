#include "game/cars/car_tasks.hpp"

#include <cmath>
#include <optional>

#include "game/cars/car_driver.hpp"
#include "game/cars/car_others.hpp"
#include "game/cars/car_road.hpp"
#include "game/cars/car_route.hpp"
#include "game/cars/car_steering.hpp"
#include "game/cars/car_stuck.hpp"
#include "game/cars/car_turn.hpp"
#include "game/core/angles.hpp"
#include "game/core/numbers.hpp"
#include "game/riders/clear_line.hpp"

namespace {

constexpr float ROAD_SPEED = 30;  // metres a second, times what is usual for the model: as the original's traffic
constexpr float SLOW_DRIVE = 5;

// What a mod wants, or else what is usual for the task. Metres.
float usualDistance(CarTask task, float distance) {
    if (distance > 0) {
        return distance;
    }
    switch (task) {
        case CarTask::FOLLOW: return 15;
        case CarTask::FLEE: return 250;
        case CarTask::GO_TO: return 3;
        default: return 0;
    }
}

// Where the aim is, as the car sees it.
struct AimView {
    Vec2f pos;
    Vec2f moves;       // metres a second
    float dist = 0;    // in a straight line
    bool is_on_road = false;
    std::optional<float> gap = {};  // metres along the road until it, if it is on the way that the car sees; below 0: behind
    float offset = 0;       // then to the right of the road's middle
    float along_speed = 0;  // then the way that the car drives
};

class TaskDrive {
public:
    explicit TaskDrive(CarSelf& self) : m_self(self), m_ride(self.ride), m_orders(self.orders), m_way(self.way) {}

    CarControls run() {
        if (m_orders.task == CarTask::NONE || stays()) {
            return standStill(m_self);
        }
        if (needsAim() && !keepsAim()) {
            giveTask(m_ride.world, m_self.car, CarTask::DRIVE);
        }
        followRoad(m_self);
        if (!m_self.hasRoad() && isTurning(m_way.move)) {
            beginMove(m_way, CarMove::NONE);  // there is none to turn on
        }
        const CarControls controls = drive();
        noticeStuck(m_self, controls, m_is_blocked, m_is_by_fixed, m_free_side);
        return controls;
    }

private:
    bool needsAim() const {
        return m_orders.task == CarTask::FOLLOW || m_orders.task == CarTask::CHASE || m_orders.task == CarTask::FLEE || m_orders.task == CarTask::GO_TO;
    }
    // Somebody who is out or who lies there is nobody to drive after. But it can go to them.
    bool keepsAim() const {
        return m_orders.task == CarTask::GO_TO ? m_orders.aim.kind != AimKind::NOTHING && !hasLeft(m_ride.world, m_orders.aim) : isThere(m_ride.world, m_orders.aim);
    }
    bool stays() const { return m_way.is_done && (m_orders.task == CarTask::GO_TO || m_orders.task == CarTask::PULL_OVER); }

    CarControls drive() {
        if (m_way.move == CarMove::BACKS_OFF) {
            return backOff(m_self);
        }
        if (isTurning(m_way.move)) {
            const CarControls controls = turnRound(m_self);
            if (m_way.move == CarMove::NONE && m_orders.task == CarTask::TURN_ROUND) {
                goOnAfterTurn();
            }
            return controls;
        }
        if (needsAim()) {
            lookForAim();
        }
        switch (m_orders.task) {
            case CarTask::DRIVE: return driveOn();
            case CarTask::FOLLOW: return follow();
            case CarTask::CHASE: return chase();
            case CarTask::FLEE: return flee();
            case CarTask::GO_TO: return goTo();
            case CarTask::TURN_ROUND: return turnNow();
            case CarTask::PULL_OVER: return pullOver();
            case CarTask::REJOIN: return rejoin();
            case CarTask::NONE: break;
        }
        return stand();
    }

    // --- Speeds ---

    float usualSpeed() const { return RR_minF(ROAD_SPEED * m_self.car.speed_scale, m_self.tuning.fastest); }
    // What a mod wants, or else this.
    float freeSpeed(float usual) const { return m_orders.speed > 0 ? m_orders.speed : usual; }

    CarControls stand() const { return standStill(m_self); }

    // --- Along the road ---

    CarRoad lookAhead() const {
        constexpr float LEAST = 60;
        constexpr float SECONDS = 2;
        const float speed = RR_maxF(m_self.speed(), 0);
        return {m_self, RR_maxF(LEAST, speed * speed / (2 * softBraking(m_self)) + speed * SECONDS)};
    }

    CarLine ownLine() const { return m_orders.has_offset ? CarLine{false, m_orders.offset} : CarLine(); }

    CarControls along(const CarRoad& road, const CarLine& line, float wanted) {
        wanted = limited(m_self, wanted);
        const CarPassage passage = findPassage(m_self, road, line, wanted);
        const float own = road.here().offsetOf(m_self.pos()) - line.at(road.here());
        const float curvature = curvatureAlong(m_self, road, line, passage.shift);
        wanted = RR_minF(RR_minF(wanted, passage.speed), RR_minF(speedForBends(m_self, road, line, passage.shift), speedInCurve(m_self, curvature)));
        m_is_blocked = m_is_blocked || passage.is_blocked;
        m_is_by_fixed = m_is_by_fixed || passage.is_by_fixed;
        m_free_side = std::fabs(passage.shift - own) > 0.5f ? RR_signI(passage.shift - own) : 0;
        CarControls controls;
        steerCurve(m_self, curvature, controls);
        setSpeed(m_self, wanted, controls);
        return controls;
    }

    // On along its road. Where that ends it turns round.
    CarControls alongRoad(const CarRoad& road, const CarLine& line, float wanted) {
        constexpr float END = 14;  // metres before it
        if (isLost(road)) {
            return backToRoad(road);
        }
        if (road.hasEnd()) {
            const float left = road.length() - END - m_self.car.length * 0.5f;
            if (left < 1) {
                beginTurn(m_self);
                return stand();
            }
            wanted = RR_minF(wanted, RR_maxF(speedToBrake(m_self, 0, left), 2));
        }
        return along(road, line, wanted);
    }

    bool isLost(const CarRoad& road) const {
        constexpr float BESIDE = 6;
        const CarSpot& here = road.here();
        const float offset = here.offsetOf(m_self.pos());
        const float ordered = m_orders.has_offset ? std::fabs(m_orders.offset) : 0;
        return offset < -RR_maxF(here.left + here.left_side, ordered) - BESIDE || offset > RR_maxF(here.right + here.right_side, ordered) + BESIDE ||
               std::fabs(here.alongOf(m_self.pos())) > 3 * BESIDE;
    }

    CarControls backToRoad(const CarRoad& road) {
        constexpr float SPEED = 13;
        const CarSpot& here = road.here();
        const float away = RR_vec2Distance(here.middle, m_self.pos());
        const float nearest = RR_clampF(away * 0.6f, 12, 50);
        const CarSpot spot = road.spotAt(nearest);
        Vec2f to = spot.at(spot.lane);
        // Where a wall is in between, to a place further on that has none before it.
        constexpr float FARTHEST = 60, STEP = 12;  // metres
        for (float ahead = nearest; ahead <= FARTHEST; ahead += STEP) {
            const CarSpot further = road.spotAt(ahead);
            const Vec2f place = further.at(further.lane);
            if (isClearLine(m_ride, m_self.car.body.pos_next, place, halfWidth())) {
                to = place;
                break;
            }
        }
        return straightTo(to, RR_minF(freeSpeed(usualSpeed()), SPEED));
    }

    // --- Across country ---

    CarControls straightTo(const Vec2f& to, float wanted) {
        constexpr float RUN_UP_SPEED = 9;
        constexpr float LONGEST_RUN_UP = 4;  // seconds, for one that isn't told to drive slowly
        const Vec2f own = m_self.pos();
        const Vec2f front = m_self.front();
        wanted = limited(m_self, wanted);
        if (m_way.move == CarMove::RUNS_UP && m_way.move_time > LONGEST_RUN_UP * slowness(m_self)) {
            beginMove(m_way, CarMove::NONE);
        } else if (m_way.move == CarMove::NONE && isInsideCircle(m_self, to)) {
            constexpr float RUN_UP = 15;  // metres
            const bool has_way = isClearLine(m_ride, m_self.car.body.pos_next, {own.x + front.x * RUN_UP, own.y + front.y * RUN_UP}, halfWidth());
            if (!has_way && !hasRoom(m_self, true, 2)) {
                return stand();
            }
            beginMove(m_way, has_way ? CarMove::RUNS_UP : CarMove::BACKS_OFF);
            m_way.move_side = front.x * (to.y - own.y) - front.y * (to.x - own.x) < 0 ? 1 : -1;
        }
        if (m_way.move == CarMove::RUNS_UP) {
            // Straight on, until it is far enough away to turn to it.
            const float dist = RR_vec2Distance(own, to);
            if (dist > 3.2f * turnRadius(m_self.car, m_self.tuning, 0) || RR_vec2Dot(front, RR_vec2Sub(to, own)) > 0.94f * dist) {
                beginMove(m_way, CarMove::NONE);
            } else {
                CarControls controls;
                steerCurve(m_self, 0, controls);
                m_is_blocked = !hasRoom(m_self, false, 4);
                setSpeed(m_self, m_is_blocked ? 0 : RR_minF(wanted, RUN_UP_SPEED), controls);
                return controls;
            }
        }
        const CarRoad line(own, to, 60 + RR_maxF(m_self.speed(), 0) * 3);
        return along(line, {.is_in_lane = false}, wanted);
    }

    float halfWidth() const { return m_self.car.width * 0.5f; }

    // Both are on this road, and it leads there.
    bool leadsThere() const { return m_aim.is_on_road && m_aim.gap && *m_aim.gap > 0 && isOnRoad(); }

    // On the same piece of road there is nothing between them.
    bool isNearOnRoad() const {
        constexpr float CLOSE = 30;
        return m_aim.is_on_road && m_aim.gap && std::fabs(*m_aim.gap) < CLOSE && m_aim.dist < CLOSE && isOnRoad();
    }

    bool isOnRoad() const {
        const MapPlace place = m_self.place();
        const RoadSides sides = m_self.roads.sidesAt(place, false);
        const Vec2f along = m_self.roads.alongAt(place, false);
        const Vec2f to = RR_vec2Sub(m_self.pos(), m_self.roads.middleAt(place));
        const float offset = to.x * along.y - to.y * along.x;
        return offset > -sides.left && offset < sides.right;
    }

    // Whether it leaves the road now, or is beside it already, to get straight to the aim.
    bool goesAcross(const Vec2f& to, float from_dist) {
        constexpr float LOOK_SECONDS = 0.4f;
        const float dist = RR_vec2Distance(to, m_self.pos());
        if (dist > from_dist * 1.4f || m_way.tries > 1) {
            m_way.goes_straight = false;
        } else if (isNearOnRoad()) {
            m_way.goes_straight = true;
        } else if (leadsThere()) {
            m_way.goes_straight = false;  // cutting its bends would only take it off the road
        } else if (m_self.looksNow(LOOK_SECONDS) && (dist < from_dist || m_way.goes_straight)) {
            m_way.goes_straight = isClearLine(m_ride, m_self.car.body.pos_next, to, halfWidth());
        }
        return m_way.goes_straight;
    }

    // --- The aim ---

    void lookForAim() {
        constexpr float BESIDE = 1.5f;  // metres: where roads part it may still count as on the other one
        const World& world = m_ride.world;
        m_aim.pos = RR_vec3ToVec2(placeOf(world, m_orders.aim));
        m_aim.moves = RR_vec3ToVec2(speedOf(world, m_orders.aim));
        m_aim.dist = RR_vec2Distance(m_aim.pos, m_self.pos());
        if (!m_self.hasRoad()) {
            return;
        }
        followAim(m_self, m_aim.pos);
        const MapPlace place = {m_way.aim_curve, m_way.aim_t};
        const RoadSides sides = m_self.roads.sidesAt(place, false);
        const Vec2f along = m_self.roads.alongAt(place, false);
        const Vec2f to = RR_vec2Sub(m_aim.pos, m_self.roads.middleAt(place));
        const float offset = to.x * along.y - to.y * along.x;
        m_aim.is_on_road = offset > -sides.left - sides.left_side - BESIDE && offset < sides.right + sides.right_side + BESIDE && RR_vec2Length(to) < std::fabs(offset) + 5;
        // On its own road also behind it.
        const int own_road = m_self.roads.curve(m_way.curve).road;
        if (m_self.roads.curve(place.curve).road == own_road) {
            const float gap = m_self.roads.distOf(place) - m_self.roads.distOf(m_self.place());
            m_aim.gap = m_way.is_against ? -gap : gap;
            m_aim.offset = m_way.is_against ? -offset : offset;
            m_aim.along_speed = RR_vec2Dot(m_aim.moves, along) * (m_way.is_against ? -1.0f : 1.0f);
        }
    }

    // The same for one on the next roads that the car sees.
    void lookForAimOn(const CarRoad& road) {
        const int aim_road = m_self.roads.curve(m_way.aim_curve).road;
        bool is_on_way = false;
        for (const int end : m_way.next_ends) {
            is_on_way = is_on_way || (end != NO_END && end / 2 == aim_road);
        }
        if (m_aim.gap || !is_on_way) {
            return;
        }
        const CarSpot& spot = road.nearestTo(m_aim.pos);
        constexpr float BESIDE = 40;  // metres: further away another part of the road may be nearer
        if (spot.dist + CarRoad::SPACE < road.length() && std::fabs(spot.alongOf(m_aim.pos)) < 2 * CarRoad::SPACE && std::fabs(spot.offsetOf(m_aim.pos)) < BESIDE) {
            m_aim.gap = spot.dist + spot.alongOf(m_aim.pos);
            m_aim.offset = spot.offsetOf(m_aim.pos);
            m_aim.along_speed = RR_vec2Dot(m_aim.moves, spot.along);
        }
    }

    // How far it still is, about, where the car doesn't see it.
    float gapToAim() const { return m_aim.gap ? *m_aim.gap : m_aim.dist * 1.1f; }

    // On the way to the aim by road. Whether it begins to turn round for that.
    bool turnsToAim() {
        constexpr float COMES = 3;         // metres a second
        constexpr float SOON = 10;         // seconds
        constexpr float JUST_PASSED = 80;  // metres
        const bool turns = chooseWayTo(m_self, {m_way.aim_curve, m_way.aim_t});
        // Whoever comes from behind is waited for, if that doesn't take long.
        const bool is_coming = m_aim.gap && *m_aim.gap < 0 && m_aim.along_speed > COMES && -*m_aim.gap < m_aim.along_speed * SOON && m_orders.task != CarTask::GO_TO;
        if (!turns && m_aim.gap && *m_aim.gap < -JUST_PASSED) {
            m_aim.gap = std::nullopt;  // the way round to there is shorter
        }
        if (!turns || is_coming) {
            chooseAnyWay(m_self);
            return false;
        }
        beginTurn(m_self);
        return true;
    }

    // Where it will be when the car gets there.
    Vec2f meetingPlace() const {
        constexpr float LONGEST = 2.5f;  // seconds: nobody goes straight on for longer
        constexpr float SLOWEST = 10;
        const float speed = RR_maxF(m_self.speed(), SLOWEST);
        Vec2f place = m_aim.pos;
        for (int i = 0; i < 3; i++) {
            const float time = RR_minF(RR_vec2Distance(place, m_self.pos()) / speed, LONGEST);
            place = {m_aim.pos.x + m_aim.moves.x * time, m_aim.pos.y + m_aim.moves.y * time};
        }
        return place;
    }

    // --- The tasks ---

    CarControls driveOn() {
        if (!m_self.hasRoad()) {
            return stand();
        }
        chooseAnyWay(m_self);
        return alongRoad(lookAhead(), ownLine(), freeSpeed(usualSpeed()));
    }

    CarControls turnNow() {
        if (!m_self.hasRoad()) {
            goOnAfterTurn();
            return stand();
        }
        const CarRoad road = lookAhead();
        if (isLost(road)) {
            return backToRoad(road);
        }
        beginTurn(m_self);
        return turnRound(m_self);
    }

    void goOnAfterTurn() {
        const CarTask task = m_way.next_task;
        const Aim aim = m_way.next_aim;
        giveTask(m_ride.world, m_self.car, task, aim, m_way.next_distance);
    }

    CarControls follow() {
        constexpr float ACROSS_FROM = 60;
        const float distance = usualDistance(CarTask::FOLLOW, m_orders.distance);
        const float room = 3 + distance * 0.1f;
        const bool is_across = !m_aim.is_on_road && goesAcross(m_aim.pos, ACROSS_FROM);
        if (!is_across && (!m_self.hasRoad() || m_way.has_no_way)) {
            chooseWayTo(m_self, {m_way.aim_curve, m_way.aim_t});
            return stand();
        }
        if (is_across) {
            const float too_far = m_aim.dist - distance;
            m_way.is_done = std::fabs(too_far) < room;
            const float speed = RR_minF(RR_vec2Length(m_aim.moves) + too_far * 0.4f, speedToBrake(m_self, RR_vec2Length(m_aim.moves), too_far));
            return too_far > 0 ? straightTo(m_aim.pos, speed) : stand();
        }
        if (turnsToAim()) {
            return stand();
        }
        const CarRoad road = lookAhead();
        lookForAimOn(road);
        const float too_far = gapToAim() - distance;
        m_way.is_done = m_aim.gap && std::fabs(too_far) < room;
        const float their_speed = m_aim.gap ? RR_maxF(m_aim.along_speed, 0) : 0;
        float speed = RR_minF(m_self.tuning.fastest, m_aim.gap ? their_speed + too_far * 0.4f : m_self.tuning.fastest);
        speed = too_far > 0 ? RR_minF(speed, speedToBrake(m_self, their_speed, too_far)) : speed;
        if (speed < 0.7f) {
            return stand();
        }
        return alongRoad(road, ownLine(), speed);
    }

    CarControls chase() {
        constexpr float ACROSS_FROM = 130;
        constexpr float TOUCHES = 1.2f;
        m_way.is_done = m_aim.dist < m_self.car.length * 0.5f + TOUCHES;
        const float speed = freeSpeed(m_self.tuning.fastest);
        const Vec2f there = meetingPlace();
        if (m_orders.aim.kind == AimKind::PLACE && m_way.is_done) {
            return stand();
        }
        if (goesAcross(there, ACROSS_FROM)) {
            return straightTo(there, speed);
        }
        if (m_way.move == CarMove::RUNS_UP) {
            beginMove(m_way, CarMove::NONE);
        }
        if (!m_self.hasRoad()) {
            return stand();
        }
        if (turnsToAim()) {
            return stand();
        }
        const CarRoad road = lookAhead();
        lookForAimOn(road);
        CarLine line = ownLine();
        float wanted = speed;
        constexpr float CLOSE = 50;
        if (m_aim.gap && *m_aim.gap < 0) {
            wanted = RR_minF(wanted, RR_maxF(m_aim.along_speed * 0.6f, SLOW_DRIVE));  // it lets them come
        } else if (m_aim.gap && *m_aim.gap < CLOSE && !m_orders.has_offset) {
            const CarSpot& here = road.here();
            line = {false, RR_clampF(m_aim.offset, -here.left - here.left_side, here.right + here.right_side)};
            // As near as the road goes to one that it can't get to. Else slowly enough to turn to them.
            wanted = RR_minF(wanted, m_aim.is_on_road ? RR_maxF(speedToReach(m_self, there), SLOW_DRIVE) : speedToBrake(m_self, 0, *m_aim.gap - 3));
        }
        return alongRoad(road, line, wanted);
    }

    CarControls flee() {
        constexpr float ROOM_TO_TURN = 60;  // metres
        m_way.is_done = m_way.is_done || m_aim.dist >= usualDistance(CarTask::FLEE, m_orders.distance);
        if (!m_self.hasRoad()) {
            return stand();
        }
        const bool is_ahead = m_aim.gap && *m_aim.gap > 0;
        if (!m_way.is_done && is_ahead && *m_aim.gap > ROOM_TO_TURN && m_aim.along_speed < m_self.speed()) {
            beginTurn(m_self);
            return stand();
        }
        chooseWayFrom(m_self, m_aim.pos);
        return alongRoad(lookAhead(), ownLine(), freeSpeed(m_way.is_done ? usualSpeed() : m_self.tuning.fastest));
    }

    CarControls goTo() {
        constexpr float ACROSS_FROM = 90;
        constexpr float ACROSS_SPEED = 14;
        constexpr float LAST_METRES = 30;  // straight, also on the road
        const float reached = usualDistance(CarTask::GO_TO, m_orders.distance);
        const float left = m_aim.dist - reached * 0.6f;
        if (m_aim.dist < reached) {
            return stop();
        }
        if ((!m_aim.is_on_road || m_aim.dist < LAST_METRES || !m_self.hasRoad()) && goesAcross(m_aim.pos, m_aim.is_on_road ? LAST_METRES : ACROSS_FROM)) {
            return straightTo(m_aim.pos, RR_minF(RR_minF(ACROSS_SPEED, freeSpeed(ACROSS_SPEED)), RR_maxF(speedToBrake(m_self, 0, left), 1.5f)));
        }
        if (m_way.move == CarMove::RUNS_UP) {
            beginMove(m_way, CarMove::NONE);
        }
        if (!m_self.hasRoad()) {
            return stand();
        }
        constexpr float NEAREST = 12;  // to the place on the road that is the nearest to it
        if (m_aim.gap && *m_aim.gap < 1 && *m_aim.gap > -NEAREST) {
            return stop();  // as near as it gets
        }
        if (turnsToAim() || m_way.has_no_way) {
            return stand();
        }
        const CarRoad road = lookAhead();
        lookForAimOn(road);
        CarLine line = ownLine();
        float wanted = freeSpeed(usualSpeed());
        if (m_aim.gap) {
            constexpr float CLOSE = 50;
            const float to_place = m_aim.is_on_road ? *m_aim.gap - reached * 0.6f : *m_aim.gap;
            wanted = RR_minF(wanted, RR_maxF(speedToBrake(m_self, 0, to_place), 1.5f));
            if (*m_aim.gap < CLOSE) {
                const CarSpot& here = road.here();
                line = {false, RR_clampF(m_aim.offset, halfWidth() - here.left, here.right - halfWidth())};
            }
        }
        return alongRoad(road, line, wanted);
    }

    // Arrived: it stays there from when it stands.
    CarControls stop() {
        m_way.is_done = std::fabs(m_self.speed()) < 0.5f;
        return stand();
    }

    // At the right side: off the road, if the shoulder is wide enough.
    CarControls pullOver() {
        constexpr float NEAR = 0.7f;
        constexpr float LONGEST = 10;  // seconds that it looks for a better place
        if (!m_self.hasRoad()) {
            return stop();
        }
        chooseAnyWay(m_self);
        const CarRoad road = lookAhead();
        const CarSpot& here = road.here();
        const auto edge_of = [&](const CarSpot& spot) { return RR_maxF(spot.right + RR_minF(spot.right_side, 2 * halfWidth() + 0.3f) - halfWidth(), spot.right - halfWidth()); };
        const float own = here.offsetOf(m_self.pos());
        const bool looks_along = RR_vec2Dot(m_self.front(), here.along) > 0.98f;
        // Something may stand there, or it is too steep: then beside that.
        const bool is_enough = m_way.wait_time > 1 || m_way.move_time > LONGEST * slowness(m_self);
        const bool is_there = std::fabs(own - edge_of(here)) < NEAR || (own > here.right * 0.4f && is_enough);
        if (is_there && looks_along && !here.is_junction) {
            return stop();
        }
        // Until it is off a junction it goes on, and then it slows down on its way to the side.
        const float speed = here.is_junction ? SLOW_DRIVE * 2 : RR_maxF(SLOW_DRIVE, RR_minF(m_self.speed(), std::fabs(edge_of(here) - own) * 2.5f));
        return alongRoad(road, {false, edge_of(road.spotAt(CarRoad::SPACE))}, speed);
    }

    // To a lane of the race's road. Which of the two directions doesn't matter: the traffic has both.
    CarControls rejoin() {
        constexpr float IN_LANE = 0.7f;        // metres
        constexpr float LOOKS_ALONG = 0.995f;  // about 6 degrees
        m_way.is_done = false;
        if (!m_self.hasRoad()) {
            return stand();
        }
        const bool is_there = isRaceRoad(m_ride, m_self.roads, m_way.curve);
        if (!is_there) {
            if (m_way.aim_curve == NO_CURVE) {
                const MapPlace goal = raceRoadNear(m_self);
                m_way.aim_curve = goal.curve;
                m_way.aim_t = goal.t;
            }
            if (chooseWayTo(m_self, {m_way.aim_curve, m_way.aim_t})) {
                beginTurn(m_self);
                return stand();
            }
        }
        chooseAnyWay(m_self);
        const CarRoad road = lookAhead();
        const CarSpot& here = road.here();
        const bool is_in_lane = std::fabs(here.offsetOf(m_self.pos()) - here.lane) < IN_LANE && RR_vec2Dot(m_self.front(), here.along) > LOOKS_ALONG;
        m_way.is_done = is_there && is_in_lane && !here.is_junction && m_self.speed() > 1;
        return alongRoad(road, {}, freeSpeed(usualSpeed()));
    }

    CarSelf& m_self;
    Ride& m_ride;
    CarOrders& m_orders;
    CarWay& m_way;
    AimView m_aim;
    bool m_is_blocked = false;  // by others, in this step
    bool m_is_by_fixed = false;
    int m_free_side = 0;        // as noticeStuck() wants it
};

}  // namespace

CarControls doTask(CarSelf& self) { return TaskDrive(self).run(); }
