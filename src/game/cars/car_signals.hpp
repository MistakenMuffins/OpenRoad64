// The horn, the siren and the engine of a vehicle, one of the traffic or a free one. They are only heard, but everybody hears the same: a mod's
// word is plain data in Vehicle and goes to every PC like the rest of the World.
#pragma once

#include <cstdint>

#include "game/race/standing.hpp"

struct Vehicle;
struct World;

struct CarSignals {
    SirenChoice siren = SirenChoice::USUAL;
    std::uint32_t honk_until = 0;  // it honks up to this World::step, without it
    bool is_engine_silent = false;  // a mod plays another sound for it, or none
};
constexpr float LONGEST_HONK = 100000;  // seconds

// Whether it is a police car or an ambulance: only the game's sirens of those two are there.
bool canHaveSiren(const Vehicle& car);
// Usual are police cars that chase somebody, and one in eight ambulances: that is the original's.
bool wantsSiren(const Vehicle& car);
bool isHonking(const World& world, const Vehicle& car);
// From now on for so long, whatever was before. 0 ends it.
void honk(const World& world, Vehicle& car, float seconds);
