// Things that riders wear and that hang on their bikes: hats, license plates, a bat on the back. They are only looks, and
// change nothing in the race; still all players see the same ones, so they are part of the World.
//
// The kinds are content, which mods add before a race. Who wears what is Rider::attachments.
#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

#include "core/text_id.hpp"
#include "game/core/vec.hpp"

constexpr std::size_t MAX_ATTACHMENTS = 16;  // that one rider has, those on his bike included

enum class AttachTo : std::uint8_t {
    RIDER,
    BIKE,  // and there it stays when he falls off
};

struct AttachmentKind {
    TextId model;  // a mod's own, or one of the game's
    AttachTo on = AttachTo::RIDER;
    std::string place;  // see assets/model_places.hpp
    // From there, along the place's own axes: x away from the wearer, y to the left of that, z up.
    Vec3f position = {};  // metres
    Vec3f turn = {};      // degrees about each axis: first x, then y, then z
    float scale = 1;
    bool for_everybody = false;  // everybody has it from the start
    int skin = -1;      // of a rider or somebody on foot: their clothes, as in RiderFigure. -1: none
    TextId animation = {};  // that it plays over and over, as MovingObject::animation
};

// A place that a mod adds to one model, or puts elsewhere.
struct PlaceChange {
    TextId model;
    std::string place;
    std::string from;  // the place that it is counted from
    Vec3f position = {}, turn = {};  // as above
};

struct Attachments {
    ContentList<AttachmentKind> kinds;
    std::vector<PlaceChange> places;  // in the order in which mods made them; later ones see what earlier ones did
};

struct Rider;
struct World;

// Whether he has it afterwards: false if he has MAX_ATTACHMENTS already.
bool attach(Rider& rider, const TextId& kind);
// Whether he had it.
bool detach(Rider& rider, const TextId& kind);
// Those that everybody has from the start.
void attachUsual(const World& world, Rider& rider);
