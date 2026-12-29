// Runs the mods' scripts for one race. The host and every client have one each, and so has a race on this PC alone.
#pragma once

#include <memory>
#include <string>
#include <vector>

#include "game/cars/vehicle_hits.hpp"
#include "game/things/object_hits.hpp"
#include "game/physics/ride.hpp"
#include "game/race/police_watch.hpp"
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

    // False if no mod wants to hear of anything: then the race is ridden as if there were no scripts at all.
    virtual bool wantsEvents() const { return true; }

    // Only the host calls these: its scripts change the race, and the clients are told the result.
    virtual void onRaceStart(World& world) = 0;
    virtual void onStep(World& world) = 0;
    virtual void onHit(World& world, RiderId attacker, RiderId victim) = 0;
    // A blow that lands: BLOW on a rider, BIKE_KICKED or WHEEL_JAMMED.
    virtual void onBlow(World& world, const RideEvent& blow) = 0;
    virtual void onPickup(World& world, const RideEvent& pickup) = 0;
    // Somebody on foot falls: by a blow, a bike or a vehicle, each of them once.
    virtual void onPersonHit(World& world, const RideEvent& hit) = 0;
    // A vehicle is hit by a rider, their bike or another vehicle: once for each hit.
    virtual void onVehicleHit(World&, const VehicleHit&) {}
    // The same of an object that a mod has put there, by a rider, their bike or a vehicle.
    virtual void onObjectHit(World&, const ObjectHit&) {}
    virtual void onFinish(World& world, RiderId rider) = 0;
    virtual void onZone(World& world, const Zone& zone, const ZoneEvent& event) = 0;
    // Whether onZone is for vehicles, people and objects too, and not only for riders.
    virtual bool watchesAllInZones() const { return false; }
    virtual void onPolice(World&, const PoliceEvent&) {}
};

// With Lua.
std::unique_ptr<RaceScripts> makeLuaScripts();
