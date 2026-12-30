// What is to be heard of a race, out of what has happened in it and what everybody is doing.
//
//     RaceSounds sounds(player, seed);
//     sounds.begin();                                      // a race, or the same one again
//     sounds.tell(world, events, {listeners, bugs, varies});  // after each step, once nothing can change it any more
//     sounds.follow(places);                               // in each picture
//
// It sees each step once and only when that is final, so a step that is done again isn't heard twice. Engines, tires and
// sirens follow from the race as it is, not from events: a guess that turns out wrong online leaves nothing behind that goes
// on for ever. Nothing in here changes the race.
#pragma once

#include <functional>
#include <map>
#include <optional>
#include <span>

#include "game/physics/ride.hpp"
#include "race_sound/sfx.hpp"

class RaceSounds {
public:
    RaceSounds(SoundPlayer& player, std::uint32_t seed) : m_sfx(player, seed) {}

    // Stops everything and forgets the last race.
    void begin();

    struct Hearing {
        std::span<const RiderId> listeners;  // the players' riders at this PC, the first player's first
        OriginalBugs bugs;                   // that these players have chosen
        bool varies = false;                 // Settings::vary_sounds
        bool has_other_engines = false;      // Settings::other_engines
    };
    void tell(const World& world, std::span<const RideEvent> events, const Hearing& hearing);

    // Where everybody is in the picture, so that their sounds come from there. Nothing: they aren't in it.
    struct Places {
        std::function<std::optional<Vec3f>(RiderId)> rider;
        std::function<std::optional<Vec3f>(VehicleId)> vehicle;
        // Whether a listener sits in it: then it is heard from the front, as their own bike is.
        std::function<bool(VehicleId)> is_own_vehicle = nullptr;
    };
    void follow(const Places& places);

    bool isSilent() const { return m_end == End::SILENT; }  // the race is over, and nothing of it is heard any more

    // For the tests, and for sounds that don't come from a race.
    RaceSfx& sfx() { return m_sfx; }

private:
    void tellEvent(const RideEvent& event);
    void tellFight(const RideEvent& event, const Rider& rider, const Rider* other);
    void tellTraffic(VehicleId id, const Vehicle& vehicle);
    void updateLasting(bool has_moved);
    void endRace();

    // Whether the race is over, and if so, whether it is still heard behind the results.
    enum class End { NOT_YET, HEARD, SILENT };

    RaceSfx m_sfx;
    bool m_has_other_engines = false;
    std::uint32_t m_step = 0;  // the last one that was told
    bool m_is_first = true;    // nothing has moved yet
    End m_end = End::NOT_YET;
};
