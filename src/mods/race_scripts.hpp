// Runs the mods' scripts for one race. The host and every client have one each.
#pragma once

#include <memory>
#include <string>
#include <vector>

#include "game/physics/ride.hpp"
#include "game/world.hpp"
#include "game/zones.hpp"
#include "mods/mod.hpp"

class RaceScripts {
public:
    virtual ~RaceScripts() = default;

    // Loads the mods, in this order, and lets them fill world.content. False if one is broken;
    // `error` then names the mod, the file and the line. Host and clients both do this, so all have
    // the same content.
    virtual bool load(const std::vector<Mod>& mods, World& world, std::string& error) = 0;

    // Only the host calls these: its scripts change the race, and the clients are told the result.
    virtual void onRaceStart(World& world) = 0;
    virtual void onStep(World& world) = 0;
    virtual void onHit(World& world, RiderId attacker, RiderId victim) = 0;
    // A blow that lands: BLOW on a rider, BIKE_KICKED or WHEEL_JAMMED.
    virtual void onBlow(World& world, const RideEvent& blow) = 0;
    virtual void onPickup(World& world, const RideEvent& pickup) = 0;
    virtual void onFinish(World& world, RiderId rider) = 0;
    virtual void onZone(World& world, const Zone& zone, const ZoneEvent& event) = 0;
};

// With Lua.
std::unique_ptr<RaceScripts> makeLuaScripts();
