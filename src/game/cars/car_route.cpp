#include "game/cars/car_route.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <vector>

#include "game/core/numbers.hpp"
#include "game/race/rules.hpp"
#include "game/riders/way.hpp"

namespace {

constexpr float FAR_FROM_ROAD = 30;  // metres: there another road may have come nearer
constexpr float SEARCH_SECONDS = 1;

// --- The race's road ---

// A race's path has the points of the roads that it goes along, but not their numbers.
bool isSamePoint(const Vec2f& a, const Vec2f& b) { return RR_vec2DistanceSq(a, b) < 4; }

// The two ends of a curve, in the order in which one comes to them.
struct CurveEnds {
    Vec2f from, to;
};
CurveEnds endsOf(const RoadMap& roads, int curve, bool is_against) {
    const Bezier2& shape = roads.curve(curve).shape;
    return is_against ? CurveEnds{shape.b, shape.a} : CurveEnds{shape.a, shape.b};
}

// Whether the race goes from the one curve over a junction to the other, or comes that way. How many nodes of the path it is from
// the car's place there, or -1.
int raceGoesOver(const TrackPath& path, int own_node, const CurveEnds& before, const CurveEnds& after) {
    int best = -1;
    for (int node = 0; node + 4 < path.nodeCount(); node += 2) {
        const Vec2f& first = path.nodes[static_cast<std::size_t>(node)].pos;
        const Vec2f& last = path.nodes[static_cast<std::size_t>(node + 4)].pos;
        if ((isSamePoint(first, before.from) && isSamePoint(last, after.to)) || (isSamePoint(first, after.to) && isSamePoint(last, before.from))) {
            const int away = std::abs(node - own_node);
            best = best < 0 || away < best ? away : best;
        }
    }
    return best;
}

// --- At a junction ---

struct Junction {
    int end = NO_END;                    // that the car comes to
    int curve = NO_CURVE;                // the last one before it
    std::vector<int> ways;               // the ends that it can go on with
};
Junction junctionAt(const RoadMap& roads, int end) {
    Junction junction = {.end = end, .curve = roads.placeAt(end).curve, .ways = {}};
    for (const RoadExit& exit : roads.exits(end)) {
        if (!exit.is_sharp) {
            junction.ways.push_back(exit.end);
        }
    }
    return junction;
}

// Fills up its next roads, as `choose` picks one of several at each junction.
template <typename Choose>
void fillWay(CarSelf& self, const Choose& choose) {
    const RoadMap& roads = self.roads;
    int end = RoadMap::endAhead(roads.curve(self.way.curve).road, self.way.is_against);
    for (int& next : self.way.next_ends) {
        if (next == NO_END) {
            const Junction junction = junctionAt(roads, end);
            if (junction.ways.empty()) {
                return;
            }
            next = junction.ways.size() == 1 ? junction.ways.front() : choose(junction);
        }
        end = next ^ 1;
    }
}

// The one that the race takes, if it comes through there.
int raceWay(const CarSelf& self, const Junction& junction) {
    int best = NO_END;
    int best_away = 0;
    for (const int way : junction.ways) {
        const CurveEnds before = endsOf(self.roads, junction.curve, !RoadMap::isAgainst(junction.end));
        const CurveEnds after = endsOf(self.roads, self.roads.placeAt(way).curve, RoadMap::isAgainst(way));
        const int away = raceGoesOver(self.ride.path, self.car.node, before, after);
        if (away >= 0 && (best == NO_END || away < best_away)) {
            best = way;
            best_away = away;
        }
    }
    return best;
}

int anyWay(const CarSelf& self, const Junction& junction) {
    if (const int way = modeRules(self.ride.world).roams ? NO_END : raceWay(self, junction); way != NO_END) {
        return way;
    }
    // Mixed up well, so that several cars don't all go the same way.
    std::uint32_t mixed = static_cast<std::uint32_t>(self.car.number) * 2654435761U + static_cast<std::uint32_t>(junction.end) * 40503U;
    mixed ^= mixed >> 15;
    mixed *= 2246822519U;
    mixed ^= mixed >> 13;
    return junction.ways[mixed % junction.ways.size()];
}

void forgetWay(CarWay& way) { way.next_ends = {NO_END, NO_END, NO_END}; }

void setPlace(CarWay& way, const MapPlace& place) {
    way.curve = place.curve;
    way.t = place.t;
}

// How far beside the road's edge it is, from its middle; below 0 on the road.
float besideRoad(const CarSelf& self, const MapPlace& place, bool is_against) {
    const Vec2f middle = self.roads.middleAt(place);
    const Vec2f along = self.roads.alongAt(place, is_against);
    const Vec2f to = RR_vec2Sub(self.pos(), middle);
    const float offset = to.x * along.y - to.y * along.x;
    const RoadSides sides = self.roads.sidesAt(place, is_against);
    const float past_end = std::fabs(RR_vec2Dot(to, along));  // only at the end of a road there is any
    return RR_maxF(RR_maxF(offset - sides.right - sides.right_side, -offset - sides.left - sides.left_side), past_end - 5);
}

// Another free car knows best which road it is on: where one parts, both are as near to it for a while. No place if the aim is
// somebody else, or if that car has left its road.
MapPlace ownPlaceOfAim(const CarSelf& self, const Vec2f& aim) {
    const Aim& orders = self.orders.aim;
    const Vehicle* const other = orders.kind == AimKind::VEHICLE ? self.ride.world.vehicles.find(orders.vehicle) : nullptr;
    if (other == nullptr || !other->is_free || other->state.way.curve < 0 || other->state.way.curve >= self.roads.curveCount()) {
        return {};
    }
    const MapPlace place = {other->state.way.curve, other->state.way.t};
    return RR_vec2Distance(self.roads.middleAt(place), aim) < FAR_FROM_ROAD && !other->orders.has_controls ? place : MapPlace();
}

}  // namespace

void followRoad(CarSelf& self) {
    const RoadMap& roads = self.roads;
    CarWay& way = self.way;
    const Vec2f pos = self.pos();
    const Vec2f front = self.front();
    const auto look_same_way = [&] { way.is_against = RR_vec2Dot(front, roads.alongAt(self.place(), false)) < 0; };
    if (way.curve == NO_CURVE) {
        setPlace(way, roads.nearest(pos, front));
        if (way.curve == NO_CURVE) {
            return;
        }
        look_same_way();
        forgetWay(way);
    }

    // On along the way that it has chosen, as long as that is where it is.
    float dist = 0;
    MapPlace place = roads.nearestOn(way.curve, pos, dist);
    int entered = NO_END;
    if (place.t == (way.is_against ? 0.0f : 1.0f)) {
        int next = roads.nextCurve(way.curve, way.is_against);
        if (next == NO_CURVE && way.next_ends[0] != NO_END) {
            entered = way.next_ends[0];
            next = roads.placeAt(entered).curve;
        }
        if (next != NO_CURVE) {
            constexpr float NO_WORSE = 0.5f;  // metres: the ends of two roads aren't at quite the same place
            float next_dist = 0;
            const MapPlace after = roads.nearestOn(next, pos, next_dist);
            if (next_dist < dist + NO_WORSE) {
                place = after;
                dist = next_dist;
            } else {
                entered = NO_END;
            }
        }
    }
    setPlace(way, place);
    if (entered != NO_END) {
        way.is_against = RoadMap::isAgainst(entered);
        std::ranges::rotate(way.next_ends, way.next_ends.begin() + 1);
        way.next_ends.back() = NO_END;
    } else if (besideRoad(self, place, way.is_against) > 0) {
        // Something has moved it, or it goes its own way.
        const int road = roads.curve(way.curve).road;
        setPlace(way, dist > FAR_FROM_ROAD && self.looksNow(SEARCH_SECONDS) ? roads.nearest(pos) : roads.follow(place, pos));
        if (roads.curve(way.curve).road != road) {
            look_same_way();
            forgetWay(way);
        }
    }

    // While it turns round it is clear where it wants to go; else it goes where it looks.
    constexpr float LOOKS_BACK = -0.3f;
    if (way.move == CarMove::NONE && RR_vec2Dot(front, roads.alongAt(self.place(), way.is_against)) < LOOKS_BACK) {
        way.is_against = !way.is_against;
        forgetWay(way);
    }
    if (besideRoad(self, self.place(), way.is_against) < 0) {
        way.road_curve = way.curve;
        way.road_t = way.t;
        way.road_height = self.car.body.pos_next.z;
    }
}

void followAim(CarSelf& self, const Vec2f& aim) {
    CarWay& way = self.way;
    MapPlace place = {way.aim_curve, way.aim_t};
    if (const MapPlace known = ownPlaceOfAim(self, aim); known.curve != NO_CURVE) {
        place = known;
    } else if (place.curve == NO_CURVE) {
        place = self.roads.nearest(aim);
    } else if (self.orders.aim.kind != AimKind::PLACE) {
        place = self.roads.follow(place, aim);
        if (self.looksNow(SEARCH_SECONDS) && RR_vec2Distance(self.roads.middleAt(place), aim) > FAR_FROM_ROAD) {
            place = self.roads.nearest(aim);
        }
    }
    way.aim_curve = place.curve;
    way.aim_t = place.t;
}

bool chooseWayTo(CarSelf& self, const MapPlace& goal) {
    constexpr float AGAIN_SECONDS = 2;
    CarWay& way = self.way;
    if (goal.curve == NO_CURVE || !self.hasRoad()) {
        way.has_no_way = true;
        return false;
    }
    const int goal_road = self.roads.curve(goal.curve).road;
    const bool is_on_it = goal_road == self.roads.curve(way.curve).road;
    if (!is_on_it && goal_road == way.aim_road && way.next_ends[0] != NO_END && !self.looksNow(AGAIN_SECONDS)) {
        chooseAnyWay(self);  // the last ones, as far as it sees
        return false;
    }
    if (way.has_no_way && goal_road == way.aim_road && !self.looksNow(AGAIN_SECONDS)) {
        return false;
    }
    const RoadTrip trip = self.roads.findTrip(self.place(), way.is_against, goal);
    way.aim_road = goal_road;
    way.has_no_way = !trip.is_found;
    if (trip.is_found && !trip.turns_round) {
        way.next_ends = trip.ends;
    }
    if (!trip.turns_round) {
        chooseAnyWay(self);
    }
    return trip.turns_round;
}

void chooseAnyWay(CarSelf& self) {
    fillWay(self, [&](const Junction& junction) { return anyWay(self, junction); });
}

void chooseWayFrom(CarSelf& self, const Vec2f& place) {
    fillWay(self, [&](const Junction& junction) {
        // The end of each road that is the farthest from there.
        int best = junction.ways.front();
        float best_dist = -1;
        for (const int way : junction.ways) {
            const float dist = RR_vec2Distance(self.roads.middleAt(self.roads.placeAt(way ^ 1)), place);
            if (dist > best_dist) {
                best = way;
                best_dist = dist;
            }
        }
        return best;
    });
}

bool isRaceRoad(const Ride& ride, const RoadMap& roads, int curve) {
    if (curve == NO_CURVE) {
        return false;
    }
    const CurveEnds ends = endsOf(roads, curve, false);
    const TrackPath& path = ride.path;
    for (int node = 0; node + 2 < path.nodeCount(); node += 2) {
        const Vec2f& first = path.nodes[static_cast<std::size_t>(node)].pos;
        const Vec2f& last = path.nodes[static_cast<std::size_t>(node + 2)].pos;
        if ((isSamePoint(first, ends.from) && isSamePoint(last, ends.to)) || (isSamePoint(first, ends.to) && isSamePoint(last, ends.from))) {
            return true;
        }
    }
    return false;
}

MapPlace raceRoadNear(const CarSelf& self) {
    const TrackPath& path = self.ride.path;
    if (path.nodes.empty()) {
        return {};
    }
    const auto road_at = [&](const WayPlace& place) { return self.roads.nearest(middleAt(path, place), RR_bezier2Tangent(path.nodeCurve(place.node), place.t)); };
    // At a junction another of its roads may be as near. Whoever drove there would never be on the race's: then the next one along the path.
    const WayPlace nearest = nearestPlace(path, self.pos());
    const MapPlace first = road_at(nearest);
    if (isRaceRoad(self.ride, self.roads, first.curve)) {
        return first;
    }
    for (int away = 2; away < path.nodeCount(); away += 2) {
        for (const int node : {nearest.node + away, nearest.node - away}) {
            if (node < 0 || node > path.lastCurve()) {
                continue;
            }
            const MapPlace place = road_at({node, 0.5f});
            if (isRaceRoad(self.ride, self.roads, place.curve)) {
                return place;
            }
        }
    }
    return first;
}
