#include "net/script_steps.hpp"

#include <algorithm>
#include <cmath>
#include <string>
#include <utility>

#include "debug/log.hpp"
#include "game/attachments.hpp"
#include "net/messages.hpp"

void ScriptSteps::run(RaceScripts& scripts, World& world, const std::vector<Zone>& zones, std::span<const RideEvent> events) {
    if (m_is_new_race) {
        m_is_new_race = false;
        m_zones.startRace();
        m_police.startRace();
        m_vehicle_hits.startRace();
        m_object_hits.startRace();
        scripts.onRaceStart(world);
    }
    for (const RideEvent& event : events) {
        if (event.kind == RideEventKind::PERSON_KNOCKED_DOWN || event.kind == RideEventKind::PERSON_RUN_OVER || event.kind == RideEventKind::PERSON_HIT_BY_VEHICLE) {
            scripts.onPersonHit(world, event);
            continue;
        }
        // A script may have removed one.
        if (world.riders.find(event.rider) == nullptr) {
            continue;
        }
        if (event.kind == RideEventKind::FINISH) {
            scripts.onFinish(world, event.rider);
        } else if (event.kind == RideEventKind::CRASH && !(event.other == event.rider) && world.riders.find(event.other) != nullptr) {
            scripts.onHit(world, event.other, event.rider);
        } else if (event.kind == RideEventKind::BLOW || event.kind == RideEventKind::BIKE_KICKED || event.kind == RideEventKind::WHEEL_JAMMED) {
            scripts.onBlow(world, event);
        } else if (event.kind == RideEventKind::PICKED_UP) {
            scripts.onPickup(world, event);
        }
    }
    for (const VehicleHit& hit : m_vehicle_hits.step(world, events)) {
        // A script may have removed it, or the other one.
        if (world.vehicles.find(hit.vehicle) != nullptr && (world.riders.find(hit.rider) != nullptr || world.vehicles.find(hit.other_vehicle) != nullptr)) {
            scripts.onVehicleHit(world, hit);
        }
    }
    for (const ObjectHit& hit : m_object_hits.step(world, events)) {
        if (world.objects.find(hit.object) != nullptr && (world.riders.find(hit.rider) != nullptr || world.vehicles.find(hit.vehicle) != nullptr)) {
            scripts.onObjectHit(world, hit);
        }
    }
    for (const ZoneEvent& event : m_zones.step(world, zones, scripts.watchesAllInZones())) {
        if (world.riders.find(event.rider) != nullptr || world.vehicles.find(event.vehicle) != nullptr || world.people.find(event.person) != nullptr ||
            world.objects.find(event.object) != nullptr) {
            scripts.onZone(world, event.where, event);
        }
    }
    for (const PoliceEvent& event : m_police.step(world)) {
        scripts.onPolice(world, event);
    }
    scripts.onStep(world);
}

bool hasRaceRequest(World& world) {
    if (!world.request) {
        return false;
    }
    if (const std::optional<TextId>& track = world.request->change_to) {
        const TrackKind* const kind = world.content.tracks.find(*track);
        if (kind == nullptr || !kind->path) {
            LOG_WARNING("net", "there is no track {}", track->text());
            world.request.reset();
            return false;
        }
    }
    return true;
}

void tidyWorld(World& world) {
    const auto is_finite = [](const Vec3f& v) { return std::isfinite(v.x) && std::isfinite(v.y) && std::isfinite(v.z); };
    for (auto [id, rider] : world.riders) {
        const Bike& bike = rider.machine;
        if (world.content.bikes.find(rider.bike) == nullptr) {
            LOG_WARNING("net", "{} had an unknown bike", rider.name);
            rider.bike = world.content.bikes[0].id;
        }
        if (!rider.model.empty() && world.content.rider_models.find(rider.model) == nullptr) {
            rider.model = {};
        }
        if (!rider.voice.empty() && world.content.rider_voices.find(rider.voice) == nullptr) {
            rider.voice = {};
        }
        std::vector<TextId> worn = std::exchange(rider.attachments, {});
        for (const TextId& kind : worn) {
            if (world.content.attachments.kinds.find(kind) != nullptr) {
                attach(rider, kind);  // each once, and no more than fit
            }
        }
        rider.name = cleanName(rider.name);
        if (!is_finite(bike.body.pos) || !is_finite(bike.body.vel) || !is_finite(rider.body.body.pos) || !std::isfinite(bike.health)) {
            LOG_WARNING("net", "{} had an endless position, speed or health and joins anew", rider.name);
            Rider fresh;
            fresh.name = rider.name;
            fresh.bike = rider.bike;
            fresh.figure = rider.figure;
            fresh.model = rider.model;
            fresh.voice = rider.voice;
            fresh.attachments = rider.attachments;
            fresh.control = rider.control;
            fresh.player = rider.player;
            fresh.info.is_cop = rider.info.is_cop;
            fresh.gang = rider.gang;
            fresh.character = rider.character;
            fresh.is_beside_race = rider.is_beside_race;
            fresh.machine.values = rider.machine.values;
            fresh.first_weapon = rider.first_weapon;
            fresh.first_weapons = rider.first_weapons;
            fresh.machine.racer = id;
            fresh.body.racer = id;
            rider = std::move(fresh);
            std::erase_if(world.race.order, [&](const TrackPos& place) { return place.rider == id; });
            for (std::size_t i = 0; i < world.race.order.size(); i++) {
                if (Rider* const other = world.riders.find(world.race.order[i].rider)) {
                    other->order = static_cast<int>(i);
                }
            }
        }
    }
    if (!std::isfinite(world.sky.sun_height)) {
        LOG_WARNING("net", "the sun had an endless height");
        world.sky.sun_height = Sky{}.sun_height;
    }
    if (!(world.sky.day_minutes >= 0 && world.sky.day_minutes <= LONGEST_DAY)) {
        LOG_WARNING("net", "a day of {} minutes", world.sky.day_minutes);
        world.sky.day_minutes = 0;
    }
    if (!(world.sky.weather_minutes >= 0 && world.sky.weather_minutes <= LONGEST_DAY)) {
        LOG_WARNING("net", "weather of {} minutes", world.sky.weather_minutes);
        world.sky.weather_minutes = 0;
    }
    if (!(world.time_speed >= SLOWEST_TIME && world.time_speed <= FASTEST_TIME)) {
        LOG_WARNING("net", "time went by {} times as fast", world.time_speed);
        world.time_speed = 1;
    }
    for (const auto& [name, member] : WEATHER_PARTS) {
        float& part = world.sky.weather.*member;
        if (!(part >= 0 && part <= 1)) {
            LOG_WARNING("net", "the weather's {} was {}, not from 0 to 1", name, part);
            part = part > 1 ? 1.0f : 0.0f;
        }
    }
    for (auto value = world.shared_values.begin(); value != world.shared_values.end();) {
        const std::string* const text = std::get_if<std::string>(&value->second);
        if (text != nullptr && text->size() > MAX_SHARED_TEXT) {
            LOG_WARNING("net", "{} is too long for a shared value", value->first.text());
            value = world.shared_values.erase(value);
        } else {
            ++value;
        }
    }
}
