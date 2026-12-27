// How each kind of bike sounds: the tables of the decomp's src/audio/sound_util.c.
#pragma once

#include "assets/asset_names.hpp"
#include "game/world.hpp"

struct EngineSfx {
    SoundNumber start, idle, accel, coast;
    SoundNumber scrape;          // the body scraping along the ground
    SoundNumber slide;           // a fallen bike sliding on the road
    SoundNumber slide_off_road;
    float start_volume;          // of what the bike's sounds have
    float idle_volume;           // 0 or less: no idle sound
    float accel_range;           // part of the rpm range that a pull has to span to be at its loudest
    float accel_volume_max, accel_volume_min;
    float coast_volume;
    float accel_pitch_min, accel_pitch_max;  // semitones
    float coast_pitch_min, coast_pitch_max;
    float rpm_margin;            // how far above the wanted rpm still counts as pulling; idle is up to 1000 + this
};

// Of the bike's kind, or for a mod's bike of the kind that it looks like. All others sound like a Dumoto.
const EngineSfx& engineSfxOf(const World& world, const Rider& rider);
// Those have a siren.
bool isPoliceBike(const World& world, const Rider& rider);
