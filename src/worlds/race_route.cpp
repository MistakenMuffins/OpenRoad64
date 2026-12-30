#include "race_route.hpp"

#include <algorithm>
#include <cmath>
#include <functional>
#include <limits>
#include <queue>
#include <span>
#include <utility>

#include "game/core/angles.hpp"
#include "game/core/float_mode.hpp"
#include "game/race/roads.hpp"
#include "road_maker.hpp"

namespace {

constexpr float NEVER = std::numeric_limits<float>::infinity();

// A curve and the way it is ridden on: 2 * its number, and 1 more against it.
using Ride = int;

struct Stop {
    Ride ride = 0;
    float t = 0;     // from where one comes onto the curve
    float cost = 0;  // metres that it lies beside the point
};

// One of the ways to ride from the first point to here.
struct Arrival {
    float cost = NEVER;
    std::size_t before = 0;     // which of the stops of the point before
    std::vector<Ride> between;  // from that stop's curve to this one's, both with
};

class RouteFinder {
public:
    explicit RouteFinder(const RoadNetwork& roads) : m_roads(roads) {
        for (std::size_t road = 0; road * 2 + 1 < roads.ends.size(); road++) {
            m_first_curve.push_back(static_cast<int>(m_curves.size()));
            for (int node = roads.ends[road * 2]; node + 2 <= roads.ends[road * 2 + 1]; node += 2) {
                const Bezier2 curve = {posOf(node), posOf(node + 2), posOf(node + 1)};
                m_curves.push_back({curve, RR_bezier2LengthRough(curve), static_cast<int>(road), node});
            }
        }
        m_first_curve.push_back(static_cast<int>(m_curves.size()));
        for (Ride ride = 0; ride < static_cast<int>(m_curves.size()) * 2; ride++) {
            m_next.push_back(findNext(ride));
        }
    }

    // The curves near a place, in both directions. Where roads cross there are several, and the shortest way decides.
    std::vector<Stop> stopsNear(const Vec3f& point) const {
        constexpr float FARTHEST = 40, MORE = 8;  // metres; those so much farther than the nearest one count too
        constexpr float BESIDE = 3;               // so many metres of the way each metre beside the point is worth
        const Vec2f place = {point.x, point.y};
        std::vector<std::pair<float, int>> near;
        float least = FARTHEST;
        for (std::size_t i = 0; i < m_curves.size(); i++) {
            if (const float away = RR_bezier2DistanceRough(m_curves[i].shape, place); away < least + MORE) {
                near.emplace_back(away, static_cast<int>(i));
                least = std::min(least, away);
            }
        }
        std::vector<Stop> stops;
        for (const auto& [away, curve] : near) {
            if (away < least + MORE && least < FARTHEST) {
                const float t = nearestOn(m_curves[static_cast<std::size_t>(curve)].shape, place);
                stops.push_back({curve * 2, t, away * BESIDE});
                stops.push_back({curve * 2 + 1, 1 - t, away * BESIDE});
            }
        }
        return stops;
    }

    // How one gets to each of `to`, from any of `from`, to which one got at these costs.
    std::vector<Arrival> ride(const std::vector<Stop>& from, const std::vector<float>& costs, const std::vector<Stop>& to) const {
        std::vector<float> least(m_next.size(), NEVER);  // to the beginning of each curve
        std::vector<Ride> came_from(m_next.size(), -1);
        std::vector<std::size_t> began(m_next.size(), 0);
        using Entry = std::pair<float, Ride>;
        std::priority_queue<Entry, std::vector<Entry>, std::greater<>> waiting;
        const auto offer = [&](Ride ride, float cost, Ride before, std::size_t start) {
            const auto i = static_cast<std::size_t>(ride);
            if (cost < least[i]) {
                least[i] = cost;
                came_from[i] = before;
                began[i] = start;
                waiting.emplace(cost, ride);
            }
        };
        for (std::size_t i = 0; i < from.size(); i++) {
            if (costs[i] < NEVER) {
                for (const Ride next : m_next[static_cast<std::size_t>(from[i].ride)]) {
                    offer(next, costs[i] + (1 - from[i].t) * lengthOf(from[i].ride), -1, i);
                }
            }
        }
        while (!waiting.empty()) {
            const auto [cost, ride] = waiting.top();
            waiting.pop();
            const auto number = static_cast<std::size_t>(ride);
            if (cost > least[number]) {
                continue;
            }
            for (const Ride next : m_next[number]) {
                offer(next, cost + lengthOf(ride), ride, began[number]);
            }
        }
        std::vector<Arrival> arrivals;
        for (const Stop& stop : to) {
            Arrival& arrival = arrivals.emplace_back();
            const auto number = static_cast<std::size_t>(stop.ride);
            if (least[number] < NEVER) {
                arrival.cost = least[number] + stop.t * lengthOf(stop.ride) + stop.cost;
                arrival.before = began[number];
                for (Ride ride = stop.ride; ride >= 0; ride = came_from[static_cast<std::size_t>(ride)]) {
                    arrival.between.push_back(ride);
                }
                arrival.between.push_back(from[arrival.before].ride);
                std::ranges::reverse(arrival.between);
            }
            for (std::size_t i = 0; i < from.size(); i++) {  // farther along the same curve
                const float cost = costs[i] + (stop.t - from[i].t) * lengthOf(stop.ride) + stop.cost;
                if (from[i].ride == stop.ride && stop.t > from[i].t && cost < arrival.cost) {
                    arrival = {cost, i, {stop.ride}};
                }
            }
        }
        return arrivals;
    }

    float lengthOf(Ride ride) const { return m_curves[static_cast<std::size_t>(ride / 2)].length; }
    // From which one rides on, as the race's own walk has it.
    int nodeOf(Ride ride) const { return m_curves[static_cast<std::size_t>(ride / 2)].node + (ride % 2 != 0 ? 2 : 0); }
    int roadOf(Ride ride) const { return m_curves[static_cast<std::size_t>(ride / 2)].road; }
    Bezier2 curveOf(Ride ride) const {
        const Bezier2& shape = m_curves[static_cast<std::size_t>(ride / 2)].shape;
        return ride % 2 == 0 ? shape : Bezier2{shape.b, shape.a, shape.c};
    }
    // The end by which one comes onto its road, if this is the first curve there.
    std::optional<int> endBefore(Ride ride) const {
        const int road = roadOf(ride);
        const bool is_against = ride % 2 != 0;
        const int first = is_against ? m_first_curve[static_cast<std::size_t>(road) + 1] - 1 : m_first_curve[static_cast<std::size_t>(road)];
        return ride / 2 == first ? std::optional(road * 2 + (is_against ? 1 : 0)) : std::nullopt;
    }
    const std::vector<Ride>& nextOf(Ride ride) const { return m_next[static_cast<std::size_t>(ride)]; }

private:
    struct Curve {
        Bezier2 shape;
        float length;
        int road;
        int node;  // the first of its three
    };

    Vec2f posOf(int node) const { return {m_roads.nodes[static_cast<std::size_t>(node)].x, m_roads.nodes[static_cast<std::size_t>(node)].y}; }

    // Nobody goes back by more than a right angle at a junction.
    std::vector<Ride> findNext(Ride ride) const {
        const bool is_against = ride % 2 != 0;
        const int curve = ride / 2, road = roadOf(ride);
        const int last = is_against ? m_first_curve[static_cast<std::size_t>(road)] : m_first_curve[static_cast<std::size_t>(road) + 1] - 1;
        if (curve != last) {
            return {ride + (is_against ? -2 : 2)};
        }
        std::vector<Ride> all;
        const int end = road * 2 + (is_against ? 0 : 1);
        const int junction = m_roads.ends[static_cast<std::size_t>(end)] + (is_against ? -1 : 1);
        const Vec2f way = RR_bezier2Tangent(curveOf(ride), 1);
        for (const int next : m_roads.nodes[static_cast<std::size_t>(junction)].next_roads) {
            if (next < 0 || next >= static_cast<int>(m_roads.ends.size()) || next == end) {
                continue;
            }
            const auto other = static_cast<std::size_t>(next / 2);
            if (m_first_curve[other] == m_first_curve[other + 1]) {
                continue;
            }
            const Ride first = next % 2 == 0 ? m_first_curve[other] * 2 : (m_first_curve[other + 1] - 1) * 2 + 1;
            if (RR_vec2Dot(way, RR_bezier2Tangent(curveOf(first), 0)) >= 0) {
                all.push_back(first);
            }
        }
        return all;
    }

    static float nearestOn(const Bezier2& curve, const Vec2f& place) {
        constexpr int PARTS = 32;
        float best = 0, least = NEVER;
        Vec2f from = curve.a;
        for (int i = 0; i < PARTS; i++) {
            const Vec2f to = RR_bezier2Point(curve, static_cast<float>(i + 1) / PARTS);
            const Vec2f way = RR_vec2Sub(to, from);
            const float length = RR_vec2Dot(way, way);
            const float part = length > 0 ? std::clamp(RR_vec2Dot(RR_vec2Sub(place, from), way) / length, 0.0f, 1.0f) : 0;
            const float away = RR_vec2Distance(place, {from.x + way.x * part, from.y + way.y * part});
            if (away < least) {
                least = away;
                best = (static_cast<float>(i) + part) / PARTS;
            }
            from = to;
        }
        return best;
    }

    const RoadNetwork& m_roads;
    std::vector<Curve> m_curves;
    std::vector<int> m_first_curve;  // by road, and one more
    std::vector<std::vector<Ride>> m_next;
};

struct Way {
    std::vector<Ride> rides;
    float from = 0, to = 0;  // t on the first curve and on the last one
    float cost = NEVER;
};

struct Search {
    Way best;
    std::size_t reached = 0;  // how many of the points
};

// The best way through all points. If it is to come back, `only` is the one of the first point's stops where it begins and ends.
Search wayThrough(const RouteFinder& finder, const std::vector<std::vector<Stop>>& stops, std::optional<std::size_t> only) {
    std::vector<std::vector<Arrival>> legs;
    std::vector<float> costs;
    for (std::size_t i = 0; i < stops.front().size(); i++) {
        costs.push_back(!only || *only == i ? stops.front()[i].cost : NEVER);
    }
    Search search;
    search.reached = stops.front().empty() ? 0 : 1;
    const std::vector<Stop> back = only ? std::vector{stops.front()[*only]} : std::vector<Stop>();
    const std::vector<Stop>* before = &stops.front();
    for (std::size_t i = 1; i < stops.size() + (only ? 1 : 0); i++) {
        const std::vector<Stop>& to = i < stops.size() ? stops[i] : back;
        legs.push_back(finder.ride(*before, costs, to));
        costs.clear();
        std::ranges::transform(legs.back(), std::back_inserter(costs), &Arrival::cost);
        if (std::ranges::none_of(costs, [](float cost) { return cost < NEVER; })) {
            legs.pop_back();
            break;
        }
        search.reached = i + 1;
        before = &to;
    }
    if (legs.empty()) {
        return search;
    }
    const std::vector<Arrival>& last = legs.back();
    std::size_t at = static_cast<std::size_t>(std::ranges::min_element(last, {}, &Arrival::cost) - last.begin());
    search.best.cost = last[at].cost;
    search.best.to = (*before)[at].t;
    for (auto leg = legs.rbegin(); leg != legs.rend(); ++leg) {
        const Arrival& arrival = (*leg)[at];
        std::vector<Ride>& rides = search.best.rides;
        const auto end = rides.empty() ? arrival.between.end() : arrival.between.end() - 1;  // two legs share that curve
        rides.insert(rides.begin(), arrival.between.begin(), end);
        at = arrival.before;
    }
    search.best.from = stops.front()[at].t;
    return search;
}

Search bestWay(const RouteFinder& finder, const WorldRace& race) {
    std::vector<std::vector<Stop>> stops;
    for (const Vec3f& point : race.points) {
        stops.push_back(finder.stopsNear(point));
    }
    if (!race.is_circuit) {
        return wayThrough(finder, stops, std::nullopt);
    }
    // One begins where one comes back to, so each beginning is a search of its own. The nearest few are enough.
    constexpr std::size_t MOST = 8;
    std::vector<std::size_t> starts;
    for (std::size_t i = 0; i < stops.front().size(); i++) {
        starts.push_back(i);
    }
    std::ranges::stable_sort(starts, {}, [&](std::size_t i) { return stops.front()[i].cost; });
    starts.resize(std::min(starts.size(), MOST));
    Search best;
    for (const std::size_t start : starts) {
        Search search = wayThrough(finder, stops, start);
        if (search.reached > best.reached || (search.reached == best.reached && search.best.cost < best.best.cost)) {
            best = std::move(search);
        }
    }
    return best;
}

float lengthOf(const RouteFinder& finder, const Way& way) {
    float length = 0;
    for (std::size_t i = 0; i < way.rides.size(); i++) {
        const float from = i == 0 ? way.from : 0, to = i + 1 == way.rides.size() ? way.to : 1;
        length += (to - from) * finder.lengthOf(way.rides[i]);
    }
    return length;
}

// Moves the start or the finish along the way, but not off its curve.
float movedOn(const RouteFinder& finder, Ride ride, float t, float metres) { return std::clamp(t + metres / std::max(finder.lengthOf(ride), 1.0f), 0.02f, 0.98f); }

TrackPlace placeOn(const RouteFinder& finder, Ride ride, float t) {
    const Bezier2 curve = finder.curveOf(ride);
    const Vec2f place = RR_bezier2Point(curve, t), way = RR_bezier2Tangent(curve, t);
    return {place.x, place.y, RR_angleWrap(RR_atan2Fast(way.y, way.x))};
}

// Whether the race goes exactly there: it finds its curves only from the places of start and finish, and takes the roads in turn.
bool isRidden(const RouteFinder& finder, const RoadNetwork& roads, const Track& track, const Way& way, bool is_circuit) {
    const RoadWalk walk = {roads, track};
    NetworkPlace place;
    place.node = RR_roadNodeNearest(roads, track.start, place.dir);
    place.road = RR_roadOfNode(roads, place.node);
    int dir = 1;
    const int first = place.node, last = RR_roadNodeNearest(roads, track.finish, dir);
    if (first != finder.nodeOf(way.rides.front()) || last != finder.nodeOf(way.rides.back())) {
        return false;
    }
    for (std::size_t i = 1; i < way.rides.size(); i++) {
        const NetworkPlace next = RR_roadNodeNext(walk, place);
        if (next.node != finder.nodeOf(way.rides[i])) {
            return false;
        }
        if (i + 1 < way.rides.size() && (next.node == first || next.node == last)) {
            return false;
        }
        place = next;
    }
    // Something has to come behind it.
    return is_circuit ? place.node == first : place.node != first && !finder.nextOf(way.rides.back()).empty();
}

// A road that just stops needs room behind the start for the riders, and behind the finish to brake.
void keepFromEnds(const RouteFinder& finder, Way& way, std::span<const Vec2f> free_ends) {
    constexpr float ROOM = 60, STEP = 5;  // metres
    const auto isNearEnd = [&](Ride ride, float t) {
        const Vec2f place = RR_bezier2Point(finder.curveOf(ride), t);
        return std::ranges::any_of(free_ends, [&](const Vec2f& end) { return RR_vec2Distance(end, place) < ROOM; });
    };
    while (way.rides.size() > 2 && isNearEnd(way.rides.front(), way.from)) {
        way.from += STEP / std::max(finder.lengthOf(way.rides.front()), STEP);
        if (way.from >= 1) {
            way.rides.erase(way.rides.begin());
            way.from = 0;
        }
    }
    while (way.rides.size() > 2 && isNearEnd(way.rides.back(), way.to)) {
        way.to -= STEP / std::max(finder.lengthOf(way.rides.back()), STEP);
        if (way.to <= 0) {
            way.rides.pop_back();
            way.to = 1;
        }
    }
}

RaceRoute routeOn(const RoadNetwork& roads, const WorldRace& race, const JoinedRoads* joined, bool& takes_added) {
    RaceRoute route;
    takes_added = false;
    if (race.points.size() < 2 && !(race.is_circuit && !race.points.empty())) {
        route.problem = RouteProblem::TOO_FEW_POINTS;
        return route;
    }
    const RouteFinder finder(roads);
    const Search search = bestWay(finder, race);
    Way way = search.best;
    if (joined != nullptr && !race.is_circuit) {
        keepFromEnds(finder, way, joined->free_ends);
    }
    for (std::size_t i = 0; i < way.rides.size(); i++) {
        takes_added = takes_added || (joined != nullptr && joined->is_added[static_cast<std::size_t>(finder.roadOf(way.rides[i]))]);
        route.way.push_back(finder.curveOf(way.rides[i]));
    }
    route.length = lengthOf(finder, way);
    if (search.reached < race.points.size() + (race.is_circuit ? 1 : 0)) {
        route.problem = RouteProblem::NO_WAY;
        route.point = search.reached % race.points.size();
        return route;
    }
    if (way.rides.size() < 2 || route.length < SHORTEST_RACE) {
        route.problem = RouteProblem::TOO_SHORT;
        return route;
    }
    Track track;
    track.title = race.name;
    const auto addEnds = [&] {
        for (std::size_t i = 1; i < way.rides.size(); i++) {
            if (const std::optional<int> end = finder.endBefore(way.rides[i])) {
                track.road_ends.push_back(*end);
            }
        }
    };
    addEnds();
    if (race.is_circuit) {
        addEnds();  // the race also looks a little beyond the end of the first lap
    }
    // Where roads lie over each other, a little farther on may be nearer to the right one.
    const auto rough = way;
    for (const float metres : {0.0f, 10.0f, -10.0f, 20.0f, -20.0f, 40.0f, -40.0f}) {
        way.from = movedOn(finder, way.rides.front(), rough.from, metres);
        for (const float other : {0.0f, 10.0f, -10.0f, 20.0f, -20.0f, 40.0f, -40.0f}) {
            way.to = race.is_circuit ? way.from : movedOn(finder, way.rides.back(), rough.to, other);
            track.start = placeOn(finder, way.rides.front(), way.from);
            track.finish = placeOn(finder, way.rides.back(), way.to);
            if (isRidden(finder, roads, track, way, race.is_circuit)) {
                route.track = std::move(track);
                return route;
            }
        }
    }
    route.problem = RouteProblem::CROSSES_ITSELF;
    return route;
}

}  // namespace

RaceRoute findRoute(const RoadNetwork& game, const JoinedRoads& joined, const WorldRace& race) {
    const ConsoleFloats float_mode;
    bool takes_added = false;
    if (joined.network) {
        RaceRoute route = routeOn(*joined.network, race, &joined, takes_added);
        if (takes_added || route.problem == RouteProblem::NO_WAY) {
            if (route.track) {
                route.track->own_roads = joined.network;
            }
            return route;
        }
    }
    return routeOn(game, race, nullptr, takes_added);
}
