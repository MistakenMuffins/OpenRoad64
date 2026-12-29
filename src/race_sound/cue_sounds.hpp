// Plays the sounds that mods want, see game/cues.hpp: those of the race, or those of ui.lua on this PC.
//
//     sounds.begin();                      // another race, or the same one again
//     sounds.tell(cues, hearing);          // what is wanted now, as often as one likes
//     sounds.follow(listeners, places);    // in each picture
//
// Each has its place in the world and moves with its rider, vehicle or object, so the mixer finds the right speakers. Those of a player's own
// rider come from the front, as all others of his do; so does what has no place at all.
#pragma once

#include <cstdint>
#include <functional>
#include <map>
#include <optional>
#include <span>
#include <vector>

#include "audio/sound_player.hpp"
#include "game/cues.hpp"
#include "game/object_id.hpp"
#include "game/rider_id.hpp"
#include "game/vehicle_id.hpp"

class CueSounds {
public:
    // In the picture. Nothing: they aren't in it.
    struct Places {
        std::function<std::optional<Vec3f>(RiderId)> rider;
        std::function<std::optional<Vec3f>(VehicleId)> vehicle;
        std::function<std::optional<Vec3f>(ObjectId)> object = nullptr;
        // Whether a player of this PC sits in one of the two: then it is heard from the front.
        std::function<bool(VehicleId, ObjectId)> is_own = nullptr;
    };
    struct Hearing {
        std::uint32_t step = 0;            // of the race; the cues have been told in one of these
        int steps_per_second = 1;
        std::span<const RiderId> listeners;  // the players' riders at this PC
        Places places;
        bool is_paused = false;  // what has a place in the race waits
    };

    // `are_for_all`: everybody in the race hears them too.
    CueSounds(SoundPlayer& player, bool are_for_all) : m_player(player), m_are_for_all(are_for_all) {}
    void begin();  // stops all
    void forgetWaiting() { m_waiting.clear(); }  // the race that they belong to is over
    void tell(const Cues& cues, const Hearing& hearing);
    void follow(std::span<const RiderId> listeners, const Places& places);

private:
    struct Playing {
        SoundId id = NO_SOUND;
        RiderId rider;
        VehicleId vehicle;
        ObjectId object;
        float volume = 1, pitch = 0;
        bool lasts = false;
    };
    void start(const Cue& cue, const Hearing& hearing);
    // Whether it can be heard now; `place` is empty if it comes from the front.
    static bool findPlace(const Cue& cue, const Hearing& hearing, std::optional<Vec3f>& place);

    static constexpr std::size_t MOST_WAITING = 100;

    SoundPlayer& m_player;
    const bool m_are_for_all;
    std::uint32_t m_last_number = 0;  // up to here all have been looked at
    std::map<std::uint32_t, Playing> m_playing;
    std::vector<Cue> m_waiting;  // asked for during a pause: they are heard after it
};
