// Who is asked for the sounds of a race: GameSound in the program, and in the tests a list of what was asked for.
#pragma once

#include <optional>

#include "assets/asset_names.hpp"
#include "audio/mixer.hpp"

class SoundPlayer {
public:
    virtual ~SoundPlayer() = default;
    virtual SoundId play(SoundNumber sound, const PlayOptions& options) = 0;
    virtual bool isPlaying(SoundId id) const = 0;  // or waits to be started
    virtual void stop(SoundId id) = 0;
    virtual void stopEffects(double delay = 0) = 0;  // see Mixer::stopAllLater
    virtual void setVolume(SoundId id, float volume) = 0;
    virtual void setPitch(SoundId id, float semitones) = 0;
    virtual void setPlace(SoundId id, const std::optional<Vec3f>& place) = 0;
};
