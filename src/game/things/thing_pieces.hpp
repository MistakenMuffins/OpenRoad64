// The loose pieces of a bike's or another thing's model, such as its wheels: mods can hide them, and make objects of some alone.
// They are worked out in assets/model_pieces.hpp.
//
//     const std::vector<PlacedPiece> pieces = piecesOf(world, rider);   // where they are now
//     rider.hidden_pieces |= 1u << 2;
//     showOnly(world, *world.objects.find(id), 1u << 2);                 // and there it lies
#pragma once

#include <cstdint>
#include <vector>

#include "core/text_id.hpp"
#include "game/core/vec.hpp"

struct MovingObject;
struct Rider;
struct World;

constexpr int MOST_LOOSE_PIECES = 32;
using PieceMask = std::uint32_t;  // a bit for each
constexpr PieceMask ALL_PIECES = 0xffffffff;

struct ThingPiece {
    Vec3f lowest, highest;  // the corners of the box around it, in the model at rest
    bool is_wheel = false;

    Vec3f middle() const { return RR_vec3Lerp(lowest, highest, 0.5f); }
};

// Its number is its place in the list. None if nobody knows the pieces of this model: only those of the game's own are known.
struct PlacedPiece {
    Vec3f place;  // of its middle, in the world. As at rest: how far a wheel has gone into its springs doesn't count
    Vec3f size;   // along the thing's own axes: length, width and height, in metres
    bool is_wheel = false;
    bool is_hidden = false;
};
// Of the model of their bike, which may be that of another one. Empty if it is an odd one.
TextId bikeModelOf(const World& world, const Rider& rider);
std::vector<PlacedPiece> piecesOf(const World& world, const Rider& rider);  // of the bike
std::vector<PlacedPiece> piecesOf(const World& world, const MovingObject& object);

// Makes an object that is new consist of these alone. Its place is their middle from now on, and it is as large as they are.
void showOnly(const World& world, MovingObject& object, PieceMask pieces);
