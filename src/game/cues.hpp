// Sounds, effects, tire marks and music that mods want in a race. They change nothing in it, but everybody sees and hears the same ones, so
// they are part of the World: a script on the host adds one, and each PC plays it once it knows of it (race_sound/cue_sounds.hpp,
// race_view/effects.hpp, race_view/skid_marks.hpp). What lasts begins at once for whoever comes later, and a replay has all of it too.
#pragma once

#include <cstddef>
#include <cstdint>
#include <vector>

#include "core/slot_list.hpp"
#include "core/text_id.hpp"
#include "game/core/vec.hpp"
#include "game/object_id.hpp"

struct Rider;
struct Vehicle;
struct World;

enum class CueKind : std::uint8_t { SOUND, EFFECT, TIRE_MARK };
constexpr int CUE_KIND_COUNT = 3;

struct Cue {
    std::uint32_t number = 0;  // no other one of the race has the same, and later ones have higher ones. 0: none
    CueKind kind = CueKind::SOUND;
    TextId what;               // "my_mod:sound_horn", "base:crash_sounds", "my_mod:effect_fire"
    Id<Rider> rider = {};      // it moves with them
    Id<Vehicle> vehicle = {};  // or with this one
    ObjectId object = {};      // or this one; none of them: it stays where it is
    bool has_place = false;
    Vec3f place = {};          // metres: in the world, or from the middle of the rider's bike, of the vehicle on the ground or the object's foot, ahead, to the left and up
    float volume = 1;          // of a sound, 0 to 1
    float pitch = 0;           // semitones
    float range = 0;           // metres to where nothing is heard of it; 0: as usual
    float size = 1;            // of an effect or a mark: so many times as large
    float heading = 0;         // of a mark at a place, in radians
    // Of a mark at a place: which of the two it looks like. With a rider or a vehicle: which wheels leave marks.
    bool on_rear = true, on_front = true;
    bool lasts = false;        // until somebody stops it
    std::uint32_t start_step = 0;
};

struct StoppedCue {
    std::uint32_t number = 0, step = 0;
};

struct Cues {
    std::uint32_t last_number = 0;
    std::vector<Cue> all;  // the oldest first
    std::vector<StoppedCue> stopped;  // not long ago; a sound may go on for longer than its cue is told
    TextId song;           // plays over and over; empty: the usual music
};
constexpr std::size_t MOST_CUES = 5000;     // at the same time, against scripts that forget to stop them
constexpr float CUE_SECONDS = 2;            // so long one that doesn't last is told: enough for the slowest news

// Its number. 0 if there are too many.
std::uint32_t addCue(Cues& cues, Cue cue, std::uint32_t step);
Cue* findCue(Cues& cues, std::uint32_t number);
void stopCue(Cues& cues, std::uint32_t number, std::uint32_t step);
// In each step: takes out what everybody has heard, and what belonged to riders, vehicles and objects that have left.
void stepCues(World& world);
