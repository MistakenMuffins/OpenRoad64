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
    };
    void tell(const World& world, std::span<const RideEvent> events, const Hearing& hearing);

    // Where everybody is in the picture, so that their sounds come from there. Nothing: they aren't in it.
    struct Places {
        std::function<std::optional<Vec3f>(RiderId)> rider;
        std::function<std::optional<Vec3f>(VehicleId)> vehicle;
    };
    void follow(const Places& places);

    // For the tests, and for sounds that don't come from a race.
    RaceSfx& sfx() { return m_sfx; }

private:
    void tellEvent(const RideEvent& event);
    void tellFight(const RideEvent& event, const Rider& rider, const Rider* other);
    void noteOut(const RideEvent& event);
    void updateLasting(bool has_moved);
    void endRace();

    // What the player looks at. Behind the results the race goes on, behind another page nothing is heard of it.
    enum class Page { RACE, RESULTS, ANOTHER };

    RaceSfx m_sfx;
    std::uint32_t m_step = 0;  // the last one that was told
    bool m_is_first = true;    // nothing has moved yet
    Page m_page = Page::RACE;
    // How somebody left the race: by which policeman, or with a wrecked bike.
    std::map<std::uint64_t, std::optional<CopPicture>> m_out;
};
