#include "racer_info.hpp"

#include <cmath>

#include "game/core/angles.hpp"
#include "game/core/numbers.hpp"
#include "game/race/approach.hpp"
#include "game/race/rules.hpp"

void RR_racerInfoReset(const TrackPath& path, RacerInfo& info) {
    const RacerInfo fresh;
    info.cop_finished = fresh.cop_finished;
    info.finished = fresh.finished;
    info.wrecked = fresh.wrecked;
    info.busted = fresh.busted;
    info.node = fresh.node;
    info.t = fresh.t;
    info.lap = fresh.lap;
    info.has_reached_path = fresh.has_reached_path;
    info.node_length = RR_bezier2LengthRough(path.nodeCurve(0));
    info.node_dist = fresh.node_dist;
    info.off_track = fresh.off_track;
    info.off_track_gain = fresh.off_track_gain;
    info.skipped = fresh.skipped;
    info.off_track_ridden = fresh.off_track_ridden;
    info.ahead = fresh.ahead;
    info.behind = fresh.behind;
    info.nearest = fresh.nearest;
    info.ahead_gap = fresh.ahead_gap;
    info.behind_gap = fresh.behind_gap;
    info.nearest_gap = fresh.nearest_gap;
}

void RR_racerInfoPlaceAt(const TrackPath& path, float dist, const RacerInfo& info, int& node, float& t) {
    if (info.finished) {
        node = info.node;
        t = info.t;
        return;
    }
    RR_pathPlaceAt(path, dist, info.node, node, t);
}

float RR_racerInfoMove(const TrackPath& path, RacerInfo& info, int node, float t) {
    float dist = 0;
    float passed_dist = 0;
    float node_length = info.node_length;
    int i = info.node;
    dist -= info.t * node_length;
    while (i < node) {
        dist += node_length;
        passed_dist += node_length;
        i = RR_pathNodeNext(path, i);
        node_length = RR_bezier2LengthRough(path.nodeCurve(i));
    }
    while (i > node) {
        dist -= node_length;
        i = RR_pathNodePrev(path, i);
        node_length = RR_bezier2LengthRough(path.nodeCurve(i));
        passed_dist -= node_length;
    }
    dist += t * node_length;
    info.node = i;
    info.t = t;
    info.node_length = node_length;
    info.node_dist += passed_dist;
    return dist;
}

float RR_racerInfoAdvance(const TrackPath& path, RacerInfo& info, int node, float t) {
    const bool is_circuit = path.start != 0;
    if (!is_circuit && (node < info.node || (node == info.node && t < 0))) {
        info.t = 0;
        return 0;
    }
    float dist = 0;
    float passed_dist = 0;
    float node_length = info.node_length;
    int i = info.node;
    dist -= info.t * node_length;
    // The original doesn't count: it always gets there. But what a host sends could be any two nodes.
    for (int passed = 0; i != node && passed < path.nodeCount(); passed++) {
        dist += node_length;
        passed_dist += node_length;
        i = RR_pathNodeNext(path, i);
        node_length = RR_bezier2LengthRough(path.nodeCurve(i));
    }
    dist += t * node_length;
    info.node = i;
    info.node_length = node_length;
    info.t = t;
    info.node_dist += passed_dist;
    return dist;
}

float RR_racerInfoDist(const Ride& ride, Rider& rider) {
    const TrackPath& path = ride.path;
    RacerInfo& info = rider.info;
    if (info.busted || info.wrecked) {
        return 0;
    }
    float dist = info.node_dist + RR_clampF(info.t, 0, 1) * info.node_length;
    if (dist > path.path_length) {
        info.node_dist -= path.lap_length;
        info.lap++;
        const ModeRules& mode = modeRules(ride.world);
        if (!mode.has_finish) {
            info.lap = 0;
        }
        int& rounds_back = rider.orders.task_state.rounds_back;
        if (rounds_back > 0) {
            rounds_back--;
        } else if (mode.scores_laps && !rider.is_beside_race) {
            rider.score++;
        }
        dist = info.node_dist + RR_clampF(info.t, 0, 1) * info.node_length;
    }
    return dist + static_cast<float>(info.lap) * path.lap_length;
}

const TrackPos* firstInOrder(const World& world) {
    for (const TrackPos& place : world.race.order) {
        const Rider* const rider = world.riders.find(place.rider);
        if (rider == nullptr || (rider->police.duty == PoliceDuty::NONE && !rider->is_beside_race)) {
            return &place;
        }
    }
    return nullptr;
}

// --- Every step ---

bool searchesNow(const World& world, RiderId id) {
    constexpr std::uint32_t SEARCH_STEPS = 28;
    return world.phase_steps % SEARCH_STEPS == id.index * 2 % SEARCH_STEPS;
}

void RR_racerFollowPath(Ride& ride, Rider& rider) {
    PathPos& path = rider.path;
    const Vec2f pos = RR_vec3ToVec2(rider.body.body.pos);
    // The original also updates the engine's sound here, and a smoothed speed that only the computer's riders use.
    if (path.off_since < 0) {
        int seg = path.seg;
        if (crossPath(ride, rider, pos, seg, path.offset, path.t, path.normal) && RR_racerTrackUpdate(ride, rider)) {
            path.seg = seg;
        } else {
            RR_racerLeavePath(ride.world, rider);
        }
        return;
    }
    if (searchesNow(ride.world, rider.machine.racer)) {
        findPathAgain(ride, rider);
    }
}

void findPathAgain(Ride& ride, Rider& rider) {
    PathPos& path = rider.path;
    const Vec2f pos = RR_vec3ToVec2(rider.body.body.pos);
    int seg = RR_racerFindNode(ride, rider);
    if (seg == -1) {
        return;
    }
    path.normal = RR_vec3ToVec2(rider.machine.level_side);
    if (crossPath(ride, rider, pos, seg, path.offset, path.t, path.normal) && RR_racerTrackUpdate(ride, rider)) {
        path.seg = seg;
        path.off_since = -1;
    }
}

bool RR_racerTrackUpdate(Ride& ride, Rider& rider) {
    RacerInfo& info = rider.info;
    PathPos& path = rider.path;
    if (!info.racing && !info.is_cop && !rider.is_beside_race) {
        return true;
    }
    const bool was_off_path = path.off_since >= 0;
    Vec2f dir = path.normal;
    float dist = 0;
    float t = 0;
    Vec2f out;
    const Vec2f pos = RR_vec3ToVec2(rider.body.body.pos);
    const std::optional<ApproachPlace> approach = info.node == 0 ? approachAt(ride, rider, pos) : std::nullopt;
    if (approach) {
        dist = approach->offset;
        path.node = 0;
    } else if (!RR_pathNodesCross(ride.path, pos, path.node, dist, t, out, dir)) {
        return false;
    } else {
        info.has_reached_path = true;
    }
    path.road_offset = dist;
    const float moved = RR_racerInfoAdvance(ride.path, info, path.node, t);
    noteSkipped(ride, rider, moved, was_off_path);
    trackPosOf(ride.world, rider).dist = approach && !info.busted && !info.wrecked ? -approach->behind : RR_racerInfoDist(ride, rider);
    return true;
}

void noteSkipped(Ride& ride, Rider& rider, float moved, bool was_off_path) {
    RacerInfo& info = rider.info;
    const PathPos& path = rider.path;
    const float odometer = rider.machine.odometer;
    const PathNode& node = ride.path.nodes[static_cast<std::size_t>(path.node)];
    const float right = roadWidth(node.right_width) + innerShoulder(node.right_shoulder) + outerShoulder(node.right_shoulder);
    const float left = roadWidth(node.left_width) + innerShoulder(node.left_shoulder) + outerShoulder(node.left_shoulder);
    const float past_left = -path.road_offset - left;
    const float past_right = path.road_offset - right;

    constexpr float OFF_TRACK = 8;           // from the shoulder
    constexpr float OFF_TRACK_MIDDLE = 16;   // and from the middle of the road
    float skipped = 0;
    const bool is_off_track = (past_left > OFF_TRACK && path.road_offset < -OFF_TRACK_MIDDLE) || (past_right > OFF_TRACK && path.road_offset > OFF_TRACK_MIDDLE);
    if (is_off_track) {
        if (!info.off_track) {
            info.off_track_ridden = odometer;
            info.off_track_gain = 0;
        }
        info.off_track = true;
        info.off_track_gain += moved;
    } else {
        if (was_off_path) {
            const float rode = odometer - path.off_ridden;
            if (rode < moved) {
                skipped += moved - rode;
            }
        } else if (info.off_track) {
            const float rode = odometer - info.off_track_ridden;
            if (rode < info.off_track_gain) {
                skipped += info.off_track_gain - rode;
            }
        }
        info.off_track = false;
        info.off_track_ridden = -1;
        info.off_track_gain = 0;
    }

    info.skipped += skipped;
    if (hasFinish(ride.world.rules.mode)) {
        const float before = info.skipped - skipped;
        const float finish = finishDist(ride.path, ride.world.rules.mode);
        for (const float share : {0.01f, 0.025f, CHEATER_SHARE}) {
            if (before < finish * share && info.skipped > finish * share) {
                ride.send({.kind = RideEventKind::SHORTCUT, .rider = rider.machine.racer, .place = rider.body.body.pos, .strength = share});
                info.is_cheater = info.is_cheater || share == CHEATER_SHARE;
                // Left out: in the original's Big Game this ends the race for him 6 seconds later.
            }
        }
    }
}

void RR_racerLeavePath(const World& world, Rider& rider) {
    if (rider.path.off_since < 0) {
        rider.path.off_since = world.race.time;
        rider.path.off_ridden = rider.machine.odometer;
    }
}

int RR_racerFindNode(const Ride& ride, Rider& rider) {
    const TrackPath& path = ride.path;
    const Body& body = rider.body.body;
    const Vec2f pos = RR_vec3ToVec2(body.pos);
    const int start = rider.info.node;
    const auto node_pos = [&](int node) { return path.nodes[static_cast<std::size_t>(node)].pos; };
    constexpr float MOST_DIST = 80;
    constexpr int CIRCUIT_NODES = 4;     // how much further it looks in a circuit
    constexpr float WRONG_WAY = -0.15f;
    const auto looks_along = [&](const Vec2f& way) { return way.x * body.axes.x.x + way.y * body.axes.x.y >= WRONG_WAY; };
    if (const std::optional<ApproachPlace> approach = start == 0 ? approachAt(ride, rider, pos) : std::nullopt) {
        if (!looks_along(RR_bezier2Tangent(approach->curve, approach->t))) {
            return -1;
        }
        rider.path.node = 0;
        return 0;
    }
    int i = start < 2 ? 2 : start;
    int end = path.end;
    if (isCircuit(ride.world.rules.mode) && i + CIRCUIT_NODES < end) {
        end = i + CIRCUIT_NODES;
    }
    int nearest = -1;
    float best_dist = MOST_DIST;
    for (; i <= end; i += 2) {
        const float dist = RR_bezier2DistanceRough(path.nodeCurve(i), pos);
        if (dist < best_dist) {
            best_dist = dist;
            nearest = i;
        }
    }
    if (nearest == -1) {
        return -1;
    }
    const Vec2f path_dir = RR_vec2Sub(node_pos(nearest + 1), node_pos(nearest - 1));
    const Vec2f offset = RR_vec2Sub(pos, node_pos(nearest));
    if (RR_vec2Dot(path_dir, offset) < 0) {
        nearest -= 2;  // not there yet
    }
    if (nearest < start) {
        nearest = start;
    }
    if (!looks_along(path_dir)) {
        return -1;
    }
    rider.path.node = nearest;
    return nearest;
}

// --- His place beside the path ---

void RR_racerPathReset(Rider& rider) {
    rider.path.off_since = -1;
    rider.path.offset = 0;
    rider.path.t = 0;
    rider.path.normal = RR_vec3ToVec2(rider.machine.level_side);
    rider.path.normal_ahead = rider.path.normal;
    forgetLately(rider.deeds);
}

void RR_racerPathInit(const Ride& ride, Rider& rider) {
    PathPos& path = rider.path;
    path = {};
    path.normal = RR_vec3ToVec2(rider.machine.level_side);
    path.normal_ahead = path.normal;
    path.node = rider.info.node;
    rider.deeds = {};
    // PathPos's own offset and t stay 0 until the first step.
    float t = 0;
    crossPath(ride, rider, RR_vec3ToVec2(rider.machine.body.pos), path.seg, rider.cpu.start_offset, t, path.normal);
}

// --- The arrow ---

namespace {

void turnTo(const Ride& ride, Rider& rider, float ahead) {
    int node = 0;
    float t = 0;
    RR_racerInfoPlaceAt(ride.path, rider.info.t * rider.info.node_length + ahead, rider.info, node, t);
    const Vec2f place = RR_bezier2Point(ride.path.nodeCurve(node), t);
    const Body& body = rider.body.body;
    rider.path.way_angle = RR_angleDiff(RR_angleWrap(RR_atan2Fast(place.y - body.pos.y, place.x - body.pos.x)), body.euler.z);
}

}  // namespace

// Towards the path a little less further on than he has ridden since he left it.
void RR_racerWayBack(const Ride& ride, Rider& rider) {
    float ahead = (rider.machine.odometer - rider.path.off_ridden) * 0.7f;
    if (isCircuit(ride.world.rules.mode)) {
        const float most = ride.path.path_length * 0.2f;
        if (ahead > most) {
            ahead = most;
        }
    }
    turnTo(ride, rider, ahead);
}

void RR_racerWayAhead(const Ride& ride, Rider& rider) {
    constexpr float AHEAD = 50;
    turnTo(ride, rider, AHEAD);
}

RacerArrow RR_racerArrow(const TrackPath& path, const World& world, const Rider& rider) {
    using Reason = RacerArrow::Reason;
    constexpr float SHOW_BEFORE = 240;
    constexpr float SHOW_BEHIND = 10;
    if (rider.machine.tumbling) {
        return {};
    }
    if (rider.path.off_since >= 0) {
        return {RR_turnKind(rider.path.way_angle), Reason::OFF_PATH};
    }
    if (rider.info.off_track) {
        return {RR_turnKind(rider.path.way_angle), Reason::OFF_TRACK};
    }
    const float dist = trackPosOf(world, rider).dist;
    for (const Turn& turn : path.turns) {
        if (turn.dist > dist - SHOW_BEHIND && turn.dist - dist < SHOW_BEFORE) {
            return {turn.kind, Reason::TURN};
        }
    }
    return {};
}
