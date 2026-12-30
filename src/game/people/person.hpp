// Somebody on foot at the road, who stands, walks and is knocked over. Plain data in World. From Prop in the decomp's
// src/world/road.h; the functions are in people.hpp and spawn.hpp.
#pragma once

#include <cstdint>

#include "game/gestures.hpp"
#include "game/person_id.hpp"
#include "game/physics/body.hpp"
#include "game/physics/body_end.hpp"
#include "game/physics/ground.hpp"

// The numbers are the original's.
enum class PersonState : std::uint8_t { STANDING = 1, DOWN, WALKING, AIR };
constexpr int PERSON_STATE_COUNT = 4;  // from 1 on

enum class WalkKind : std::uint8_t { NONE, RUN, WALK };
constexpr int WALK_KIND_COUNT = 3;

struct Person {
    int number = 0;  // counts up with each one of the race
    int skin = 47;   // how they look: from FIRST_PERSON_SKIN on
    PersonState state = PersonState::STANDING;
    PersonState new_state = PersonState::STANDING;  // for the next step
    WalkKind walk_kind = WalkKind::NONE;
    float walk_timer = 0;   // seconds since they began to walk
    float stand_timer = 0;  // and to stand
    float state_time = 1;   // how long they do it
    float anim_time = 0;    // 0 to 1
    bool is_kept = false;    // stays however far away the players are, and doesn't count for the limit: see addPerson
    bool off_world = false;  // no ground under them; they are taken out of the race at once
    float health = 100;      // 0 once they have been knocked over, for good
    float height = 1.8f;
    Body body;
    BodyEnds<float> depth;  // how deep in the ground
    BodyEnds<GroundPoint> obj;
    Gesture gesture;  // the movement of a mod that they make. Only looks

    bool isUpright() const { return state == PersonState::STANDING || state == PersonState::WALKING; }
};

// The original's people have the skins from there on.
constexpr int FIRST_PERSON_SKIN = 47;
constexpr int PERSON_SKIN_COUNT = 21;
// The skins of the police, two men and three women. Only mods give them to people.
constexpr int FIRST_POLICE_OUTFIT = 28;
constexpr int POLICE_OUTFIT_COUNT = 5;

constexpr bool isPoliceOutfit(int skin) { return skin >= FIRST_POLICE_OUTFIT && skin < FIRST_POLICE_OUTFIT + POLICE_OUTFIT_COUNT; }
constexpr bool isWomanOutfit(int skin) { return isPoliceOutfit(skin) && skin >= FIRST_POLICE_OUTFIT + 2; }
constexpr bool isPersonSkin(int skin) { return (skin >= FIRST_PERSON_SKIN && skin < FIRST_PERSON_SKIN + PERSON_SKIN_COUNT) || isPoliceOutfit(skin); }
