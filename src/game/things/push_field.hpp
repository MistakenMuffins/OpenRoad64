// Places that push whoever and whatever is in them: the wind of a tornado, a blast, a jet of air. Nobody sees one. Only mods bring them.
// Plain data in the World, the same on every PC.
#pragma once

#include <cstddef>
#include <cstdint>
#include <vector>

#include "game/core/vec.hpp"
#include "game/object_id.hpp"

struct Ride;

// An upright cylinder. Speeds up what is in it by so many metres a second in each second.
struct PushField {
    std::uint32_t number = 0;  // no other one of the race has the same. 0: none
    Vec3f pos;                 // the middle of its floor, in metres; or from the foot of `object`, with which it moves
    ObjectId object = {};
    float radius = 1, height = 1;
    float pull = 0;    // to its middle line; below 0: away from it
    float lift = 0;    // up
    float around = 0;  // about its middle line, to the left; below 0: to the right
    Vec3f push;        // the same way everywhere
    bool fades = true;  // weaker towards its edge, and nothing there
    bool on_riders = true, on_vehicles = true, on_people = true, on_objects = true;
    std::uint32_t leave_step = 0;  // World::step when it is gone by itself; 0: never
};

struct PushFields {
    std::uint32_t last_number = 0;
    std::vector<PushField> all;  // the oldest first
};
constexpr std::size_t MOST_PUSH_FIELDS = 1000;  // at the same time, against scripts that forget to end them

// Its number. 0 if there are too many.
std::uint32_t addPushField(PushFields& fields, PushField field);
PushField* findPushField(PushFields& fields, std::uint32_t number);
void removePushField(PushFields& fields, std::uint32_t number);
// Every step, before everybody moves.
void pushAll(Ride& ride);

bool isWhole(const PushFields& fields);
