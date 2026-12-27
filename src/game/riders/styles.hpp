// Who the computer's riders are and how they ride: tables that come from the player's ROM (src/assets/rider_tables.cpp)
// and that mods can change or add to. From the decomp's src/ai/racer.h; the values are in its racer_profiles.c,
// drive_styles.c, fight_styles.c, pace_styles.c and gang.c.
//
// A profile is a character: name, gang, bike and clothes, and one style of each kind.
#pragma once

#include <array>
#include <cstddef>
#include <optional>
#include <string>

#include "core/text_id.hpp"
#include "game/physics/tuning.hpp"
#include "game/riders/fight_style.hpp"
#include "game/race/gang.hpp"

// How somebody steers and brakes: "base:drive_level_1_1" to "base:drive_level_5_5", the best of each level first.
struct DriveStyle {
    float steer_stiffness = 500;   // how hard they steer back to where they want to be on the road
    float max_error = 10;          // metres beside it that they steer for at most
    float grip_bonus = 0;          // of the tires, above a player's: 0.05 is 5 %
    float slide_bonus = 0;         // the same for sliding tires
    float corner_grip = 1;         // share of the grip that they use in bends
    float brake_grip = 1;          // and for braking
    float front_slip_limit = 0.5f;  // share of the slip that a tire can take before they ease off
    float rear_slip_limit = 0.5f;
    float edge_margin = 1;         // metres that they stay away from the road's edges
    float dodge_stiffness = 4;     // times steer_stiffness when something is in the way
    float gap_stiffness = 3;       // and when they are in a gap between things
    int ignored_traffic = 30;      // one vehicle in this many isn't avoided
};

// How somebody keeps to the first player's pace: "base:pace_level_1_1" and so on, and "base:pace_police". Distances are
// metres along the track.
struct PaceStyle {
    float ahead_throttle = 1;        // part of the throttle that they use when far ahead of that player, in top gear
    float ahead_throttle_range = 100;  // over so much distance it goes down to that
    float ahead_throttle_gap = 100;  // from so far ahead on
    float ahead_speed = 1;           // the same three for their top speed, as a part of that player's speed
    float ahead_speed_range = 100;
    float ahead_speed_gap = 100;
    float rubber_band_scale = 1;     // times the gap at which RR_racerRubberBand helps or slows them the most
    float throttle = 1;              // 0 to 1: how much of the last quarter of the throttle they use
    float pack_length_min = -1;      // the pack is as long as that player is behind the first, but at least this ...
    float pack_length_max = -1;      // ... and at most this. Below 0: they don't keep to a pack
    // Each computer rider's place in the pack, from 0, its front, to 1; at 0 they don't keep to one either. Whoever comes
    // after the last has the same as that one.
    static constexpr std::size_t PLACE_COUNT = 15;
    std::array<float, PLACE_COUNT> pack_places{};
};

struct RiderProfile {
    std::array<std::string, 2> names;  // for the first and the second time that they are in a race
    std::optional<RaceLevel> level;    // in whose races they ride; nothing: never picked
    Gang gang = Gang::UNKNOWN;
    TextId bike;
    int skin = 0;  // see originalFigure()
    Weapon weapon = Weapon::HANDS;  // that they bring
    TextId drive;
    TextId fight;
    TextId pace;
};

struct RiderTables {
    ContentList<RiderProfile> profiles;  // within each gang and level the best rider first
    ContentList<DriveStyle> drive_styles;
    ContentList<FightStyle> fight_styles;
    ContentList<PaceStyle> pace_styles;
    // For a first player of each gang: which gangs the eight groups of riders are from.
    static constexpr std::size_t GROUP_COUNT = 8;
    static constexpr std::size_t POLICE_GROUP = 6;  // in each of them
    std::array<std::array<Gang, GROUP_COUNT>, GANG_COUNT> gang_order{};
    // [own][the other one's], see FightStyle.
    std::array<std::array<GangRelation, GANG_COUNT>, GANG_COUNT> gang_relations = [] {
        std::array<std::array<GangRelation, GANG_COUNT>, GANG_COUNT> unknown;
        unknown.fill([] { std::array<GangRelation, GANG_COUNT> row; row.fill(GangRelation::UNKNOWN); return row; }());
        return unknown;
    }();
};

// Whose styles players have while the computer rides for them, and everybody who has none of their own.
inline const TextId PLAYER_PROFILE = *TextId::parse("base:rider_player_1");
