#include "game/race/road_map.hpp"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <functional>
#include <limits>
#include <queue>
#include <utility>

#include "game/core/numbers.hpp"
#include "game/race/road_blocks.hpp"

namespace {

constexpr float FAR_AWAY = std::numeric_limits<float>::max();

// As wishedOffset() in traffic.cpp has it.
RoadSides sidesOf(const RoadNode& node) {
    const bool has_extra_lane = (node.lanes & RoadNode::EXTRA_LANE) != 0;
    const int lanes = lanesLeft(node.lanes) + lanesRight(node.lanes) + (has_extra_lane ? 1 : 0);
    RoadSides sides;
    sides.left = roadWidth(node.left_width);
    sides.right = roadWidth(node.right_width);
    sides.left_side = innerShoulder(node.left_shoulder);
    sides.right_side = innerShoulder(node.right_shoulder);
    sides.lane = (sides.left + sides.right) / static_cast<float>(lanes) * (has_extra_lane ? 1.0f : 0.5f);
    return sides;
}

}  // namespace

RoadMap::RoadMap(std::span<const RoadNetwork* const> networks, const WorldMap* world) {
    for (const RoadNetwork* const network : networks) {
        add(*network);
    }
    findSharpExits();
    buildSquares();
    m_blocks.resize(m_curves.size());
    for (int i = 0; world != nullptr && i < curveCount(); i++) {
        m_blocks[static_cast<std::size_t>(i)] = blocksOn(*world, *this, i);
    }
}

void RoadMap::add(const RoadNetwork& network) {
    const int first_end = endCount();
    const auto node_at = [&](int number) -> const RoadNode& { return network.nodes[static_cast<std::size_t>(number)]; };
    const auto pos_at = [&](int number) { return Vec2f{node_at(number).x, node_at(number).y}; };
    for (std::size_t i = 0; i + 1 < network.ends.size(); i += 2) {
        const int first = network.ends[i];
        const int last = network.ends[i + 1];
        Road road = {.first_curve = curveCount()};
        for (int node = first; node + 2 <= last; node += 2) {
            RoadCurve curve;
            curve.shape = {pos_at(node), pos_at(node + 2), pos_at(node + 1)};
            curve.length = RR_maxF(RR_bezier2LengthRough(curve.shape), 0.01f);
            curve.from_start = road.length;
            curve.road = static_cast<int>(m_roads.size());
            curve.at_a = sidesOf(node_at(node));
            curve.at_b = sidesOf(node_at(node + 2));
            road.length += curve.length;
            road.curve_count++;
            m_curves.push_back(curve);
        }
        m_roads.push_back(road);
        for (const int junction : {first - 1, last + 1}) {
            std::vector<RoadExit>& exits = m_exits.emplace_back();
            if (junction >= 0 && junction < static_cast<int>(network.nodes.size())) {
                for (const int next : node_at(junction).next_roads) {
                    exits.push_back({first_end + next});
                }
            }
        }
    }
}

void RoadMap::findSharpExits() {
    for (int end = 0; end < endCount(); end++) {
        std::vector<RoadExit>& exits = m_exits[static_cast<std::size_t>(end)];
        std::erase_if(exits, [&](const RoadExit& exit) {
            return exit.end < 0 || exit.end >= endCount() || m_roads[static_cast<std::size_t>(exit.end / 2)].curve_count == 0;
        });
        if (m_roads[static_cast<std::size_t>(end / 2)].curve_count == 0) {
            exits.clear();
        }
        for (RoadExit& exit : exits) {
            // Whoever comes to an end drives the other way than somebody who begins there.
            const Vec2f coming = alongAt(placeAt(end), !isAgainst(end));
            exit.is_sharp = RR_vec2Dot(coming, alongAt(placeAt(exit.end), isAgainst(exit.end))) < 0;
        }
    }
}

void RoadMap::buildSquares() {
    constexpr float LEAST_SIZE = 128;  // metres
    constexpr float MOST_SQUARES = 256;  // each way
    if (m_curves.empty()) {
        return;
    }
    // A curve stays within its three points.
    const auto low_of = [](const Bezier2& s) { return Vec2f{std::min({s.a.x, s.b.x, s.c.x}), std::min({s.a.y, s.b.y, s.c.y})}; };
    const auto high_of = [](const Bezier2& s) { return Vec2f{std::max({s.a.x, s.b.x, s.c.x}), std::max({s.a.y, s.b.y, s.c.y})}; };
    Vec2f low = low_of(m_curves.front().shape);
    Vec2f high = high_of(m_curves.front().shape);
    for (const RoadCurve& curve : m_curves) {
        const Vec2f a = low_of(curve.shape), b = high_of(curve.shape);
        low = {std::min(low.x, a.x), std::min(low.y, a.y)};
        high = {std::max(high.x, b.x), std::max(high.y, b.y)};
    }
    m_corner = low;
    m_square_size = RR_maxF(LEAST_SIZE, RR_maxF(high.x - low.x, high.y - low.y) / MOST_SQUARES);
    const auto number_of = [&](float dist) { return static_cast<int>(dist / m_square_size); };
    m_columns = number_of(high.x - low.x) + 1;
    m_rows = number_of(high.y - low.y) + 1;
    m_squares.resize(static_cast<std::size_t>(m_columns) * static_cast<std::size_t>(m_rows));
    for (int i = 0; i < curveCount(); i++) {
        const Vec2f a = low_of(curve(i).shape), b = high_of(curve(i).shape);
        for (int y = number_of(a.y - low.y); y <= number_of(b.y - low.y); y++) {
            for (int x = number_of(a.x - low.x); x <= number_of(b.x - low.x); x++) {
                m_squares[static_cast<std::size_t>(squareAt(x, y))].curves.push_back(i);
            }
        }
    }
}

int RoadMap::nextCurve(int number, bool is_against) const {
    const Road& road = m_roads[static_cast<std::size_t>(curve(number).road)];
    const int next = number + (is_against ? -1 : 1);
    return next >= road.first_curve && next < road.first_curve + road.curve_count ? next : NO_CURVE;
}

MapPlace RoadMap::placeAt(int end) const {
    const Road& road = m_roads[static_cast<std::size_t>(end / 2)];
    return isAgainst(end) ? MapPlace{road.first_curve + road.curve_count - 1, 1} : MapPlace{road.first_curve, 0};
}

Vec2f RoadMap::alongAt(const MapPlace& place, bool is_against) const {
    const Vec2f along = RR_bezier2Tangent(curve(place.curve).shape, place.t);
    return is_against ? Vec2f{-along.x, -along.y} : along;
}

RoadSides RoadMap::sidesAt(const MapPlace& place, bool is_against) const {
    const RoadCurve& at = curve(place.curve);
    const auto between = [&](float RoadSides::*width) { return at.at_a.*width + (at.at_b.*width - at.at_a.*width) * place.t; };
    RoadSides sides = {between(&RoadSides::left), between(&RoadSides::right), between(&RoadSides::left_side), between(&RoadSides::right_side), between(&RoadSides::lane)};
    if (is_against) {
        std::swap(sides.left, sides.right);
        std::swap(sides.left_side, sides.right_side);
    }
    return sides;
}

// --- Finding a place ---

MapPlace RoadMap::nearestOn(int number, const Vec2f& pos, float& dist) const {
    constexpr int PARTS = 4;
    constexpr int REFINED = 4;
    const RoadCurve& at = curve(number);
    float best_t = 0;
    float best_sq = FAR_AWAY;
    for (int i = 0; i <= PARTS; i++) {
        const float t = static_cast<float>(i) / PARTS;
        const float dist_sq = RR_vec2DistanceSq(RR_bezier2Point(at.shape, t), pos);
        if (dist_sq < best_sq) {
            best_sq = dist_sq;
            best_t = t;
        }
    }
    for (int i = 0; i < REFINED; i++) {
        const Vec2f way = RR_vec2Sub(pos, RR_bezier2Point(at.shape, best_t));
        const float t = RR_clampF(best_t + RR_vec2Dot(way, RR_bezier2Tangent(at.shape, best_t)) / at.length, 0, 1);
        const float dist_sq = RR_vec2DistanceSq(RR_bezier2Point(at.shape, t), pos);
        if (!(dist_sq < best_sq)) {
            break;
        }
        best_sq = dist_sq;
        best_t = t;
    }
    dist = std::sqrt(best_sq);
    return {number, best_t};
}

MapPlace RoadMap::nearest(const Vec2f& pos, const Vec2f& along) const {
    constexpr float ACROSS_COST = 6;  // metres
    MapPlace best;
    float best_dist = FAR_AWAY;
    const auto look_at = [&](int x, int y) {
        if (x < 0 || y < 0 || x >= m_columns || y >= m_rows) {
            return;
        }
        for (const int number : m_squares[static_cast<std::size_t>(squareAt(x, y))].curves) {
            const Bezier2& shape = curve(number).shape;
            // The box around the curve is nearer than the curve, and quicker to look at.
            const float away_x = RR_outsideRange(pos.x, std::min({shape.a.x, shape.b.x, shape.c.x}), std::max({shape.a.x, shape.b.x, shape.c.x}));
            const float away_y = RR_outsideRange(pos.y, std::min({shape.a.y, shape.b.y, shape.c.y}), std::max({shape.a.y, shape.b.y, shape.c.y}));
            if (!(away_x * away_x + away_y * away_y < best_dist * best_dist)) {
                continue;
            }
            float dist = 0;
            const MapPlace place = nearestOn(number, pos, dist);
            if (along.x != 0 || along.y != 0) {
                dist += ACROSS_COST * (1 - std::fabs(RR_vec2Dot(along, alongAt(place, false))));
            }
            if (dist < best_dist) {
                best_dist = dist;
                best = place;
            }
        }
    };
    // Square after square around it, until none can be nearer. Outside of the map from its edge on.
    const auto square_of = [&](float dist, int count) { return static_cast<int>(RR_clampF(dist / m_square_size, 0, static_cast<float>(std::max(count - 1, 0)))); };
    if (!std::isfinite(pos.x) || !std::isfinite(pos.y)) {
        return best;
    }
    const int middle_x = square_of(pos.x - m_corner.x, m_columns);
    const int middle_y = square_of(pos.y - m_corner.y, m_rows);
    for (int ring = 0; ring < std::max(m_columns, m_rows) && static_cast<float>(ring - 1) * m_square_size < best_dist; ring++) {
        for (int x = middle_x - ring; x <= middle_x + ring; x++) {
            const bool is_side = std::abs(x - middle_x) == ring;
            for (int y = middle_y - ring; y <= middle_y + ring; y += is_side || ring == 0 ? 1 : 2 * ring) {
                look_at(x, y);
            }
        }
    }
    return best;
}

MapPlace RoadMap::follow(const MapPlace& last, const Vec2f& pos) const {
    constexpr float WORTH_IT = 0.3f;  // metres nearer: where roads part they lie one on the other
    float best_dist = 0;
    MapPlace best = nearestOn(last.curve, pos, best_dist);
    const auto look_at = [&](int number) {
        float dist = 0;
        const MapPlace place = nearestOn(number, pos, dist);
        if (dist + WORTH_IT < best_dist) {
            best_dist = dist;
            best = place;
        }
    };
    const RoadSides sides = sidesAt(best, false);
    const bool is_in_middle = best.t > 0 && best.t < 1;
    if (is_in_middle && best_dist < (sides.left + sides.right) * 0.25f) {
        return best;
    }
    // On to the next curve, or at a junction to another of its roads, also to one beside this one that begins at the same place.
    for (const bool is_against : {false, true}) {
        if (const int next = nextCurve(last.curve, is_against); next != NO_CURVE) {
            look_at(next);
            continue;
        }
        for (const RoadExit& exit : exits(endAhead(curve(last.curve).road, is_against))) {
            look_at(placeAt(exit.end).curve);
        }
    }
    return best;
}

// --- Finding a way ---

// Dijkstra's search, from road to road. A stop is an end through which one comes into a road.
RoadTrip RoadMap::findTrip(const MapPlace& from, bool is_against, const MapPlace& to) const {
    constexpr float TURN_COST = 80;  // metres that one would rather drive than turn round
    RoadTrip trip;
    if (from.curve == NO_CURVE || to.curve == NO_CURVE) {
        return trip;
    }
    const int goal_road = curve(to.curve).road;
    const float goal_dist = distOf(to);
    const int own_road = curve(from.curve).road;
    const float own_dist = distOf(from);

    constexpr int BEGIN = -1;
    struct Stop {
        float dist = FAR_AWAY;
        int before = BEGIN;       // the stop that one comes from
        bool is_turned = false;  // for which one turns round first, on the road before it
    };
    std::vector<Stop> stops(m_exits.size());
    using Entry = std::pair<float, int>;
    std::priority_queue<Entry, std::vector<Entry>, std::greater<>> next;
    const auto leave = [&](int end, float dist, int before, bool is_turned) {
        for (const RoadExit& exit : exits(end)) {
            Stop& stop = stops[static_cast<std::size_t>(exit.end)];
            if (!exit.is_sharp && dist < stop.dist) {
                stop = {dist, before, is_turned};
                next.push({dist, exit.end});
            }
        }
    };

    int last = BEGIN;
    const auto arrive = [&](float dist, int stop, bool is_turned) {
        if (!trip.is_found || dist < trip.dist) {
            trip.is_found = true;
            trip.dist = dist;
            trip.turns_round = is_turned;
            last = stop;
        }
    };
    if (own_road == goal_road) {
        const float ahead = is_against ? own_dist - goal_dist : goal_dist - own_dist;
        arrive(ahead >= 0 ? ahead : TURN_COST - ahead, BEGIN, ahead < 0);
    }
    const float to_last = roadLength(own_road) - own_dist;
    leave(endAhead(own_road, false), to_last + (is_against ? TURN_COST : 0), BEGIN, is_against);
    leave(endAhead(own_road, true), own_dist + (is_against ? 0 : TURN_COST), BEGIN, !is_against);
    while (!next.empty()) {
        const auto [dist, end] = next.top();
        next.pop();
        if (trip.is_found && dist >= trip.dist) {
            break;
        }
        if (dist > stops[static_cast<std::size_t>(end)].dist) {
            continue;
        }
        const int road = end / 2;
        const float length = roadLength(road);
        if (road == goal_road) {
            arrive(dist + (isAgainst(end) ? length - goal_dist : goal_dist), end, false);
        }
        leave(end ^ 1, dist + length, end, false);
        leave(end, dist + TURN_COST, end, true);
    }

    // Back from the last stop, for the first few.
    std::vector<int> way;
    for (int end = last; end != BEGIN; end = stops[static_cast<std::size_t>(end)].before) {
        way.push_back(end);
    }
    std::ranges::reverse(way);
    if (!way.empty()) {
        trip.turns_round = stops[static_cast<std::size_t>(way.front())].is_turned;
    }
    for (std::size_t i = 0; i < std::min(way.size(), trip.ends.size()); i++) {
        if (i > 0 && stops[static_cast<std::size_t>(way[i])].is_turned) {
            break;
        }
        trip.ends[i] = way[i];
    }
    return trip;
}
