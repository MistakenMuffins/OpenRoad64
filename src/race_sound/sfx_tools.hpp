// What the files of a race's sounds share: how loud something is from where it is, and starting and stopping it. Only for the .cpp
// files in this folder.
#pragma once

#include "race_sound/sfx.hpp"

// Who hears what comes from there: the nearest of this PC's players. Null if there is none.
const Rider* listenerNear(const RaceSfx& sfx, const Vec3f& place);
float volumeByDistance(const RaceSfx& sfx, const Vec3f& place);

struct Sfx {
    PickedSound sound;
    float volume = 0;
    int importance = IMPORTANCE_PLAYER;
    SfxSource source = {};  // nobody: from the middle
    float delay = 0;
    float pitch = 0;
};

// NO_SOUND if it is too quiet.
SoundId play(RaceSfx& sfx, const Sfx& wanted);
void stop(RaceSfx& sfx, SoundId& handle);
PickedSound pick(RaceSfx& sfx, SoundList list);
// Of a sound that has no others beside it.
PickedSound one(RaceSfx& sfx, SoundNumber sound);

// A bike's engine, going on as its revolutions say. RR_sfxEngine with a volume and a shift in semitones of one's own.
bool keepEngine(RaceSfx& sfx, const Rider& rider, float volume, int importance, float passing_pitch);

// --- Of vehicles ---

// Higher as it comes, lower as it goes.
float passingPitch(const Rider& listener, const Vehicle& vehicle);
SoundNumber engineOf(const Vehicle& vehicle);
SoundNumber sirenOf(const Vehicle& vehicle);  // of a police car or an ambulance
float sirenVolume(const Vehicle& vehicle, float volume);  // `volume`: by the distance
