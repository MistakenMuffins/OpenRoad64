// Plays the sounds that mods want, see game/cues.hpp: those of the race, or those of ui.lua on this PC.
//
//     sounds.begin();                      // another race, or the same one again
//     sounds.tell(cues, hearing);          // what is wanted now, as often as one likes
//     sounds.follow(rider_place);          // in each picture
//
// Each has its place in the world and moves with its rider, so the mixer finds the right speakers. Those of a player's own
// rider come from the front, as all others of his do; so does what has no place at all.
#pragma once

#include <cstdint>
#include <functional>
#include <map>
#include <optional>
#include <span>

#include "audio/sound_player.hpp"
#include "game/cues.hpp"
#include "game/rider_id.hpp"

class CueSounds {
public:
    using RiderPlace = std::function<std::optional<Vec3f>(RiderId)>;  // in the picture; nothing: not in it
    struct Hearing {
        std::uint32_t step = 0;            // of the race; the cues have been told in one of these
        int steps_per_second = 1;
        std::span<const RiderId> listeners;  // the players' riders at this PC
        RiderPlace rider_place;
        bool is_paused = false;  // only what comes from nowhere in the race can begin
    };

    explicit CueSounds(SoundPlayer& player) : m_player(player) {}
    void begin();  // stops all
    void tell(const Cues& cues, const Hearing& hearing);
    void follow(std::span<const RiderId> listeners, const RiderPlace& rider_place);

private:
    struct Playing {
        SoundId id = NO_SOUND;
        RiderId rider;
        float volume = 1, pitch = 0;
        bool lasts = false;
    };
    void start(const Cue& cue, const Hearing& hearing);
    // Whether it can be heard now; `place` is empty if it comes from the front.
    static bool findPlace(const Cue& cue, const Hearing& hearing, std::optional<Vec3f>& place);

    SoundPlayer& m_player;
    std::uint32_t m_last_number = 0;  // up to here all have been looked at
    std::map<std::uint32_t, Playing> m_playing;
};
