// The way of a race that somebody has made by clicking points along the roads: the shortest one from each point to the next, for a rider
// who never turns round. It is worked out only from the roads and the points, and is the same on every PC.
#pragma once

#include <optional>

#include "assets/track.hpp"
#include "joined_roads.hpp"
#include "world_file.hpp"

enum class RouteProblem : std::uint8_t {
    NONE,
    TOO_FEW_POINTS,
    NO_WAY,          // no road leads from the point before `point` to it, or that one isn't on a road
    TOO_SHORT,       // see SHORTEST_RACE
    CROSSES_ITSELF,  // it comes by its start or its finish once more, or stops where a road ends
};

struct RaceRoute {
    std::optional<Track> track;  // nothing if there is a problem
    RouteProblem problem = RouteProblem::NONE;
    std::size_t point = 0;
    float length = 0;            // metres, of a circuit one lap
    std::vector<Bezier2> way;    // as far as there is one, to be shown
};

// `joined`: with the drawn roads. If the way only takes the game's roads, the track is on the game's own network.
RaceRoute findRoute(const RoadNetwork& game, const JoinedRoads& joined, const WorldRace& race);
