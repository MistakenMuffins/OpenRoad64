// The tracks: ways through the roads of the world, each with a start and a finish. Where the riders,
// the traffic and the money come from is a race's business and not here.
#pragma once

#include <memory>
#include <string>
#include <vector>

#include "rom_data.hpp"

struct RoadNetwork;  // world_map.hpp

struct TrackPlace {
    float x = 0, y = 0;  // in metres, as in WorldMap
    float heading = 0;   // in radians, counterclockwise from the x axis
};

struct Track {
    std::string title;  // as the menus show it
    // The ends of roads that it comes to, in the order in which they are ridden to, as numbers in
    // RoadNetwork::ends. At a junction the first of these that begins there is taken. The road of the
    // start isn't in it.
    std::vector<int> road_ends;
    // If the way comes past the start again before the finish, the track is a circuit.
    TrackPlace start;
    TrackPlace finish;
    // Of a road that a mod has drawn: it isn't joined to the original's. Null: WorldMap::roads.
    std::shared_ptr<const RoadNetwork> own_roads;
};

// Track number `number` in the ROM's list. Throws DamagedData.
Track convertTrack(RomBytes list, int number);
int countTracks(RomBytes list);
