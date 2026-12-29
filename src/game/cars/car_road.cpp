#include "game/cars/car_road.hpp"

#include <algorithm>
#include <cmath>

#include "game/core/numbers.hpp"

namespace {

// How many metres the curve goes on there for each 1 of t.
float metresPerT(const Bezier2& curve, float t) {
    const Vec2f from_a = RR_vec2Sub(curve.c, curve.a);
    const Vec2f to_b = RR_vec2Sub(curve.b, curve.c);
    return RR_maxF(2 * RR_vec2Length({from_a.x + (to_b.x - from_a.x) * t, from_a.y + (to_b.y - from_a.y) * t}), 1);
}

}  // namespace

CarRoad::CarRoad(const CarSelf& self, float metres) {
    constexpr float NEAR_JUNCTION = 12;  // metres
    constexpr float LONGEST_LINK = 60;
    const RoadMap& roads = self.roads;
    MapPlace place = self.place();
    bool is_against = self.way.is_against;
    std::size_t next = 0;
    const auto add_spot = [&] {
        CarSpot& spot = m_spots[m_count];
        const RoadSides sides = roads.sidesAt(place, is_against);
        const RoadCurve& curve = roads.curve(place.curve);
        const float gone = roads.distOf(place);
        const float left = roads.roadLength(curve.road) - gone;
        // The original's junctions are made of short roads of one curve each: all of such a road counts. A longer one is only a road between two.
        const bool is_link = curve.length < LONGEST_LINK && curve.length >= roads.roadLength(curve.road) * 0.99f;
        const bool begins = !roads.exits(RoadMap::endAhead(curve.road, true)).empty() && (is_link || gone < NEAR_JUNCTION);
        const bool ends = !roads.exits(RoadMap::endAhead(curve.road, false)).empty() && (is_link || left < NEAR_JUNCTION);
        spot.middle = roads.middleAt(place);
        spot.along = roads.alongAt(place, is_against);
        spot.left = sides.left;
        spot.right = sides.right;
        spot.left_side = sides.left_side;
        spot.right_side = sides.right_side;
        spot.lane = sides.lane;
        spot.is_junction = begins || ends;
        const float gap = m_count > 0 ? RR_vec2Distance(spot.middle, m_spots[m_count - 1].middle) : 0;
        spot.dist = m_count > 0 ? m_spots[m_count - 1].dist + gap : 0;
        m_widest_gap = RR_maxF(m_widest_gap, gap);
        m_count++;
    };
    float dist = 0;
    const auto add_piece = [&] {
        if (m_piece_count < m_pieces.size()) {
            m_pieces[m_piece_count++] = {place.curve, is_against, place.t, dist};
        }
    };
    add_spot();
    add_piece();
    while (m_count < m_spots.size() && length() < metres) {
        // On by one space, over the ends of curves and roads. A curve is never so short that this takes long, but a mod's may be.
        float missing = SPACE;
        for (std::size_t i = 0; i < m_spots.size() && missing > 0; i++) {
            const float per_t = metresPerT(roads.curve(place.curve).shape, place.t);
            const float left = (is_against ? place.t : 1 - place.t) * per_t;
            if (left > missing) {
                place.t = RR_clampF(place.t + (is_against ? -missing : missing) / per_t, 0, 1);
                dist += missing;
                missing = 0;
                break;
            }
            missing -= left;
            dist += left;
            place.t = is_against ? 0.0f : 1.0f;
            if (const int after = roads.nextCurve(place.curve, is_against); after != NO_CURVE) {
                place = {after, is_against ? 1.0f : 0.0f};
                add_piece();
            } else if (next < self.way.next_ends.size() && self.way.next_ends[next] != NO_END) {
                const int end = self.way.next_ends[next++];
                place = roads.placeAt(end);
                is_against = RoadMap::isAgainst(end);
                add_piece();
            } else {
                m_has_end = roads.exits(RoadMap::endAhead(roads.curve(place.curve).road, is_against)).empty();
                break;
            }
        }
        add_spot();
        if (missing > 0) {
            break;
        }
    }
}

CarRoad::CarRoad(const Vec2f& from, const Vec2f& to, float metres) {
    constexpr float WIDTH = 7;  // to each side, for driving round something
    Vec2f along = RR_vec2Sub(to, from);
    const float length = RR_minF(RR_vec2Normalize(along), metres);
    for (m_count = 0; m_count < m_spots.size() && (m_count == 0 || static_cast<float>(m_count - 1) * SPACE < length); m_count++) {
        CarSpot& spot = m_spots[m_count];
        spot.dist = static_cast<float>(m_count) * SPACE;
        spot.middle = {from.x + along.x * spot.dist, from.y + along.y * spot.dist};
        spot.along = along;
        spot.left = spot.right = WIDTH;
    }
    m_widest_gap = SPACE;
}

CarSpot CarRoad::spotAt(float dist) const {
    std::size_t after = 0;
    while (after + 1 < m_count && m_spots[after].dist < dist) {
        after++;
    }
    const std::size_t before = after > 0 ? after - 1 : 0;
    const CarSpot& a = m_spots[before];
    const CarSpot& b = m_spots[after];
    const float gap = b.dist - a.dist;
    const float part = gap > 0 ? RR_clampF((dist - a.dist) / gap, 0, 1) : 0;
    const auto between = [&](float from, float to) { return from + (to - from) * part; };
    CarSpot spot = part < 0.5f ? a : b;
    spot.dist = between(a.dist, b.dist);
    spot.middle = {between(a.middle.x, b.middle.x), between(a.middle.y, b.middle.y)};
    spot.along = {between(a.along.x, b.along.x), between(a.along.y, b.along.y)};
    spot.lane = between(a.lane, b.lane);
    RR_vec2Normalize(spot.along);
    return spot;
}

const CarSpot& CarRoad::nearestTo(const Vec2f& pos) const {
    // So many spots on from one that is far away, none can be nearer than the best one yet.
    const float gap = m_widest_gap * 1.01f + 0.01f;
    std::size_t best = 0;
    float best_dist = RR_vec2Distance(m_spots[0].middle, pos);
    float dist = best_dist;
    for (std::size_t i = 1; i < m_count;) {
        dist = RR_vec2Distance(m_spots[i].middle, pos);
        if (dist < best_dist) {
            best = i;
            best_dist = dist;
        }
        const float skipped = (dist - best_dist) / gap;
        i += skipped > 1 ? static_cast<std::size_t>(RR_minF(skipped, static_cast<float>(m_spots.size()))) : 1;
    }
    return m_spots[best];
}
