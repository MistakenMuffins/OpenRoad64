#include "race_sound/race_sounds.hpp"

#include <algorithm>
#include <utility>

#include "game/physics/collisions.hpp"
#include "game/race/rules.hpp"
#include "game/things/seats.hpp"

namespace {

// Numbers in WorldMap::object_kinds (ROAD_OBJECT_).
constexpr int COW = 0x7D;
constexpr int HORSE = 0x82;
constexpr int COW_2 = 0x83;

constexpr float BUMP_MIN_IMPULSE = 100;  // the weakest that counts between bikes, see collisions.cpp

}  // namespace

void RaceSounds::begin() {
    m_sfx.player->stopEffects();
    RaceSfx fresh(*m_sfx.player, 1);
    fresh.picker = m_sfx.picker;  // goes on, so that not every race sounds alike
    m_sfx = std::move(fresh);
    m_step = 0;
    m_end = End::NOT_YET;
    m_is_first = true;
}

void RaceSounds::tell(const World& world, std::span<const RideEvent> events, const Hearing& hearing) {
    m_sfx.world = &world;
    m_sfx.listeners.assign(hearing.listeners.begin(), hearing.listeners.end());
    m_sfx.bugs = hearing.bugs;
    m_sfx.varies = hearing.varies;
    m_has_other_engines = hearing.has_other_engines;
    m_sfx.phase_seconds = world.phase_seconds;
    // Online nothing moves while the host is silent. Then nobody asks for the lasting sounds, and they stop.
    const bool has_moved = world.step != m_step;
    m_step = world.step;
    if (world.race.phase != RacePhase::OVER) {
        m_end = End::NOT_YET;
    } else if (m_end == End::NOT_YET) {
        endRace();
    }
    if (m_end != End::SILENT) {
        std::ranges::for_each(events, [this](const RideEvent& event) { tellEvent(event); });
        updateLasting(has_moved);
    }
    std::erase_if(m_sfx.playing, [this](const RaceSfx::Playing& playing) { return !m_sfx.player->isPlaying(playing.id); });
    m_sfx.world = nullptr;  // it may be another one next time
}

// The vehicles belong to the step that was done. What the riders do is heard at the beginning of the next one: that is where
// the original does it.
void RaceSounds::updateLasting(bool has_moved) {
    const World& world = *m_sfx.world;
    if (has_moved) {
        for (const auto [id, vehicle] : world.vehicles) {
            // One that has only just come drives, and is heard, from the next step on.
            if (m_is_first || m_sfx.vehicles.contains(RaceSfx::keyOf(id))) {
                vehicle.is_free ? sfxFreeCar(m_sfx, id, vehicle) : tellTraffic(id, vehicle);
                sfxHorn(m_sfx, id, vehicle);
            } else {
                m_sfx.vehicles[RaceSfx::keyOf(id)].frame = m_sfx.frame;
            }
        }
        m_is_first = false;
    }
    m_sfx.frame++;
    m_sfx.clock += world.rules.stepSeconds();
    m_sfx.phase_seconds += world.rules.stepSeconds();
    if (has_moved) {
        for (const auto [id, rider] : world.riders) {
            if (isOutside(rider)) {
                RR_bikeSoundsUpdate(m_sfx, rider);
            }
        }
        if (m_has_other_engines) {
            sfxOtherEngines(m_sfx);
        }
    }
    // Also of those who have left.
    for (auto& [key, slots] : m_sfx.riders) {
        stopUnwanted(m_sfx, slots);
    }
    stopUnwantedSiren(m_sfx);
    std::erase_if(m_sfx.vehicles, [this](auto& entry) {
        if (entry.second.frame + 1 >= m_sfx.frame) {
            return false;
        }
        stopVehicle(m_sfx, entry.second);
        return true;
    });
}

void RaceSounds::tellTraffic(VehicleId id, const Vehicle& vehicle) {
    VehicleSfx& sounds = m_sfx.vehicles[RaceSfx::keyOf(id)];
    if (std::exchange(sounds.was_free, false)) {
        stopVehicle(m_sfx, sounds);
    }
    RR_sfxTraffic(m_sfx, id, vehicle);
}

void RaceSounds::tellEvent(const RideEvent& event) {
    if (event.kind == RideEventKind::VEHICLE_HIT_THING || event.kind == RideEventKind::VEHICLES_CRASH || event.kind == RideEventKind::VEHICLE_LANDS) {
        sfxVehicleCrash(m_sfx, event);
        return;
    }
    const Rider* const rider = m_sfx.world->riders.find(event.rider);
    const Rider* const other = m_sfx.world->riders.find(event.other);
    if (rider == nullptr || event.is_silent) {
        return;
    }
    switch (event.kind) {
        case RideEventKind::HIT_GROUND: RR_sfxBikeHitGround(m_sfx, *rider, event.strength, event.surface); break;
        case RideEventKind::WHEELS_LAND: RR_sfxWheelsLand(m_sfx, *rider, event.strength, event.surface); break;
        case RideEventKind::SCRAPE: RR_sfxScrape(m_sfx, *rider); break;
        case RideEventKind::HIT_WALL:
        case RideEventKind::HIT_OBJECT:
        case RideEventKind::HIT_VEHICLE:
            if (event.strength > HARD_HIT) {
                if (event.object_kind == COW || event.object_kind == COW_2) {
                    RR_sfxCowHit(m_sfx, *rider, event.strength);
                } else if (event.object_kind == HORSE) {
                    RR_sfxHorseHit(m_sfx, *rider, event.strength);
                }
                RR_sfxCrash(m_sfx, *rider, event.strength);
            }
            break;
        case RideEventKind::HIT_PERSON: RR_sfxBikeHitProp(m_sfx, *rider, event.strength); break;
        case RideEventKind::PERSON_STRUCK: RR_sfxPropStruck(m_sfx, *rider); break;
        case RideEventKind::BIKES_TOUCH:
            if (other != nullptr && event.strength > BUMP_MIN_IMPULSE) {
                RR_sfxBikesBump(m_sfx, *rider, *other, event.strength);
            }
            break;
        case RideEventKind::RIDER_IMPACT: RR_sfxRiderImpact(m_sfx, *rider, event.strength); break;
        case RideEventKind::RIDER_HIT_VEHICLE:
            if (event.strength > HARD_HIT) {
                RR_sfxRiderImpact(m_sfx, *rider, event.strength);
            }
            break;
        case RideEventKind::BLOW_ON_THING:
            // ORIGINAL BUG (likely): not how hard the weapon hits, but how hard their body does at the same time. So such a
            // blow is hardly ever heard.
            RR_sfxRiderImpact(m_sfx, *rider, m_sfx.bugs.has(OriginalBug::SILENT_BLOWS_ON_THINGS) ? event.body_strength : event.strength);
            break;
        case RideEventKind::WEAPON_SELECTED:
            // It is always loud and in the middle, but nobody needs to hear it from the players at other PCs.
            if (m_sfx.isListener(event.rider) || rider->control == RiderControl::COMPUTER) {
                RR_sfxWeaponSelect(m_sfx, event.weapon);
            }
            break;
        case RideEventKind::PICKED_UP: RR_sfxWeaponGet(m_sfx, WeaponGet::FOUND, *rider); break;
        case RideEventKind::COP_SHOUT: RR_sfxPlayerCopShout(m_sfx, *rider); break;
        default: tellFight(event, *rider, other); break;
    }
}

// `other` has done it.
void RaceSounds::tellFight(const RideEvent& event, const Rider& rider, const Rider* other) {
    if (event.kind == RideEventKind::ATTACK_SWING) {
        RR_sfxAttackSwing(m_sfx, rider, event.move, event.weapon);
    }
    if (other == nullptr) {
        return;
    }
    switch (event.kind) {
        case RideEventKind::BLOW:
        case RideEventKind::STUNNED:
        case RideEventKind::BLINDED: RR_sfxRiderStruck(m_sfx, *other, rider, event.move, event.knocks_out); break;
        case RideEventKind::BIKE_KICKED: RR_sfxBikeStruck(m_sfx, *other, rider); break;
        case RideEventKind::WHEEL_JAMMED: RR_sfxWheelJam(m_sfx, *other, rider); break;
        case RideEventKind::WEAPON_STOLEN: RR_sfxWeaponGet(m_sfx, WeaponGet::STOLEN, *other); break;
        default: break;
    }
}

// After a finish the original shows the results over the race, which goes on and is heard until the player leaves them. In two
// cases it stops all sounds first: for a player alone who was wrecked or busted, and when all of several players were wrecked
// before anybody finished. What is said to whoever is out is heard on his own page after the results, see menus/deeds.lua.
void RaceSounds::endRace() {
    const World& world = *m_sfx.world;
    const int players = playerCount(world);
    int wrecked = 0;
    for (const auto [id, rider] : world.riders) {
        wrecked += rider.control == RiderControl::PLAYER && rider.info.wrecked ? 1 : 0;
    }
    const Rider* const own = players == 1 && m_sfx.listeners.size() == 1 ? world.riders.find(m_sfx.listeners[0]) : nullptr;
    const bool is_out = own != nullptr && (own->info.wrecked || own->info.busted);
    const bool are_all_wrecked = players > 1 && wrecked == players && finishedCount(world) == 0;
    m_end = is_out || are_all_wrecked ? End::SILENT : End::HEARD;
    if (m_end == End::SILENT) {
        m_sfx.player->stopEffects();
    }
}

void RaceSounds::follow(const Places& places) {
    for (const RaceSfx::Playing& playing : m_sfx.playing) {
        std::optional<Vec3f> place;
        if (const RiderId* const rider = std::get_if<RiderId>(&playing.source)) {
            if (m_sfx.isListener(*rider)) {
                m_sfx.player->setPlace(playing.id, std::nullopt);
                continue;
            }
            place = places.rider(*rider);
        } else if (const VehicleId* const vehicle = std::get_if<VehicleId>(&playing.source)) {
            if (places.is_own_vehicle && places.is_own_vehicle(*vehicle)) {
                m_sfx.player->setPlace(playing.id, std::nullopt);
                continue;
            }
            place = places.vehicle(*vehicle);
        }
        if (place) {
            m_sfx.player->setPlace(playing.id, place);
        }
    }
}
