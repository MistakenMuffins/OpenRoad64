// The kinds of road that the game has, with its own pictures: each reaches from one edge of the road to the other, with all
// lines. Only their names are here; the pictures come from the player's ROM.
#pragma once

#include "assets/asset_names.hpp"
#include "world_file.hpp"

struct RoadLookInfo {
    const char* name_key;  // for the editor
    TextureNumber picture;
    float width;           // as most of the game's roads of this kind
    float edge_line;       // the middle of its edge line, as a part of the picture from its left side; 0: it has none
    MiddleLine middle;
    bool is_automatic;     // chosen by width and lines
};
// Not of the automatic look. A painted road has no picture of the game's.
const RoadLookInfo& infoOf(RoadLook look);
// What the road looks like, also if it doesn't say so.
RoadLook lookOf(const WorldRoad& road);

constexpr float ROAD_PICTURE_LENGTH = 13.8f;   // metres of road that one of them shows
constexpr float PLAIN_PICTURE_WIDTH = 16;      // the same across, of the asphalt without lines
constexpr TextureNumber PLAIN_ASPHALT = TEXTURE_RD_INTERSECT_216, EDGE_LINES = TEXTURE_RD_INTERSECT_COUNTR_814;

// What a part of the ground is to a road: a piece with lanes, one without where roads meet, or neither.
struct GroundRoad {
    bool is_road = false;
    RoadLook look = RoadLook::AUTOMATIC;  // of one with lanes
};
GroundRoad groundRoadOf(const TextId& picture);
