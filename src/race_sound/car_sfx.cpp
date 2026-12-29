// The sounds that the original's traffic doesn't have, as it never slides, reverses or crashes: those of free cars, and the horn. All
// with sounds of the original.
#include <algorithm>
#include <utility>

#include "game/cars/car_signals.hpp"
#include "game/cars/car_tires.hpp"
#include "game/core/numbers.hpp"
#include "race_sound/sfx_tools.hpp"

namespace {

constexpr float CRASH_GAP = 0.4f;  // seconds between two crashes of the same car, as between those of a bike

// Goes on, or begins again once it has ended.
void keepGoing(RaceSfx& sfx, SoundId& handle, const Sfx& wanted) {
    if (handle != NO_SOUND && sfx.player->isPlaying(handle)) {
        sfx.player->setVolume(handle, wanted.volume);
        sfx.player->setPitch(handle, wanted.pitch);
    } else {
        handle = play(sfx, wanted);
    }
}
void keepOrStop(RaceSfx& sfx, SoundId& handle, bool is_wanted, const Sfx& wanted) {
    if (is_wanted && wanted.volume > VOLUME_LEAST) {
        keepGoing(sfx, handle, wanted);
    } else {
        stop(sfx, handle);
    }
}

// Unlike in the traffic it is also heard while it stands, and whoever is on the throttle is louder than whoever rolls. Backwards it
// has only the lowest gear.
Sfx engineSound(VehicleSfx& sounds, VehicleId id, const Vehicle& vehicle, float volume, float seconds) {
    constexpr float FULL_SPEED = 30, FULL_SPEED_BACK = 10;  // metres a second
    constexpr float FOLLOWS_IN = 0.25f;                     // seconds
    constexpr float IDLES = 0.3f, OF_SPEED = 0.35f, OF_THROTTLE = 0.35f;
    constexpr float LOWEST = -7, PITCH_OF_SPEED = 9, PITCH_OF_THROTTLE = 3;  // semitones
    const CarControls& controls = vehicle.state.motion.controls;
    sounds.throttle += (controls.throttle - sounds.throttle) * std::min(seconds / FOLLOWS_IN, 1.0f);
    const float by_speed = RR_clampF(vehicle.body.speed / (controls.reverses ? FULL_SPEED_BACK : FULL_SPEED), 0, 1);
    const float loud = IDLES + by_speed * OF_SPEED + sounds.throttle * OF_THROTTLE;
    return {{engineOf(vehicle)}, volume * loud, IMPORTANCE_PLAYER, id, 0, LOWEST + by_speed * PITCH_OF_SPEED + sounds.throttle * PITCH_OF_THROTTLE};
}

// The original's cars honk once as they pass a player. These are those horns.
SoundNumber hornOf(const Vehicle& vehicle) {
    switch (vehicle.kind) {
        case VehicleKind::PICKUP_TRUCK:
        case VehicleKind::AMBULANCE: return SOUND_PICKUP_PASS;
        case VehicleKind::TRUCK: return SOUND_TRUCK_PASS;
        case VehicleKind::CAR:
        case VehicleKind::POLICE_CAR: break;
    }
    return vehicle.number % 2 != 0 ? SOUND_CAR_PASS_1 : SOUND_CAR_PASS_2;
}

}  // namespace

void sfxFreeCar(RaceSfx& sfx, VehicleId id, const Vehicle& vehicle) {
    constexpr float SKID_VOLUME = 0.8f;
    VehicleSfx& sounds = sfx.vehicles[RaceSfx::keyOf(id)];
    sounds.frame = sfx.frame;
    const Rider* const listener = listenerNear(sfx, vehicle.body.pos);
    const float volume = volumeByDistance(sfx, vehicle.body.pos);
    if (!std::exchange(sounds.was_free, true)) {
        stop(sfx, sounds.handle);  // that may have been its siren
        sounds.sound.reset();
    }
    const float passing = listener != nullptr ? passingPitch(*listener, vehicle) : 0;
    Sfx engine = engineSound(sounds, id, vehicle, volume, sfx.world->rules.stepSeconds());
    engine.pitch += passing;
    keepOrStop(sfx, sounds.handle, !vehicle.signals.is_engine_silent, engine);
    const TireSlide slide = tireSlideOf(vehicle);
    keepOrStop(sfx, sounds.skid, true, {{SOUND_SKID}, volume * std::max(slide.front, slide.rear) * SKID_VOLUME, IMPORTANCE_OTHERS, id, 0, passing});
    keepOrStop(sfx, sounds.siren, wantsSiren(vehicle), {{sirenOf(vehicle)}, sirenVolume(vehicle, volume), IMPORTANCE_PLAYER, id, 0, passing});
}

void sfxVehicleCrash(RaceSfx& sfx, const RideEvent& event) {
    constexpr float LEAST = 1.5f, HARD = 5, HARDEST = 12;  // metres a second
    constexpr float LANDS = 3;
    const Vehicle* const vehicle = sfx.world->vehicles.find(event.vehicle);
    const auto sounds = sfx.vehicles.find(RaceSfx::keyOf(event.vehicle));
    const bool has_landed = event.kind == RideEventKind::VEHICLE_LANDS;
    if (vehicle == nullptr || sounds == sfx.vehicles.end() || event.strength < (has_landed ? LANDS : LEAST) || sfx.clock - sounds->second.crash_time < CRASH_GAP) {
        return;
    }
    sounds->second.crash_time = sfx.clock;
    // Each of two free cars may tell of the same crash.
    if (const auto other = sfx.vehicles.find(RaceSfx::keyOf(event.other_vehicle)); event.other_vehicle && other != sfx.vehicles.end()) {
        other->second.crash_time = sfx.clock;
    }
    const float volume = volumeByDistance(sfx, vehicle->body.pos);
    if (has_landed) {
        const PickedSound sound = vehicle->obj[0].now.surface != Surface::WATER ? pick(sfx, SoundList::LAND) : one(sfx, SOUND_WATER_LAND);
        play(sfx, {sound, volume * RR_clampF(event.strength / HARDEST, 0.5f, 1), IMPORTANCE_OTHERS, event.vehicle});
        return;
    }
    const SoundNumber sound = event.strength < HARD ? SOUND_CRASH_1 : event.strength < HARDEST ? SOUND_CRASH_2 : SOUND_CRASH_3;
    play(sfx, {one(sfx, sound), volume * RR_clampF(event.strength / HARD, 0.6f, 1), IMPORTANCE_OTHERS, event.vehicle});
}

// It is played again and again. The last one is heard to its end, so that a short one is a horn too.
void sfxHorn(RaceSfx& sfx, VehicleId id, const Vehicle& vehicle) {
    constexpr float LOUDER = 1.3f;
    if (!isHonking(*sfx.world, vehicle)) {
        return;
    }
    const Rider* const listener = listenerNear(sfx, vehicle.body.pos);
    const float passing = listener != nullptr ? passingPitch(*listener, vehicle) : 0;
    keepOrStop(sfx, sfx.vehicles[RaceSfx::keyOf(id)].horn, true, {{hornOf(vehicle)}, volumeByDistance(sfx, vehicle.body.pos) * LOUDER, IMPORTANCE_PLAYER, id, 0, passing});
}

void stopVehicle(RaceSfx& sfx, VehicleSfx& sounds) {
    stop(sfx, sounds.handle);
    stop(sfx, sounds.siren);
    stop(sfx, sounds.skid);
    stop(sfx, sounds.horn);
}
