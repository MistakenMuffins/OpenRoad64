#include "race_sound/sfx.hpp"

#include <algorithm>
#include <cmath>
#include <limits>

#include "game/cars/car_signals.hpp"
#include "game/core/numbers.hpp"
#include "game/race/police.hpp"
#include "race_sound/engine_sfx.hpp"
#include "race_sound/sfx_tools.hpp"

namespace {

// From their body, as in the original.
float distanceTo(const Rider& listener, const Vec3f& place) { return RR_vec2Distance(RR_vec3ToVec2(listener.body.body.pos), RR_vec3ToVec2(place)); }

std::optional<Vec3f> placeOf(const RaceSfx& sfx, const SfxSource& source) {
    if (const RiderId* const id = std::get_if<RiderId>(&source)) {
        const Rider* const rider = sfx.isListener(*id) ? nullptr : sfx.world->riders.find(*id);
        return rider != nullptr ? std::optional(rider->machine.body.pos) : std::nullopt;
    }
    const VehicleId* const id = std::get_if<VehicleId>(&source);
    const Vehicle* const vehicle = id != nullptr ? sfx.world->vehicles.find(*id) : nullptr;
    return vehicle != nullptr ? std::optional(vehicle->body.pos) : std::nullopt;
}

}  // namespace

// --- For all files of these sounds: sfx_tools.hpp ---

// In the original always the first player.
const Rider* listenerNear(const RaceSfx& sfx, const Vec3f& place) {
    const Rider* nearest = nullptr;
    for (const RiderId id : sfx.listeners) {
        const Rider* const rider = sfx.world->riders.find(id);
        if (rider != nullptr && (nearest == nullptr || distanceTo(*rider, place) < distanceTo(*nearest, place))) {
            nearest = rider;
        }
        // ORIGINAL BUG: on a split screen the others only hear what is near the first player.
        if (nearest != nullptr && sfx.bugs.has(OriginalBug::ONLY_FIRST_PLAYER_HEARS)) {
            break;
        }
    }
    return nearest;
}

float volumeByDistance(const RaceSfx& sfx, const Vec3f& place) {
    constexpr float OTHERS_VOLUME = 98.56f;
    constexpr float MOST = 255;
    const Rider* const listener = listenerNear(sfx, place);
    return listener != nullptr ? RR_clampF((1 - distanceTo(*listener, place) * (1 / HEARING_RANGE)) * OTHERS_VOLUME, 0, MOST) : 0;
}

// RR_soundPlay, RR_soundPlayFreq, RR_soundPlayLater and RR_soundPlayLaterFreq.
SoundId play(RaceSfx& sfx, const Sfx& wanted) {
    // Those for later are kept as whole numbers.
    const float volume = wanted.delay > 0 ? std::trunc(wanted.volume) : wanted.volume;
    if (!(VOLUME_LEAST < volume)) {
        return NO_SOUND;
    }
    PlayOptions options;
    options.volume = volume;
    options.pitch = wanted.pitch + wanted.sound.pitch;
    options.delay = wanted.delay;
    options.importance = wanted.importance;
    options.place = placeOf(sfx, wanted.source);
    options.range = std::numeric_limits<float>::infinity();  // the distance is in `volume` already
    const SoundId id = sfx.player->play(wanted.sound.number, options);
    if (id != NO_SOUND && wanted.source.index() != 0) {
        sfx.playing.push_back({id, wanted.source});
    }
    return id;
}

PickedSound pick(RaceSfx& sfx, SoundList list) { return sfx.picker.pick(list, sfx.varies); }
// Of a sound that has no others beside it.
PickedSound one(RaceSfx& sfx, SoundNumber sound) { return sfx.picker.vary(sound, sfx.varies); }

void stop(RaceSfx& sfx, SoundId& handle) {
    if (handle != NO_SOUND) {
        sfx.player->stop(handle);
        handle = NO_SOUND;
    }
}

// Higher as it comes, lower as it goes.
float passingPitch(const Rider& listener, const Vehicle& vehicle) {
    constexpr float OF_SPEED_OF_SOUND = 0.0029585799f;  // 1 / 338
    constexpr float MOST_PITCH = 11.99f;
    const Body& bike = listener.machine.body;
    const Vec2f speed = RR_vec2Sub(RR_vec3ToVec2(vehicle.body.vel), RR_vec3ToVec2(bike.vel));
    const Vec2f way = RR_vec2Sub(RR_vec3ToVec2(vehicle.body.pos), RR_vec3ToVec2(bike.pos));
    const float distance = RR_vec2Length(way);
    const float leaving = distance > 0 ? RR_vec2Dot(way, speed) / distance : 0;
    return RR_clampF(leaving * -4 * OF_SPEED_OF_SOUND, -MOST_PITCH, MOST_PITCH);
}

SoundNumber engineOf(const Vehicle& vehicle) {
    constexpr SoundNumber ENGINES[] = {SOUND_CAR_ENGINE_1, SOUND_CAR_ENGINE_2, SOUND_CAR_ENGINE_3};
    switch (vehicle.kind) {
        case VehicleKind::PICKUP_TRUCK:
        case VehicleKind::AMBULANCE: return SOUND_PICKUP_ENGINE;
        case VehicleKind::TRUCK: return SOUND_TRUCK_ENGINE;
        case VehicleKind::POLICE_CAR: return SOUND_CAR_ENGINE_1;
        case VehicleKind::CAR: break;
    }
    return ENGINES[static_cast<unsigned>(vehicle.number) % 3];
}

float sirenVolume(const Vehicle& vehicle, float volume) { return vehicle.kind == VehicleKind::POLICE_CAR ? (volume - 24.64f) * 1.3f : volume; }
SoundNumber sirenOf(const Vehicle& vehicle) { return vehicle.kind == VehicleKind::POLICE_CAR ? SOUND_POLICE_CAR_SIREN : SOUND_AMBULANCE_SIREN; }

namespace {

constexpr float MIDDLE_VOLUME = 128;      // of what isn't at any place
constexpr float STATISTICS_VOLUME = 166.4f;
constexpr float CARD_VOLUME = 242;        // the end of the race
constexpr int EVERYBODYS_VOICE = 0;       // a man's on a sports bike: that of everybody beside the road

// --- How loud ---

struct Loudness {
    float volume = 0;
    int importance = IMPORTANCE_OTHERS;
};

Loudness loudnessBy(const RaceSfx& sfx, bool is_players, const Vec3f& place) {
    constexpr float PLAYERS_VOLUME = 140.8f;
    return is_players ? Loudness{PLAYERS_VOLUME, IMPORTANCE_PLAYER} : Loudness{volumeByDistance(sfx, place), IMPORTANCE_OTHERS};
}

// RR_riderSoundVolume and RR_bikeSoundVolume: a rider's body and their bike can be far apart.
Loudness riderLoudness(const RaceSfx& sfx, const Rider& rider) { return loudnessBy(sfx, sfx.isListener(rider.machine.racer), rider.body.body.pos); }
Loudness bikeLoudness(const RaceSfx& sfx, const Rider& rider) { return loudnessBy(sfx, sfx.isListener(rider.machine.racer), rider.machine.body.pos); }
// RR_riderRiderSoundVolume, RR_riderBikeSoundVolume and RR_bikeBikeSoundVolume: it counts where the first one is.
bool isListeners(const RaceSfx& sfx, const Rider& a, const Rider& b) { return sfx.isListener(a.machine.racer) || sfx.isListener(b.machine.racer); }

// --- Playing ---

// Even and odd frames pick between two.
SoundNumber byFrame(const RaceSfx& sfx, SoundNumber even, SoundNumber odd) { return (sfx.frame & 1) != 0 ? odd : even; }

bool isPlaying(const RaceSfx& sfx, const SfxSlot& slot) { return slot.handle != NO_SOUND && sfx.player->isPlaying(slot.handle); }

// Goes on with another volume, or is started again when it has ended.
void keepPlaying(RaceSfx& sfx, SfxSlot& slot, const Sfx& wanted) {
    if (isPlaying(sfx, slot)) {
        sfx.player->setVolume(slot.handle, wanted.volume);
        return;
    }
    slot.handle = play(sfx, wanted);
    slot.time = sfx.clock;
}

// --- Voices ---

int voiceNumber(const Rider& rider) {
    const int number = originalNumber(rider.figure);
    if (number >= 0) {
        return number;
    }
    // Somebody whom the original doesn't have.
    return ((rider.body.seat == SeatKind::CRUISER ? 2 : 0) + (rider.figure.is_woman ? 1 : 0)) * SKINS_PER_RANGE;
}

PickedSound pickCry(RaceSfx& sfx, int skin, Cry cry) { return pick(sfx, cryList(voiceOf(skin), cry)); }

// `wanted.sound` is still to be picked.
void cry(RaceSfx& sfx, const Rider& rider, Cry how_bad, Sfx wanted) {
    if (const RiderVoice* const voice = rider.voice.empty() ? nullptr : sfx.world->content.rider_voices.find(rider.voice)) {
        const TextId& group = how_bad == Cry::LIGHT ? voice->light : how_bad == Cry::HARD ? voice->hard : voice->knocked_out;
        const std::optional<SoundList> list = findSoundGroup(group);
        if (const std::optional<SoundNumber> own = list ? sfx.picker.pick(*list, false).number : sfx.picker.pick(group)) {
            // It may be whole sentences: nobody says two at once.
            SfxSlot& slot = sfx.slotsOf(rider.machine.racer)[SfxKind::CRY];
            stop(sfx, slot.handle);
            wanted.sound = {*own};
            wanted.pitch = 0;
            slot.handle = play(sfx, wanted);
            return;
        }
    }
    wanted.sound = pickCry(sfx, voiceNumber(rider), how_bad);
    play(sfx, wanted);
}

// RR_sfxPickCopShout: nothing for whoever isn't one of them.
std::optional<PickedSound> pickShout(RaceSfx& sfx, const Rider& rider) {
    const int number = originalNumber(rider.figure);
    if (number < FIRST_POLICE_SKIN) {
        return std::nullopt;
    }
    return pick(sfx, voiceOf(number) == Voice::SPORT_FEMALE ? SoundList::SHOUT_COP_FEMALE : SoundList::SHOUT_COP_MALE);
}

}  // namespace

bool RaceSfx::isListener(RiderId rider) const { return std::ranges::find(listeners, rider) != listeners.end(); }

bool RR_racerSoundReady(RaceSfx& sfx, RiderId rider, SfxKind kind, float gap) {
    SfxSlot& slot = sfx.slotsOf(rider)[kind];
    if (gap < sfx.clock - slot.time) {
        slot.time = sfx.clock;
        slot.frame = sfx.frame;
        return true;
    }
    return false;
}

// --- Crashes and bumps ---

bool RR_sfxCrash(RaceSfx& sfx, const Rider& rider, float hit) {
    if (!(hit > 300) || !RR_racerSoundReady(sfx, rider.machine.racer, SfxKind::CRASH, 0.4f)) {
        return false;
    }
    const auto [volume, importance] = bikeLoudness(sfx, rider);
    const RiderId source = rider.machine.racer;
    if (hit < 1500) {
        play(sfx, {one(sfx, SOUND_CRASH_1), volume * RR_clampF(hit * 0.00066666666f, 0.7f, 1), importance, source});
    } else if (hit < 8000) {
        play(sfx, {one(sfx, SOUND_CRASH_2), volume * RR_clampF(hit * 0.000125f, 0.7f, 1), importance, source});
    } else {
        play(sfx, {one(sfx, hit < 15000 ? SOUND_CRASH_3 : SOUND_CRASH_4), volume, importance, source});
    }
    return true;
}

void RR_sfxWheelsLand(RaceSfx& sfx, const Rider& rider, float hit, Surface ground) {
    if (!(hit > 300) || !RR_racerSoundReady(sfx, rider.machine.racer, SfxKind::LAND, 0.2f)) {
        return;
    }
    const auto [volume, importance] = bikeLoudness(sfx, rider);
    const PickedSound sound = ground != Surface::WATER ? pick(sfx, SoundList::LAND) : one(sfx, hit < 1600 ? SOUND_WATER_LAND : SOUND_WATER_CRASH);
    play(sfx, {sound, volume * RR_clampF(hit * 0.000625f, 0.65f, 1), importance, rider.machine.racer});
}

void RR_sfxBikeHitGround(RaceSfx& sfx, const Rider& rider, float hit, Surface ground) {
    if (!(hit > 500) || !RR_racerSoundReady(sfx, rider.machine.racer, SfxKind::LAND, 0.2f)) {
        return;
    }
    const auto [volume, importance] = bikeLoudness(sfx, rider);
    const RiderId source = rider.machine.racer;
    if (hit < 1600) {
        const PickedSound sound = ground == Surface::WATER ? one(sfx, SOUND_WATER_LAND) : pick(sfx, SoundList::CRASH);
        play(sfx, {sound, volume * RR_clampF(hit * 0.000625f, 0.65f, 1), importance, source});
    } else {
        play(sfx, {one(sfx, ground == Surface::WATER ? SOUND_WATER_CRASH : hit < 8000 ? SOUND_CRASH_2 : SOUND_CRASH_3), volume, importance, source});
    }
}

void RR_sfxBikesBump(RaceSfx& sfx, const Rider& a, const Rider& b, float hit) {
    if (!(hit > 200) || !RR_racerSoundReady(sfx, a.machine.racer, SfxKind::BIKES, 0.2f)) {
        return;
    }
    const auto [volume, importance] = loudnessBy(sfx, isListeners(sfx, a, b), a.machine.body.pos);
    const SfxSource source = isListeners(sfx, a, b) ? SfxSource() : a.machine.racer;
    if (hit < 600) {
        play(sfx, {one(sfx, SOUND_CRASH_1), volume * RR_clampF(hit * 0.002f, 0.7f, 1), importance, source});
    } else if (hit < 2000) {
        play(sfx, {pick(sfx, SoundList::CRASH), volume, importance, source});
    } else {
        play(sfx, {one(sfx, hit < 8000 ? SOUND_CRASH_2 : hit < 15000 ? SOUND_CRASH_3 : SOUND_CRASH_4), volume, importance, source});
    }
}

bool RR_sfxBikeHitProp(RaceSfx& sfx, const Rider& rider, float hit) {
    if (!RR_racerSoundReady(sfx, rider.machine.racer, SfxKind::PROP, 0.4f)) {
        return false;
    }
    RR_sfxCrash(sfx, rider, hit);
    const auto [volume, importance] = bikeLoudness(sfx, rider);
    play(sfx, {pickCry(sfx, EVERYBODYS_VOICE, Cry::LIGHT), volume, importance, rider.machine.racer, 0.12f});
    return true;
}

namespace {

void hitAnimal(RaceSfx& sfx, const Rider& rider, float hit, const std::array<SoundNumber, 3>& sounds) {
    if (hit < 300) {
        return;
    }
    const int number = RR_randI(sfx.picker.random(), 100);
    const auto [volume, importance] = bikeLoudness(sfx, rider);
    play(sfx, {one(sfx, sounds[number < 33 ? 0 : number < 66 ? 1 : 2]), volume, importance, rider.machine.racer});
}

}  // namespace

void RR_sfxCowHit(RaceSfx& sfx, const Rider& rider, float hit) { hitAnimal(sfx, rider, hit, {SOUND_COW_1, SOUND_COW_2, SOUND_COW_3}); }
void RR_sfxHorseHit(RaceSfx& sfx, const Rider& rider, float hit) { hitAnimal(sfx, rider, hit, {SOUND_HORSE_1, SOUND_HORSE_2, SOUND_HORSE_3}); }

void RR_sfxWheelJam(RaceSfx& sfx, const Rider& attacker, const Rider& victim) {
    const bool is_players = isListeners(sfx, attacker, victim);
    const auto [volume, importance] = loudnessBy(sfx, is_players, attacker.machine.body.pos);
    const SfxSource source = is_players ? SfxSource() : victim.machine.racer;
    play(sfx, {one(sfx, byFrame(sfx, SOUND_WHEEL_JAM_1, SOUND_WHEEL_JAM_2)), volume, importance, source});
    cry(sfx, victim, Cry::KO, {{}, volume, importance, source, 0.1f});
}

void RR_sfxRiderImpact(RaceSfx& sfx, const Rider& rider, float hit) {
    if (!(hit > 50) || !RR_racerSoundReady(sfx, rider.machine.racer, SfxKind::RIDER, 0.3f)) {
        return;
    }
    const auto [volume, importance] = riderLoudness(sfx, rider);
    const RiderId source = rider.machine.racer;
    if (hit < 200) {
        // ORIGINAL BUG (likely): with this factor all light thuds are equally loud.
        const float factor = sfx.bugs.has(OriginalBug::LIGHT_FALLS_EQUALLY_LOUD) ? 0.001f : 0.005f;
        play(sfx, {one(sfx, SOUND_BODY_HIT_LIGHT), volume * RR_clampF(hit * factor, 0.8f, 1), importance, source});
    } else if (hit < 600) {
        play(sfx, {one(sfx, SOUND_BODY_HIT_MEDIUM), volume, importance, source});
        play(sfx, {pick(sfx, SoundList::BLOW), volume, importance, source, 0.07f});
    } else {
        play(sfx, {one(sfx, SOUND_BODY_HIT_HARD), volume, importance, source});
    }
}

// --- Fights ---

void RR_sfxWeaponSelect(RaceSfx& sfx, Weapon weapon) {
    const auto sound = [weapon] {
        switch (weapon) {
            case Weapon::HANDS: return SOUND_SELECT_HANDS;
            case Weapon::HAMMER:
            case Weapon::PIPE_WRENCH:
            case Weapon::BANANA: return SOUND_SELECT_HEAVY;
            case Weapon::CATTLE_PROD:
            case Weapon::TAZER: return SOUND_SELECT_ELECTRIC;
            case Weapon::NUNCHAKU:
            case Weapon::CHAIN: return SOUND_SELECT_CHAIN;
            default: return SOUND_SELECT_CLUB;
        }
    };
    play(sfx, {{sound()}, MIDDLE_VOLUME});
}

void RR_sfxWeaponGet(RaceSfx& sfx, WeaponGet kind, const Rider& rider) {
    const auto [volume, importance] = riderLoudness(sfx, rider);
    const SoundNumber sound = kind == WeaponGet::STOLEN ? SOUND_WEAPON_STOLEN : kind == WeaponGet::UNUSED ? SOUND_WEAPON_GET_UNUSED : SOUND_NOTICE;
    play(sfx, {{sound}, volume, importance, rider.machine.racer});
}

// Punches, kicks and taunts make no sound.
void RR_sfxAttackSwing(RaceSfx& sfx, const Rider& rider, AttackMove move, Weapon weapon) {
    auto [volume, importance] = riderLoudness(sfx, rider);
    std::optional<PickedSound> sound;
    switch (move) {
        case AttackMove::WEAPON:
        case AttackMove::WEAPON_BACK:
            if (weapon == Weapon::HAMMER || weapon == Weapon::PIPE_WRENCH) {
                sound = one(sfx, SOUND_SWING_HEAVY);
            } else if (weapon == Weapon::SPIKED_CLUB) {
                sound = one(sfx, SOUND_SWING_SPIKED_CLUB);
            } else {
                sound = pick(sfx, SoundList::SWING);
                volume *= weapon != Weapon::BANANA ? 0.9f : 1;
            }
            break;
        case AttackMove::NUNCHAKU:
        case AttackMove::NUNCHAKU_BACK:
        case AttackMove::CHAIN:
        case AttackMove::CHAIN_BACK: sound = one(sfx, SOUND_CHAIN_SWING); break;
        case AttackMove::CATTLE_PROD:
        case AttackMove::CATTLE_PROD_BACK:
        case AttackMove::TAZER:
        case AttackMove::TAZER_BACK: sound = pick(sfx, SoundList::ZAP); break;
        case AttackMove::MACE_SPRAY:
        case AttackMove::MACE_SPRAY_BACK: sound = pick(sfx, SoundList::SPRAY); break;
        default: break;
    }
    if (sound) {
        play(sfx, {*sound, volume, importance, rider.machine.racer});
    }
}

void RR_sfxRiderStruck(RaceSfx& sfx, const Rider& attacker, const Rider& rider, AttackMove move, bool knocks_out) {
    constexpr float LOWER = -3;  // semitones, for every other rider
    const bool is_players = isListeners(sfx, attacker, rider);
    const auto [volume, importance] = loudnessBy(sfx, is_players, attacker.body.body.pos);
    const SfxSource source = is_players ? SfxSource() : rider.machine.racer;
    play(sfx, {pick(sfx, SoundList::BLOW), volume, importance, source});
    const bool is_tap = move == AttackMove::PUNCH_TAP || move == AttackMove::BACKHAND_TAP;
    const Cry how_bad = knocks_out ? Cry::KO : is_tap ? Cry::LIGHT : Cry::HARD;
    const float pitch = (rider.machine.racer.index & 1) != 0 ? LOWER : 0;
    cry(sfx, rider, how_bad, {{}, volume, importance, source, how_bad == Cry::LIGHT ? 0.04f : 0.07f, pitch});
    if (how_bad != Cry::LIGHT) {
        RR_sfxCopShoutStop(sfx, attacker, rider);
    }
}

void RR_sfxBikeStruck(RaceSfx& sfx, const Rider& attacker, const Rider& rider) {
    const bool is_players = isListeners(sfx, attacker, rider);
    const auto [volume, importance] = loudnessBy(sfx, is_players, attacker.body.body.pos);
    play(sfx, {one(sfx, SOUND_CRASH_1), volume, importance, is_players ? SfxSource() : rider.machine.racer});
}

void RR_sfxPropStruck(RaceSfx& sfx, const Rider& attacker) {
    const auto [volume, importance] = riderLoudness(sfx, attacker);
    play(sfx, {pick(sfx, SoundList::SMACK), volume, importance, attacker.machine.racer});
    play(sfx, {pickCry(sfx, EVERYBODYS_VOICE, Cry::LIGHT), volume, importance, attacker.machine.racer, 0.4f});
}

// --- Lasting sounds ---

bool RR_sfxRoll(RaceSfx& sfx, const Rider& rider) {
    constexpr float FASTEST_LOUDER = 13.4109f;  // 30 miles an hour
    constexpr float FASTEST_HIGHER = 35.7624f;  // 80
    constexpr int OCTAVE = 12;
    const Bike& bike = rider.machine;
    if (!sfx.isListener(bike.racer)) {
        return false;
    }
    const Surface surface = bike.obj[BikePoint::BODY].now.surface;
    float pitch = 0;
    SoundNumber sound;
    if (bike.tumbling && bike.airborne_timer < 0.12f) {
        const EngineSfx& engine = engineSfxOf(*sfx.world, rider);
        switch (surface) {
            case Surface::SHOULDER_DIRT:
            case Surface::SHOULDER_GRASS:
            case Surface::SHOULDER_ROCK:
            case Surface::DIRT:
            case Surface::GRASS:
            case Surface::TREES:
            case Surface::DIRT_ROAD: sound = engine.slide_off_road; break;
            case Surface::WATER: sound = SOUND_ROLL_WATER; break;
            default:
                pitch = -4;
                sound = engine.slide;
                break;
        }
    } else if (bike.state == BikeState::RIDING) {
        switch (surface) {
            case Surface::SHOULDER_DIRT:
            case Surface::SHOULDER_GRASS:
            case Surface::SHOULDER_ROCK:
            case Surface::DIRT_ROAD: sound = SOUND_ROLL_DIRT; break;
            case Surface::DIRT:
            case Surface::GRASS:
            case Surface::TREES: sound = SOUND_ROLL_GRASS; break;
            case Surface::WATER: sound = SOUND_ROLL_WATER; break;
            default: return false;
        }
    } else {
        return false;
    }
    auto [volume, importance] = bikeLoudness(sfx, rider);
    if (volume < VOLUME_LEAST) {
        return false;
    }
    volume *= RR_clampF(bike.body.speed, 0, FASTEST_LOUDER) * 0.033333335f * 1.4f;
    if (pitch == 0) {
        pitch = RR_clampF(bike.body.speed, 0, FASTEST_HIGHER) * 0.0125f * OCTAVE - OCTAVE;
    }
    SfxSlot& slot = sfx.slotsOf(bike.racer)[SfxKind::ROLL];
    slot.frame = sfx.frame;
    if (slot.sound != sound) {
        stop(sfx, slot.handle);
    }
    if (isPlaying(sfx, slot)) {
        sfx.player->setVolume(slot.handle, volume);
        sfx.player->setPitch(slot.handle, pitch);
    } else {
        slot = {play(sfx, {{sound}, volume, importance, bike.racer}), sound, sfx.clock, sfx.frame};
    }
    return true;
}

bool keepEngine(RaceSfx& sfx, const Rider& rider, float volume, int importance, float passing_pitch) {
    constexpr float START_LENGTH = 1.2f;  // seconds
    constexpr float IDLE_RPM = 1000;
    const Bike& bike = rider.machine;
    if (bike.tumbling) {
        return false;
    }
    SfxSlot& slot = sfx.slotsOf(bike.racer)[SfxKind::ENGINE];
    const EngineSfx& engine = engineSfxOf(*sfx.world, rider);
    if (slot.handle == NO_SOUND && sfx.phase_seconds < 1) {
        volume *= engine.start_volume;  // bug for bug: also of what comes next, if this one doesn't play
        slot = {play(sfx, {{engine.start}, volume, importance, bike.racer}), engine.start, sfx.clock, sfx.frame};
    }
    if (slot.sound == engine.start) {
        // Only this one is cut off, the others play to their end.
        if (START_LENGTH < sfx.clock - slot.time && slot.sound == SOUND_ENGINE_1_START) {
            stop(sfx, slot.handle);
        }
        if (isPlaying(sfx, slot)) {
            slot.frame = sfx.frame;
            return true;
        }
        slot.handle = NO_SOUND;
    }
    // Pulling, idling or coasting.
    const float max_rpm = bike.params.max_rpm;
    const auto pitch_between = [&](float min, float max) { return min + (max - min) * (RR_clampF(bike.avg_rpm - IDLE_RPM, 0, max_rpm) / max_rpm); };
    float pitch = 0;
    SoundNumber sound;
    if (bike.rpm - engine.rpm_margin < bike.desired_rpm && bike.desired_rpm > IDLE_RPM + 10) {
        volume *= RR_clampF((bike.desired_rpm - bike.avg_rpm) / ((max_rpm - IDLE_RPM) * engine.accel_range), 0, 1) *
                      (engine.accel_volume_max - engine.accel_volume_min) + engine.accel_volume_min;
        pitch = pitch_between(engine.accel_pitch_min, engine.accel_pitch_max);
        sound = engine.accel;
    } else if (bike.rpm <= engine.rpm_margin + IDLE_RPM && engine.idle_volume > 0) {
        volume *= engine.idle_volume;
        sound = engine.idle;
    } else {
        volume *= engine.coast_volume;
        pitch = pitch_between(engine.coast_pitch_min, engine.coast_pitch_max);
        sound = engine.coast;
    }
    if (slot.sound != sound) {
        stop(sfx, slot.handle);
    }
    if (!isPlaying(sfx, slot)) {
        slot = {play(sfx, {{sound}, volume, importance, bike.racer}), sound, sfx.clock, sfx.frame};
    }
    if (slot.handle != NO_SOUND) {  // else it is too quiet
        sfx.player->setVolume(slot.handle, volume);
        sfx.player->setPitch(slot.handle, pitch + passing_pitch);
    }
    slot.frame = sfx.frame;
    return true;
}

bool RR_sfxEngine(RaceSfx& sfx, const Rider& rider) {
    const auto [volume, importance] = bikeLoudness(sfx, rider);
    return keepEngine(sfx, rider, volume, importance, 0);
}

bool RR_sfxSkid(RaceSfx& sfx, const Rider& rider) {
    constexpr float OTHERS_LEAST = 0.9f;
    const Bike& bike = rider.machine;
    const float front = bike.wheel[WheelPlace::FRONT].sliding_fract;
    const float rear = bike.wheel[WheelPlace::REAR].sliding_fract;
    if ((!sfx.isListener(bike.racer) && front < OTHERS_LEAST && rear < OTHERS_LEAST) || bike.tumbling) {
        return false;
    }
    auto [volume, importance] = bikeLoudness(sfx, rider);
    volume *= RR_maxF(front, rear) * 0.8f;
    if (volume < VOLUME_LEAST) {
        return false;
    }
    SfxSlot& slot = sfx.slotsOf(bike.racer)[SfxKind::SKID];
    slot.frame = sfx.frame;
    keepPlaying(sfx, slot, {{SOUND_SKID}, volume, importance, bike.racer});
    return true;
}

bool RR_sfxScrape(RaceSfx& sfx, const Rider& rider) {
    const Bike& bike = rider.machine;
    const auto [volume, importance] = bikeLoudness(sfx, rider);
    if (bike.tumbling || volume < VOLUME_LEAST) {
        return false;
    }
    SfxSlot& slot = sfx.slotsOf(bike.racer)[SfxKind::SCRAPE];
    slot.frame = sfx.frame;
    keepPlaying(sfx, slot, {{engineSfxOf(*sfx.world, rider).scrape}, volume, importance, bike.racer});
    return true;
}

void stopUnwanted(RaceSfx& sfx, EnumArray<SfxSlot, SfxKind, SFX_KIND_COUNT>& slots) {
    for (std::size_t i = 0; i < LASTING_SFX_COUNT; i++) {
        SfxSlot& slot = slots.values[i];
        if (slot.handle != NO_SOUND && slot.frame + 1 < sfx.frame) {
            sfx.player->stop(slot.handle);
            slot = {};
        }
    }
}

void stopUnwantedSiren(RaceSfx& sfx) {
    if (sfx.siren.handle != NO_SOUND && sfx.siren.frame + 1 < sfx.frame) {
        sfx.player->stop(sfx.siren.handle);
        sfx.siren = {};
    }
}

void RR_bikeSoundsUpdate(RaceSfx& sfx, const Rider& rider) {
    RR_sfxRoll(sfx, rider);
    RR_sfxSkid(sfx, rider);
    RR_sfxSiren(sfx, rider);
    RR_sfxCopShout(sfx, rider);
    if (sfx.isListener(rider.machine.racer)) {
        RR_sfxEngine(sfx, rider);
    }
    stopUnwanted(sfx, sfx.slotsOf(rider.machine.racer));
}

// --- Vehicles ---

bool RR_sfxTraffic(RaceSfx& sfx, VehicleId id, const Vehicle& vehicle) {
    constexpr float FULL_SPEED = 30;  // metres a second
    const Rider* const listener = listenerNear(sfx, vehicle.body.pos);
    VehicleSfx& sounds = sfx.vehicles[RaceSfx::keyOf(id)];
    sounds.frame = sfx.frame;
    float volume = volumeByDistance(sfx, vehicle.body.pos);
    if (listener == nullptr || volume < VOLUME_LEAST) {
        stop(sfx, sounds.handle);
        return false;
    }

    // Its engine, or a siren instead of it.
    const bool has_siren = wantsSiren(vehicle);
    const SoundNumber sound = has_siren ? sirenOf(vehicle) : engineOf(vehicle);
    if (has_siren) {
        volume = sirenVolume(vehicle, volume);
    } else {
        const float by_speed = RR_clampF(vehicle.body.speed / FULL_SPEED, 0, 1);
        const bool is_heavy = vehicle.kind == VehicleKind::TRUCK || vehicle.kind == VehicleKind::AMBULANCE;
        volume = is_heavy ? volume * by_speed : volume * by_speed * 0.85f;
    }
    if (volume < VOLUME_LEAST || (vehicle.signals.is_engine_silent && !has_siren)) {
        stop(sfx, sounds.handle);
        return false;
    }

    const float pitch = passingPitch(*listener, vehicle);
    const Vec2f way = RR_vec2Sub(RR_vec3ToVec2(vehicle.body.pos), RR_vec3ToVec2(listener->machine.body.pos));

    // Coming near: once a sound of its own, for every other vehicle a little lower.
    if (!sounds.has_passed && RR_vec2Dot(way, way) < vehicle.pass_dist_sq) {
        std::optional<SoundNumber> pass;
        switch (vehicle.kind) {
            case VehicleKind::CAR: pass = byFrame(sfx, SOUND_CAR_PASS_1, SOUND_CAR_PASS_2); break;
            case VehicleKind::PICKUP_TRUCK: pass = byFrame(sfx, SOUND_PICKUP_PASS, SOUND_CAR_PASS_1); break;
            case VehicleKind::TRUCK: pass = SOUND_TRUCK_PASS; break;
            default: break;
        }
        if (pass) {
            play(sfx, {{*pass}, MIDDLE_VOLUME, IMPORTANCE_PLAYER, id, 0, vehicle.number % 2 != 0 ? -3.0f : 0.0f});
        }
        sounds.has_passed = true;
    }
    if (sounds.sound != sound) {
        stop(sfx, sounds.handle);
    }
    if (sounds.handle != NO_SOUND && sfx.player->isPlaying(sounds.handle)) {
        sfx.player->setVolume(sounds.handle, volume);
        sfx.player->setPitch(sounds.handle, pitch);
    } else {
        sounds.handle = play(sfx, {{sound}, volume, IMPORTANCE_PLAYER, id});
        sounds.sound = sound;
    }
    return true;
}

// --- Police ---

void RR_sfxSiren(RaceSfx& sfx, const Rider& rider) {
    if (!isPoliceBike(*sfx.world, rider)) {
        return;
    }
    float volume = bikeLoudness(sfx, rider).volume;
    if (isSomebodys(rider)) {
        // For some seconds after a shout: see updateSiren in police.cpp. The original has one time for its only such player.
        if (!wantsSiren(rider)) {
            return;
        }
        volume *= 0.7f;
    } else if (!wantsSiren(rider)) {
        return;
    } else {
        volume = (volume - 24.64f) * 1.3f;
    }
    if (!(volume > VOLUME_LEAST) || (sfx.siren.frame == sfx.frame && volume <= sfx.siren_volume)) {
        return;
    }
    keepPlaying(sfx, sfx.siren, {{SOUND_POLICE_BIKE_SIREN}, volume, IMPORTANCE_PLAYER, rider.machine.racer});
    // It may be another one's now.
    for (RaceSfx::Playing& playing : sfx.playing) {
        if (playing.id == sfx.siren.handle) {
            playing.source = rider.machine.racer;
        }
    }
    sfx.siren.frame = sfx.frame;
    sfx.siren_volume = volume;
}

void RR_sfxCopShout(RaceSfx& sfx, const Rider& rider) {
    constexpr float GAP = 20;  // seconds, for all of them together
    constexpr float NEAR = 3;  // metres
    if (!isPoliceBike(*sfx.world, rider) || isSomebodys(rider) || isCalm(rider) || sfx.clock - sfx.cop_shout.time < GAP) {
        return;
    }
    const Rider* const wanted = sfx.world->riders.find(rider.cpu.near_target);
    if (wanted == nullptr || RR_vec2Distance(RR_vec3ToVec2(wanted->machine.body.pos), RR_vec3ToVec2(rider.machine.body.pos)) > NEAR) {
        return;
    }
    const float volume = bikeLoudness(sfx, rider).volume;
    if (volume < VOLUME_LEAST) {
        return;
    }
    // Never the same one twice.
    std::optional<PickedSound> shout;
    do {
        shout = pickShout(sfx, rider);
        if (!shout) {
            sfx.cop_shout.time = sfx.clock;
            return;
        }
    } while (sfx.cop_shout.sound == shout->number);
    sfx.cop_shout = {play(sfx, {*shout, static_cast<float>(volume * 1.3), IMPORTANCE_PLAYER, rider.machine.racer}), shout->number, sfx.clock, sfx.frame};
}

void RR_sfxPlayerCopShout(RaceSfx& sfx, const Rider& rider) {
    constexpr float GAP = 3;  // seconds
    float& last_time = sfx.slotsOf(rider.machine.racer)[SfxKind::SHOUT].time;
    if (sfx.clock - GAP < last_time) {
        return;
    }
    last_time = sfx.clock;
    const float volume = riderLoudness(sfx, rider).volume;
    if (volume < VOLUME_LEAST) {
        return;
    }
    if (const std::optional<PickedSound> shout = pickShout(sfx, rider)) {
        play(sfx, {*shout, static_cast<float>(volume * 1.3), IMPORTANCE_PLAYER, rider.machine.racer});
    }
}

// A player's hard blow cuts it short.
void RR_sfxCopShoutStop(RaceSfx& sfx, const Rider& attacker, const Rider& rider) {
    if (originalNumber(rider.figure) >= FIRST_POLICE_SKIN && attacker.control == RiderControl::PLAYER && sfx.cop_shout.handle != NO_SOUND) {
        sfx.player->stop(sfx.cop_shout.handle);
    }
}

// --- The end of the race ---

void RR_sfxNotice(RaceSfx& sfx) { play(sfx, {{SOUND_NOTICE}, MIDDLE_VOLUME}); }

void RR_sfxRaceWon(RaceSfx& sfx) { play(sfx, {{SOUND_RACE_WON}, CARD_VOLUME, IMPORTANCE_PLAYER, {}, 1}); }
void RR_sfxRaceQualified(RaceSfx& sfx) { play(sfx, {{SOUND_RACE_QUALIFIED}, CARD_VOLUME, IMPORTANCE_PLAYER, {}, 1}); }
void RR_sfxRaceLost(RaceSfx& sfx) { play(sfx, {{byFrame(sfx, SOUND_RACE_LOST_2, SOUND_RACE_LOST_1)}, CARD_VOLUME, IMPORTANCE_PLAYER, {}, 1}); }
void RR_sfxGameOver(RaceSfx& sfx) { play(sfx, {{SOUND_GAME_OVER}, CARD_VOLUME, IMPORTANCE_PLAYER, {}, 0.75f}); }

// What the cop says who is shown.
void RR_sfxBusted(RaceSfx& sfx, CopPicture kind) {
    const SoundList list = kind == CopPicture::MALE ? SoundList::BUSTED_MALE : kind == CopPicture::FEMALE ? SoundList::BUSTED_FEMALE : SoundList::BUSTED;
    play(sfx, {pick(sfx, list), CARD_VOLUME, IMPORTANCE_PLAYER, {}, 0.75f});
}

void RR_sfxWrecked(RaceSfx& sfx) { play(sfx, {pick(sfx, SoundList::WRECKED), CARD_VOLUME, IMPORTANCE_PLAYER, {}, 0.75f}); }

// --- The statistics: one for each line, as it appears ---

namespace {

constexpr int SPORT_MAN = 0, SPORT_WOMAN = 10, CRUISER_MAN = 20, CRUISER_WOMAN = 30;

void playLine(RaceSfx& sfx, const PickedSound& sound, float delay = 0) { play(sfx, {sound, STATISTICS_VOLUME, IMPORTANCE_PLAYER, {}, delay}); }
bool isOdd(const RaceSfx& sfx) { return (sfx.frame & 1) != 0; }

}  // namespace

void RR_sfxStatBatteries(RaceSfx& sfx) {
    playLine(sfx, pick(sfx, SoundList::SMACK));
    playLine(sfx, pickCry(sfx, isOdd(sfx) ? CRUISER_MAN : CRUISER_WOMAN, Cry::HARD), 0.2f);
}

void RR_sfxStatAccidents(RaceSfx& sfx) {
    playLine(sfx, pickCry(sfx, isOdd(sfx) ? SPORT_MAN : SPORT_WOMAN, Cry::KO));
    playLine(sfx, {SOUND_CRASH_4}, 0.4f);
}

void RR_sfxStatHitAndRuns(RaceSfx& sfx) {
    playLine(sfx, {SOUND_CRASH_2});
    playLine(sfx, pickCry(sfx, SPORT_MAN, Cry::LIGHT), 0.2f);
}

void RR_sfxStatResisted(RaceSfx& sfx) { playLine(sfx, {byFrame(sfx, SOUND_RESISTED_1, SOUND_RESISTED_2)}); }
void RR_sfxStatAssaulted(RaceSfx& sfx) { RR_sfxStatBatteries(sfx); }

// A shout that is cut short by a blow.
void RR_sfxStatMostWanted(RaceSfx& sfx) {
    playLine(sfx, {byFrame(sfx, SOUND_MOST_WANTED_1, SOUND_MOST_WANTED_2)});
    sfx.player->stopEffects(0.55);
    playLine(sfx, pick(sfx, SoundList::SMACK), 0.6f);
    playLine(sfx, pickCry(sfx, isOdd(sfx) ? CRUISER_MAN : CRUISER_WOMAN, Cry::KO), 0.8f);
}

void RR_sfxStatPunchingBag(RaceSfx& sfx) {
    for (const float delay : {0.0f, 0.4f, 0.6f}) {
        playLine(sfx, pick(sfx, SoundList::SMACK), delay);
    }
}

void RR_sfxStatWeapons(RaceSfx& sfx) { RR_sfxNotice(sfx); }
void RR_sfxStatCageRattler(RaceSfx& sfx) { playLine(sfx, {SOUND_CAGE_RATTLER}); }

void RR_sfxStatLightningRod(RaceSfx& sfx) {
    playLine(sfx, pick(sfx, SoundList::ZAP));
    playLine(sfx, pickCry(sfx, isOdd(sfx) ? CRUISER_MAN : CRUISER_WOMAN, Cry::HARD), 0.2f);
}
